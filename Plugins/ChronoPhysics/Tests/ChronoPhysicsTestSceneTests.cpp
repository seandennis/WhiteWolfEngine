#include "ChronoPhysicsTestScene.h"

#include "Math/Quat.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Math/WorldSector.h"
#include "Object/Class.h"
#include "Object/ObjectPtr.h"
#include "Physics/BodyMotion.h"
#include "Physics/ColliderComponent.h"
#include "Physics/RigidBodyComponent.h"
#include "Reflection/EnumValueName.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "TestChronoPhysics.h"

#include <doctest/doctest.h>
#include <glm/common.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace
{
	/** How many frames the games of the test scene play: two seconds. */
	constexpr int32 GameFrameCount = 120;

	/**
	 * The frame after which a game of the test scene that is rebased moves its world origin: the middle of the game.
	 */
	constexpr int32 RebaseFrame = GameFrameCount / 2;

	/** Whether a game of the test scene moves its world origin after RebaseFrame. */
	enum class ESceneRebase : uint8
	{
		No,
		Yes,
	};

	/** How far the rays through the test scene look, in metres. */
	constexpr double RayLength = 20.0;

	/** Returns whether each component of a vector is a whole number of eighths of a metre. */
	bool IsOnEighths(const FVector& Vector)
	{
		const FVector Eighths = Vector * 8.0;
		return std::trunc(Eighths.x) == Eighths.x && std::trunc(Eighths.y) == Eighths.y &&
			std::trunc(Eighths.z) == Eighths.z;
	}

	/** Returns the step from a number of double precision to the next one up, at a distance from the origin. */
	double GetStepAt(double Distance)
	{
		return std::nextafter(Distance, std::numeric_limits<double>::infinity()) - Distance;
	}

	/** A ray that the tests cast through the physics of the test scene once it has played, as a script casts one. */
	struct FSceneRay
	{
		/** Where the ray begins, from the offset of the scene, on eighths of a metre. */
		FVector Start = FVector(0.0);

		/** Which way the ray goes. */
		FVector3f Direction = FVector3f(0.0f);

		/** The name of the body that the ray meets first where the scene ends a game at the origin. */
		std::string_view Target;
	};

	/**
	 * Returns the rays through the test scene, one onto each of its bodies, in their order: onto a static box, a static
	 * mesh beside Capsule, a trigger above Ball, a kinematic box where Pusher ends, a dynamic ball across the floor
	 * where Crate was before Pusher pushed it away, a dynamic capsule, and a dynamic box in front of Pusher.
	 */
	std::vector<FSceneRay> GetSceneRays()
	{
		const FVector3f Down(0.0f, -1.0f, 0.0f);
		return {
			{FVector(-5.0, 5.0, -5.0), Down, "Floor"},
			{FVector(-3.0, 5.0, 0.875), Down, "Shelf"},
			{FVector(3.0, 5.0, 0.0), Down, "Zone"},
			{FVector(0.0, 5.0, 1.75), Down, "Pusher"},
			{FVector(0.0, 0.5, 0.0), FVector3f(1.0f, 0.0f, 0.0f), "Ball"},
			{FVector(-3.0, 5.0, 0.0), Down, "Capsule"},
			{FVector(0.0, 0.25, 6.0), FVector3f(0.0f, 0.0f, -1.0f), "Crate"},
		};
	}

	/** Where a body of the test scene ended a game, measured from the offset of its scene, and what it was told. */
	struct FPlayedBody
	{
		/** The name of the body's entity. */
		std::string Name;

		/** Where the entity ended, from the offset. */
		FVector Location = FVector(0.0);

		/** How the entity ended turned. */
		FQuat Rotation = FQuat(1.0f, 0.0f, 0.0f, 0.0f);

		/** Where the last collision that began touched, from the offset, or nothing where none began. */
		std::optional<FVector> LastPoint;

		/** The normal of the last collision that began. */
		FVector3f LastNormal = FVector3f(0.0f);

		/** What the entity was told, oldest first. */
		std::vector<std::string> Calls;
	};

	/** What a ray of GetSceneRays met at the end of a game of the test scene. */
	struct FPlayedRay
	{
		/** The name of the entity that the ray met first, or nothing where it met none. */
		std::string Name;

		/** Where the ray met it, from the offset. */
		FVector Point = FVector(0.0);

		/** Which way the surface faces there. */
		FVector3f Normal = FVector3f(0.0f);
	};

	/** How a game of the test scene ended. */
	struct FPlayedScene
	{
		/** The bodies, in the order of the scene. */
		std::vector<FPlayedBody> Bodies;

		/** The rays of GetSceneRays, in their order. */
		std::vector<FPlayedRay> Rays;
	};

	/**
	 * Returns the world origin that a game of the test scene placed from an offset moves to in its middle: the sector
	 * beyond the one nearest to the offset by one along each axis, up, down and up, so that the places of the scene
	 * change at every offset, the origin too, and end within two sectors of the new origin.
	 */
	FWorldSector FindRebaseOrigin(const FWorldSector& Origin, const FVector& Offset)
	{
		const std::optional<FWorldSector> Nearest = FWorldSector::FindNearest(Origin, Offset);
		REQUIRE(Nearest.has_value());
		FWorldSector Moved = *Nearest;
		Moved.X += 1;
		Moved.Y -= 1;
		Moved.Z += 1;
		return Moved;
	}

	/**
	 * Plays the test scene, placed from an offset, for GameFrameCount frames, casts the rays of GetSceneRays through
	 * it, and returns where its bodies ended and what the rays met, measured from the offset as it is at the end. A
	 * game that is rebased moves its world origin between frames after RebaseFrame (FindRebaseOrigin).
	 */
	FPlayedScene PlayTestScene(const FVector& Offset, ESceneRebase Rebase = ESceneRebase::No)
	{
		const FChronoGame Game;
		FChronoPhysicsTestScene Scene(Game, Offset);
		Game.BeginPlay();
		if (Rebase == ESceneRebase::Yes)
		{
			Scene.PlayFrames(RebaseFrame);
			const FWorldSector NewOrigin = FindRebaseOrigin(Game.GetScene().GetWorldOrigin(), Offset);
			REQUIRE(Game.GetScene().SetWorldOrigin(NewOrigin));
			REQUIRE(Game.GetScene().GetWorldOrigin() == NewOrigin);
			Scene.PlayFrames(GameFrameCount - RebaseFrame);
		}
		else
		{
			Scene.PlayFrames(GameFrameCount);
		}
		const FVector EndOffset = Scene.GetOffset();

		FPlayedScene Played;
		for (const WRigidBodyComponent* const Body : Scene.GetBodies())
		{
			const WEntity* const Entity = Body->GetOwner();
			const WChronoTestTouchComponent* const Touch = Entity->FindComponent<WChronoTestTouchComponent>();
			REQUIRE(Touch != nullptr);
			const FTransform World = Entity->GetWorldTransform();
			FPlayedBody& PlayedBody = Played.Bodies.emplace_back();
			PlayedBody.Name = Entity->GetName();
			PlayedBody.Location = World.Location - EndOffset;
			PlayedBody.Rotation = World.Rotation;
			PlayedBody.Calls = Touch->Calls;
			const bool bHasCollided = std::ranges::any_of(
				Touch->Calls, [](const std::string& Call) { return Call.starts_with("CollisionBegin "); });
			if (bHasCollided)
			{
				PlayedBody.LastPoint = Touch->LastPoint - EndOffset;
				PlayedBody.LastNormal = Touch->LastNormal;
			}
		}

		for (const FSceneRay& Ray : GetSceneRays())
		{
			TObjectPtr<WEntity> HitEntity;
			FPlayedRay& PlayedRay = Played.Rays.emplace_back();
			const bool bHasHit = Game.GetScene().RayCastPhysics(
				EndOffset + Ray.Start, Ray.Direction, RayLength, HitEntity, PlayedRay.Point, PlayedRay.Normal);
			if (bHasHit)
			{
				REQUIRE(HitEntity != nullptr);
				PlayedRay.Name = HitEntity->GetName();
				PlayedRay.Point -= EndOffset;
			}
		}
		CHECK(CountProblems(Game.GetMessages()) == 0);
		return Played;
	}

	/** Returns the body of a name among those of a game of the test scene, which the test expects to be there. */
	const FPlayedBody& FindPlayedBody(const FPlayedScene& Played, std::string_view Name)
	{
		const auto Found = std::ranges::find_if(
			Played.Bodies, [Name](const FPlayedBody& PlayedBody) { return PlayedBody.Name == Name; });
		REQUIRE(Found != Played.Bodies.end());
		return *Found;
	}

	/**
	 * The step of double precision where a game of the test scene that is rebased in its middle ends: its bodies end
	 * within two sectors of the new origin, and so between one and two sectors from it along an axis or nearer, where
	 * neighbouring numbers are 2^-42 metres apart at most.
	 */
	double GetRebasedEndStep()
	{
		return GetStepAt(FWorldSector::SectorSize);
	}

	/** Returns how far apart two places are along the axis on which they are furthest apart. */
	double GetLargestAxisDifference(const FVector& First, const FVector& Second)
	{
		const FVector Difference = glm::abs(First - Second);
		return std::max({Difference.x, Difference.y, Difference.z});
	}

	/**
	 * Checks that the test scene, placed a distance from the origin along each axis, ends a game as it ends one at the
	 * origin: the physics is given the same numbers in both, and gives back the same, so the places differ only by the
	 * rounding of the physics origin added back, and the rotations, the normals and what the bodies are told not at
	 * all. A game that is not rebased has one tolerance, the step of double precision at the distance.
	 *
	 * A game that is rebased has two. The places of its bodies and the points of its rays are made after the move, of
	 * the numbers of the physics and a physics origin within two sectors of zero, so they are within the step where
	 * the game ends (GetRebasedEndStep): what a far game gets back from the move is its precision. The point of the
	 * last collision that began was told before the move, rounded where the game was then, and moved by the shift, so
	 * it is within the larger of that step and the step at the distance.
	 *
	 * @return How far the place of a body is from where it ends at the origin, for the body that is furthest from it,
	 *         along the axis on which it is furthest.
	 */
	double CheckSameAsAtOrigin(double Distance, ESceneRebase Rebase = ESceneRebase::No)
	{
		const FPlayedScene AtOrigin = PlayTestScene(FVector(0.0));
		const FPlayedScene FarAway = PlayTestScene(FVector(Distance, -Distance, Distance), Rebase);
		// A place with the physics origin added is the nearest number there, at most half a step from where it is.
		const bool bIsRebased = Rebase == ESceneRebase::Yes;
		const double PlaceTolerance = bIsRebased ? GetRebasedEndStep() : GetStepAt(Distance);
		const double ToldTolerance =
			bIsRebased ? std::max(GetStepAt(Distance), GetRebasedEndStep()) : GetStepAt(Distance);

		double LargestDifference = 0.0;
		REQUIRE(FarAway.Bodies.size() == AtOrigin.Bodies.size());
		for (std::size_t Index = 0; Index < AtOrigin.Bodies.size(); ++Index)
		{
			const FPlayedBody& Near = AtOrigin.Bodies[Index];
			const FPlayedBody& Far = FarAway.Bodies[Index];
			CAPTURE(Near.Name);
			CHECK(Far.Name == Near.Name);
			CheckNear(Far.Location, Near.Location, PlaceTolerance);
			LargestDifference = std::max(LargestDifference, GetLargestAxisDifference(Far.Location, Near.Location));
			CHECK(Far.Rotation == Near.Rotation);
			CHECK(Far.Calls == Near.Calls);
			REQUIRE(Far.LastPoint.has_value() == Near.LastPoint.has_value());
			if (Near.LastPoint.has_value())
			{
				CheckNear(*Far.LastPoint, *Near.LastPoint, ToldTolerance);
				CHECK(Far.LastNormal == Near.LastNormal);
			}
		}

		REQUIRE(FarAway.Rays.size() == AtOrigin.Rays.size());
		for (std::size_t Index = 0; Index < AtOrigin.Rays.size(); ++Index)
		{
			const FPlayedRay& Near = AtOrigin.Rays[Index];
			const FPlayedRay& Far = FarAway.Rays[Index];
			CAPTURE(Index);
			CHECK(Far.Name == Near.Name);
			CheckNear(Far.Point, Near.Point, PlaceTolerance);
			CHECK(Far.Normal == Near.Normal);
		}
		return LargestDifference;
	}
}

TEST_SUITE("FChronoPhysicsTestScene")
{
	TEST_CASE("The test scene has a body of every motion and a collider of every kind, placed at eighths of a metre")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		const FChronoPhysicsTestScene Scene(Game, FVector(0.0));

		const std::vector<WRigidBodyComponent*> Bodies = Scene.GetBodies();
		for (const TEnumValueName<EBodyMotion>& Motion : TEnumNames<EBodyMotion>::Values)
		{
			CAPTURE(Motion.Name);
			CHECK(std::ranges::any_of(
				Bodies, [&Motion](const WRigidBodyComponent* Body) { return Body->Motion == Motion.Value; }));
		}
		for (const WRigidBodyComponent* const Body : Bodies)
		{
			const WEntity* const Entity = Body->GetOwner();
			CAPTURE(Entity->GetName());
			CHECK(Entity->GetParent() == nullptr);
			CHECK(IsOnEighths(Entity->GetWorldTransform().Location));
		}
		// The first body is where the physics origin is, at every offset of whole metres.
		REQUIRE_FALSE(Bodies.empty());
		const FVector First = Bodies.front()->GetOwner()->GetWorldTransform().Location;
		CHECK(First == glm::round(First));
		CHECK(IsOnEighths(Scene.GetCrateMovedLocation()));

		// Every kind of collider that the engine has, found as the editor finds the classes of components.
		const std::vector<WColliderComponent*> Colliders = Game.GetScene().GetComponents<WColliderComponent>();
		for (const WClass* const Class : WClass::GetAllClasses())
		{
			if (Class->IsChildOf(WColliderComponent::StaticClass()) && !Class->IsAbstract())
			{
				CAPTURE(Class->GetName());
				CHECK(std::ranges::any_of(
					Colliders, [Class](const WColliderComponent* Collider) { return Collider->GetClass() == Class; }));
			}
		}
		for (const WColliderComponent* const Collider : Colliders)
		{
			CHECK(IsOnEighths(FVector(Collider->Offset)));
		}
		CHECK(std::ranges::count_if(
				  Colliders, [](const WColliderComponent* Collider) { return Collider->bIsTrigger; }) == 1);
		for (const FSceneRay& Ray : GetSceneRays())
		{
			CHECK(IsOnEighths(Ray.Start));
		}
	}

	TEST_CASE("The kinematic body of the test scene moves by a multiple of 2^-9 metres in each frame, also far out")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		for (const double Distance : {0.0, 1.0e13})
		{
			CAPTURE(Distance);
			const FChronoGame Game;
			FChronoPhysicsTestScene Scene(Game, FVector(Distance, -Distance, Distance));
			Game.BeginPlay();

			FVector Before = GetLocation(Scene.GetPusher());
			for (int32 Frame = 1; Frame <= GameFrameCount; ++Frame)
			{
				Scene.PlayFrames(1);
				const FVector After = GetLocation(Scene.GetPusher());
				// Exactly so far, ten billion kilometres out too, where double precision has nothing between.
				CAPTURE(Frame);
				CHECK(After - Before == FVector(0.0, 0.0, FChronoPhysicsTestScene::PusherStep));
				Before = After;
			}
			const double Steps = FChronoPhysicsTestScene::PusherStep / FChronoPhysicsTestScene::FarStep;
			CHECK(Steps == std::trunc(Steps));
			CHECK(CountProblems(Game.GetMessages()) == 0);
		}
		// The step that the scene names is that of double precision ten billion kilometres out.
		CHECK(GetStepAt(1.0e13) == FChronoPhysicsTestScene::FarStep);
	}

	TEST_CASE("Played at the origin, the bodies of the test scene collide, go through the trigger and come to rest")
	{
		const FScopedChronoPhysicsTest PhysicsTest;

		const FPlayedScene Played = PlayTestScene(FVector(0.0));

		const FPlayedBody& Ball = FindPlayedBody(Played, "Ball");
		CHECK(Ball.Calls == std::vector<std::string>{"TriggerEnter Zone", "TriggerLeave Zone", "CollisionBegin Floor"});
		CheckNear(Ball.Location, FVector(3.0, BallRadius, 0.0), 1.0e-2);
		CHECK(
			FindPlayedBody(Played, "Zone").Calls == std::vector<std::string>{"TriggerEnter Ball", "TriggerLeave Ball"});
		const FPlayedBody& Capsule = FindPlayedBody(Played, "Capsule");
		CHECK(Capsule.Calls == std::vector<std::string>{"CollisionBegin Shelf"});
		CheckNear(Capsule.Location, FVector(-3.0, 1.25, 0.0), 1.0e-2);
		// Crate lands, is lifted off the floor by the move and lands again, in Pusher's way.
		const FPlayedBody& Crate = FindPlayedBody(Played, "Crate");
		REQUIRE(Crate.Calls.size() >= 4);
		CHECK(std::vector<std::string>(Crate.Calls.begin(), Crate.Calls.begin() + 3) ==
			std::vector<std::string>{"CollisionBegin Floor", "CollisionEnd Floor", "CollisionBegin Floor"});
		CHECK(std::ranges::count(Crate.Calls, "CollisionBegin Pusher") >= 1);
		// Pusher ends with its front at 2 metres along Z, and Crate before it.
		CheckNear(Crate.Location.y, 0.25, 1.0e-2);
		CHECK(Crate.Location.z >= 2.25 - 1.0e-2);

		const std::vector<FSceneRay> Rays = GetSceneRays();
		REQUIRE(Played.Rays.size() == Rays.size());
		for (std::size_t Index = 0; Index < Rays.size(); ++Index)
		{
			CAPTURE(Rays[Index].Target);
			CHECK(Played.Rays[Index].Name == Rays[Index].Target);
		}
	}

	TEST_CASE("Played 120 frames 1,000 km from the origin, the test scene ends as at the origin, told the same")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		CheckSameAsAtOrigin(1.0e6);
	}

	TEST_CASE("Played 120 frames 10 billion km from the origin, the test scene ends as at the origin, told the same")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const double LargestDifference = CheckSameAsAtOrigin(1.0e13);
		// Out there the places are whole steps of 2^-9 metres, so a body ends further from where it ends at the origin
		// than a game rebased near its bodies may: the tolerance of a rebased game tells the two apart.
		CHECK_MESSAGE(LargestDifference > GetRebasedEndStep(),
			"the largest difference of a body's place from the game at the origin is ",
			LargestDifference,
			" metres");
	}

	TEST_CASE("Rebased in the middle of its game at the origin, the test scene ends as the game not rebased")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		CheckSameAsAtOrigin(0.0, ESceneRebase::Yes);
	}

	TEST_CASE("Rebased in the middle of its game 1,000 km from the origin, the test scene ends as at the origin")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		CheckSameAsAtOrigin(1.0e6, ESceneRebase::Yes);
	}

	TEST_CASE("Rebased in the middle of its game 10 billion km from the origin, the test scene ends as at the origin")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		CheckSameAsAtOrigin(1.0e13, ESceneRebase::Yes);
	}

	TEST_CASE("A game of the test scene that is rebased in its middle ends within two sectors of its new origin")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		for (const double Distance : {0.0, 1.0e6, 1.0e13})
		{
			CAPTURE(Distance);
			const FChronoGame Game;
			FChronoPhysicsTestScene Scene(Game, FVector(Distance, -Distance, Distance));
			Game.BeginPlay();
			Scene.PlayFrames(RebaseFrame);
			const FWorldSector NewOrigin = FindRebaseOrigin(FWorldSector(), FVector(Distance, -Distance, Distance));
			REQUIRE(Game.GetScene().SetWorldOrigin(NewOrigin));
			Scene.PlayFrames(GameFrameCount - RebaseFrame);

			// Measured from the new origin, the offset is the sector nearest to it and one more along each axis away.
			const FVector Offset = Scene.GetOffset();
			for (int32 Axis = 0; Axis < 3; ++Axis)
			{
				CAPTURE(Axis);
				CHECK(std::abs(Offset[Axis]) >= 0.5 * FWorldSector::SectorSize);
				CHECK(std::abs(Offset[Axis]) <= 1.5 * FWorldSector::SectorSize);
			}
			for (const WRigidBodyComponent* const Body : Scene.GetBodies())
			{
				const FVector Location = Body->GetOwner()->GetWorldTransform().Location;
				CAPTURE(Body->GetOwner()->GetName());
				CHECK(std::abs(Location.x) < 2.0 * FWorldSector::SectorSize);
				CHECK(std::abs(Location.y) < 2.0 * FWorldSector::SectorSize);
				CHECK(std::abs(Location.z) < 2.0 * FWorldSector::SectorSize);
			}
			CHECK(CountProblems(Game.GetMessages()) == 0);
		}
	}
}
