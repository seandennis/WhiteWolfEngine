#include "Math/Quat.h"
#include "Math/Vector.h"
#include "Object/ObjectPtr.h"
#include "Physics/BodyMotion.h"
#include "Physics/BoxColliderComponent.h"
#include "Physics/PhysicsRayHit.h"
#include "Physics/PhysicsScene.h"
#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsShapeKind.h"
#include "Physics/RigidBodyComponent.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "TestChronoPhysics.h"
#include "TestSupport/FatalErrorException.h"

#include <doctest/doctest.h>
#include <glm/geometric.hpp>

#include <limits>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

namespace
{
	/** Straight down. */
	const FVector3f Down(0.0f, -1.0f, 0.0f);

	/** What the fatal error of a ray that is not as the interface asks says. */
	constexpr std::string_view RayError = "A physics ray cannot begin at";

	/** Returns a capsule of a radius and a height for a physics scene. */
	FPhysicsShape MakeCapsuleShape(float Radius, float Height)
	{
		FPhysicsShape Shape = MakeBallShape(Radius);
		Shape.Kind = EPhysicsShapeKind::Capsule;
		Shape.Height = Height;
		return Shape;
	}

	/** Checks that a ray met a body at a point, at a distance, with a normal. */
	void CheckHit(const std::optional<FPhysicsRayHit>& Hit,
		int64 Body,
		const FVector& Point,
		double Distance,
		const FVector3f& Normal)
	{
		REQUIRE(Hit.has_value());
		CHECK(Hit->Body == Body);
		CheckNear(Hit->Point, Point, 1.0e-6);
		CheckNear(Hit->Distance, Distance, 1.0e-6);
		CheckNear(glm::dot(Hit->Normal, Normal), 1.0, 1.0e-6);
	}
}

TEST_SUITE("FChronoPhysicsScene")
{
	TEST_CASE("A ray from above meets the top of a box where it is, with the normal straight up, and nothing beside it")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		const FActiveChronoPhysics Physics;
		const std::unique_ptr<IPhysicsScene> Scene = Physics.CreateScene();
		const int64 Box = Scene->AddBody(MakeBody(EBodyMotion::Static, FVector(0.0), {MakeBoxShape(FVector3f(0.5f))}));

		// On the box's own surface, not on Chrono's envelope around it.
		CheckHit(Scene->RayCast(FVector(0.1, 5.0, 0.2), Down, 10.0),
			Box,
			FVector(0.1, 0.5, 0.2),
			4.5,
			FVector3f(0.0f, 1.0f, 0.0f));
		CHECK(Scene->RayCast(FVector(0.1, 5.0, 0.2), Down, 4.5).has_value());
		CHECK_FALSE(Scene->RayCast(FVector(0.1, 5.0, 0.2), Down, 4.49).has_value());
		CHECK_FALSE(Scene->RayCast(FVector(0.51, 5.0, 0.0), Down, 10.0).has_value());
		CHECK_FALSE(Scene->RayCast(FVector(0.0, 5.0, 0.0), FVector3f(0.0f, 1.0f, 0.0f), 10.0).has_value());

		Scene->RemoveBody(Box);
		CHECK_FALSE(Scene->RayCast(FVector(0.1, 5.0, 0.2), Down, 10.0).has_value());
		CHECK(CountProblems(LogCapture.GetMessages()) == 0);
	}

	TEST_CASE("A ray meets the nearer of two bodies, a trigger too, and the lower number of two that are as near")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		const FActiveChronoPhysics Physics;
		const std::unique_ptr<IPhysicsScene> Scene = Physics.CreateScene();
		const std::vector<FPhysicsShape> Shapes = {MakeBoxShape(FVector3f(0.5f))};
		const int64 Far = Scene->AddBody(MakeBody(EBodyMotion::Static, FVector(0.0, -3.0, 0.0), Shapes));
		const int64 Near = Scene->AddBody(MakeBody(EBodyMotion::Static, FVector(0.0), Shapes));
		FPhysicsShape Trigger = MakeBoxShape(FVector3f(0.5f));
		Trigger.bIsTrigger = true;
		const int64 Zone = Scene->AddBody(MakeBody(EBodyMotion::Static, FVector(5.0, 0.0, 0.0), {Trigger}));
		const int64 First = Scene->AddBody(MakeBody(EBodyMotion::Static, FVector(10.0, 0.0, 0.0), Shapes));
		const int64 Second = Scene->AddBody(MakeBody(EBodyMotion::Static, FVector(10.2, 0.0, 0.0), Shapes));

		CheckHit(Scene->RayCast(FVector(0.0, 5.0, 0.0), Down, 10.0),
			Near,
			FVector(0.0, 0.5, 0.0),
			4.5,
			FVector3f(0.0f, 1.0f, 0.0f));
		CheckHit(Scene->RayCast(FVector(0.0, -10.0, 0.0), FVector3f(0.0f, 1.0f, 0.0f), 20.0),
			Far,
			FVector(0.0, -3.5, 0.0),
			6.5,
			FVector3f(0.0f, -1.0f, 0.0f));
		CheckHit(Scene->RayCast(FVector(5.0, 5.0, 0.0), Down, 10.0),
			Zone,
			FVector(5.0, 0.5, 0.0),
			4.5,
			FVector3f(0.0f, 1.0f, 0.0f));
		// Both tops are 4.5 metres below where the ray begins.
		CheckHit(Scene->RayCast(FVector(10.1, 5.0, 0.0), Down, 10.0),
			First,
			FVector(10.1, 0.5, 0.0),
			4.5,
			FVector3f(0.0f, 1.0f, 0.0f));
		CHECK(Second == First + 1);
		CHECK(CountProblems(LogCapture.GetMessages()) == 0);
	}

	TEST_CASE("A ray meets a body where it was moved, turned as it is, before the next step, and where a step took it")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		const FActiveChronoPhysics Physics;
		const std::unique_ptr<IPhysicsScene> Scene = Physics.CreateScene();
		const int64 Plank =
			Scene->AddBody(MakeBody(EBodyMotion::Dynamic, FVector(0.0), {MakeBoxShape(FVector3f(1.0f, 0.5f, 0.25f))}));

		// A quarter turn about Y lays the plank's length along Z.
		Scene->MoveBody(Plank, FVector(0.0, 0.0, -10.0), Turn(90.0f, FVector3f(0.0f, 1.0f, 0.0f)));
		CheckHit(Scene->RayCast(FVector(0.0, 5.0, -10.8), Down, 10.0),
			Plank,
			FVector(0.0, 0.5, -10.8),
			4.5,
			FVector3f(0.0f, 1.0f, 0.0f));
		CHECK_FALSE(Scene->RayCast(FVector(0.8, 5.0, -10.0), Down, 10.0).has_value());

		// Its side, which faces +X once it is turned.
		CheckHit(Scene->RayCast(FVector(5.0, 0.0, -10.0), FVector3f(-1.0f, 0.0f, 0.0f), 10.0),
			Plank,
			FVector(0.25, 0.0, -10.0),
			4.75,
			FVector3f(1.0f, 0.0f, 0.0f));

		StepFrames(*Scene, 30);
		const FVector Fallen = Scene->GetBodyState(Plank).Location;
		CheckHit(Scene->RayCast(FVector(0.0, 5.0, -10.0), Down, 20.0),
			Plank,
			FVector(0.0, Fallen.y + 0.5, -10.0),
			4.5 - Fallen.y,
			FVector3f(0.0f, 1.0f, 0.0f));
		CHECK(CountProblems(LogCapture.GetMessages()) == 0);
	}

	TEST_CASE("A ray meets balls, capsules and both sides of a mesh's triangles on their surfaces")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		const FActiveChronoPhysics Physics;
		const std::unique_ptr<IPhysicsScene> Scene = Physics.CreateScene();
		const int64 Ball = Scene->AddBody(MakeBody(EBodyMotion::Static, FVector(0.0), {MakeBallShape(0.5f)}));
		const int64 Upright =
			Scene->AddBody(MakeBody(EBodyMotion::Static, FVector(5.0, 0.0, 0.0), {MakeCapsuleShape(0.5f, 1.0f)}));
		FPhysicsBodyDescription Lying =
			MakeBody(EBodyMotion::Static, FVector(10.0, 0.0, 0.0), {MakeCapsuleShape(0.5f, 1.0f)});
		Lying.Rotation = Turn(90.0f, FVector3f(0.0f, 0.0f, 1.0f));
		const int64 LyingCapsule = Scene->AddBody(Lying);
		FPhysicsShape Mesh;
		Mesh.Kind = EPhysicsShapeKind::Mesh;
		Mesh.Offset = FVector3f(0.0f, 1.0f, 0.0f);
		Mesh.Vertices = {FVector3f(-2.0f, 0.0f, -2.0f), FVector3f(-2.0f, 0.0f, 2.0f), FVector3f(2.0f, 0.0f, 0.0f)};
		Mesh.Indices = {0, 1, 2};
		const int64 Triangle = Scene->AddBody(MakeBody(EBodyMotion::Static, FVector(0.0, 0.0, 20.0), {Mesh}));

		CheckHit(Scene->RayCast(FVector(0.0, 0.0, 5.0), FVector3f(0.0f, 0.0f, -1.0f), 10.0),
			Ball,
			FVector(0.0, 0.0, 0.5),
			4.5,
			FVector3f(0.0f, 0.0f, 1.0f));
		CheckHit(Scene->RayCast(FVector(0.3, 0.0, 5.0), FVector3f(0.0f, 0.0f, -1.0f), 10.0),
			Ball,
			FVector(0.3, 0.0, 0.4),
			4.6,
			FVector3f(0.6f, 0.0f, 0.8f));

		// The side of the straight part, and the top of the upper half ball.
		CheckHit(Scene->RayCast(FVector(5.0, 0.3, 5.0), FVector3f(0.0f, 0.0f, -1.0f), 10.0),
			Upright,
			FVector(5.0, 0.3, 0.5),
			4.5,
			FVector3f(0.0f, 0.0f, 1.0f));
		CheckHit(Scene->RayCast(FVector(5.0, 5.0, 0.0), Down, 10.0),
			Upright,
			FVector(5.0, 1.0, 0.0),
			4.0,
			FVector3f(0.0f, 1.0f, 0.0f));
		// Lying along X, its straight part reaches half a metre from its middle, and its half balls beyond.
		CheckHit(Scene->RayCast(FVector(10.4, 5.0, 0.0), Down, 10.0),
			LyingCapsule,
			FVector(10.4, 0.5, 0.0),
			4.5,
			FVector3f(0.0f, 1.0f, 0.0f));
		CheckHit(Scene->RayCast(FVector(10.8, 5.0, 0.0), Down, 10.0),
			LyingCapsule,
			FVector(10.8, 0.4, 0.0),
			4.6,
			FVector3f(0.6f, 0.8f, 0.0f));
		CHECK_FALSE(Scene->RayCast(FVector(11.01, 0.0, 5.0), FVector3f(0.0f, 0.0f, -1.0f), 10.0).has_value());

		// The triangle faces up, and is met from below as well, with the normal towards the ray.
		CheckHit(Scene->RayCast(FVector(0.0, 5.0, 20.0), Down, 10.0),
			Triangle,
			FVector(0.0, 1.0, 20.0),
			4.0,
			FVector3f(0.0f, 1.0f, 0.0f));
		CheckHit(Scene->RayCast(FVector(0.0, -5.0, 20.0), FVector3f(0.0f, 1.0f, 0.0f), 10.0),
			Triangle,
			FVector(0.0, 1.0, 20.0),
			6.0,
			FVector3f(0.0f, -1.0f, 0.0f));
		CHECK_FALSE(Scene->RayCast(FVector(1.5, 5.0, 21.0), Down, 10.0).has_value());
		CHECK(CountProblems(LogCapture.GetMessages()) == 0);
	}

	TEST_CASE("A ray that begins inside a box, a ball or a capsule does not meet it, and meets what is beyond it")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		const FActiveChronoPhysics Physics;
		const std::unique_ptr<IPhysicsScene> Scene = Physics.CreateScene();
		const int64 Floor = AddFloor(*Scene);
		Scene->AddBody(MakeBody(EBodyMotion::Static, FVector(-3.0, 1.0, 0.0), {MakeBoxShape(FVector3f(0.5f))}));
		Scene->AddBody(MakeBody(EBodyMotion::Static, FVector(0.0, 1.0, 0.0), {MakeBallShape(0.5f)}));
		Scene->AddBody(MakeBody(EBodyMotion::Static, FVector(3.0, 2.5, 0.0), {MakeCapsuleShape(0.5f, 2.0f)}));

		// The last begins in the middle of the capsule's straight part, a metre above the middle of its lower half
		// ball.
		for (const FVector& Inside : {FVector(-3.0, 1.2, 0.0), FVector(0.0, 1.2, 0.0), FVector(3.0, 2.5, 0.0)})
		{
			CAPTURE(Inside.x);
			CheckHit(Scene->RayCast(Inside, Down, 10.0),
				Floor,
				FVector(Inside.x, FloorTop, 0.0),
				Inside.y - FloorTop,
				FVector3f(0.0f, 1.0f, 0.0f));
		}
		CHECK(CountProblems(LogCapture.GetMessages()) == 0);
	}

	TEST_CASE(
		"A ray that begins or goes where no number is, goes along no unit length, or reaches no distance is fatal")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		const FActiveChronoPhysics Physics;
		const std::unique_ptr<IPhysicsScene> Scene = Physics.CreateScene();
		AddFloor(*Scene);
		const FVector Start(0.0, 5.0, 0.0);
		constexpr double NotANumber = std::numeric_limits<double>::quiet_NaN();
		constexpr double Infinity = std::numeric_limits<double>::infinity();
		constexpr float NotANumberFloat = std::numeric_limits<float>::quiet_NaN();

		for (const FVector& BadStart : {FVector(NotANumber, 5.0, 0.0), FVector(0.0, Infinity, 0.0)})
		{
			CHECK_THROWS_AS(static_cast<void>(Scene->RayCast(BadStart, Down, 10.0)), FFatalErrorException);
			CHECK(IsLastFatalError(LogCapture, RayError));
		}
		for (const FVector3f& BadDirection : {FVector3f(0.0f),
				 FVector3f(0.0f, -2.0f, 0.0f),
				 FVector3f(0.0f, -0.999f, 0.0f),
				 FVector3f(NotANumberFloat, -1.0f, 0.0f)})
		{
			CHECK_THROWS_AS(static_cast<void>(Scene->RayCast(Start, BadDirection, 10.0)), FFatalErrorException);
			CHECK(IsLastFatalError(LogCapture, RayError));
		}
		for (const double BadDistance : {0.0, -1.0, Infinity, NotANumber})
		{
			CAPTURE(BadDistance);
			CHECK_THROWS_AS(static_cast<void>(Scene->RayCast(Start, Down, BadDistance)), FFatalErrorException);
			CHECK(IsLastFatalError(LogCapture, RayError));
		}
		// A direction that rounding has taken a little from unit length is taken.
		CHECK(Scene->RayCast(Start, FVector3f(0.0f, -1.00005f, 0.0f), 10.0).has_value());
	}

	TEST_CASE("A game's ray meets the entity of the collider that it meets first")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		WEntity* const Floor = Game.AddFloor()->GetOwner();
		const WRigidBodyComponent* const Crate = Game.AddBody(FVector(2.0, 1.0, 0.0), EBodyMotion::Static);
		FChronoGame::AddBox(*Crate, FVector3f(0.5f));

		Game.BeginPlay();
		Game.StepFrames(1);

		TObjectPtr<WEntity> Entity;
		FVector Point(0.0);
		FVector3f Normal(0.0f);
		REQUIRE(Game.GetScene().RayCastPhysics(FVector(2.0, 5.0, 0.0), Down, 10.0, Entity, Point, Normal));
		CHECK(Entity.Get() == Crate->GetOwner());
		CheckNear(Point, FVector(2.0, 1.5, 0.0), 1.0e-6);
		CheckNear(glm::dot(Normal, FVector3f(0.0f, 1.0f, 0.0f)), 1.0, 1.0e-6);
		REQUIRE(Game.GetScene().RayCastPhysics(FVector(-2.0, 5.0, 0.0), Down, 10.0, Entity, Point, Normal));
		CHECK(Entity.Get() == Floor);
		CheckNear(Point, FVector(-2.0, FloorTop, 0.0), 1.0e-6);
		CHECK(CountProblems(Game.GetMessages()) == 0);
	}
}
