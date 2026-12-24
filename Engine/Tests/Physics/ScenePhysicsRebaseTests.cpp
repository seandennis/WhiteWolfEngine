#include "Scene/Scene.h"

#include "Audio/AudioListenerComponent.h"
#include "Audio/AudioSourceComponent.h"
#include "Audio/TestAudio.h"
#include "Math/Quat.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Math/WorldSector.h"
#include "Object/ObjectPtr.h"
#include "Physics/BodyMotion.h"
#include "Physics/BoxColliderComponent.h"
#include "Physics/PhysicsBodyDescription.h"
#include "Physics/PhysicsContact.h"
#include "Physics/PhysicsRayHit.h"
#include "Physics/RigidBodyComponent.h"
#include "Physics/TestPhysics.h"
#include "Scene/Entity.h"
#include "Scene/PlayServices.h"
#include "Scene/TestSceneObjects.h"
#include "TestSupport/ScopedLogCapture.h"

#include <doctest/doctest.h>
#include <glm/gtc/quaternion.hpp>
#include <glm/trigonometric.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <format>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// A game that moves its world origin (D-130): the physics origin moves with the entities by the same whole metres, so
// that the physics backend is given the numbers that the same game not moved gives it, call for call, within the limits
// that the decision names.

namespace
{
	/** The length of a frame in these tests: a quarter of a second. */
	constexpr double QuarterSecond = 0.25;

	/** The frame in whose tick, or after which, a game asks for another origin. */
	constexpr int64 RebaseFrame = 30;

	/** How many frames a game plays. */
	constexpr int64 FrameCount = 60;

	/** The sector that a game is moved to: the places of the scene grow by 1,024 metres along X. */
	const FWorldSector NewOrigin{-1, 0, 0};

	/** The bodies of the yard, numbered by the recording backend in the order that the game makes them. */
	constexpr int64 FloorBody = 1;
	constexpr int64 CrateBody = 2;

	/** Whether a game of the yard moves its origin. */
	enum class ERebase : uint8
	{
		No,
		Yes,
	};

	/** Creates an entity at a place, at the root or below a parent. */
	WEntity* CreateAt(WScene& Scene, const char* Name, const FVector& Location, WEntity* Parent = nullptr)
	{
		WEntity* const Entity = Scene.CreateEntity(Name, Parent);
		REQUIRE(Entity != nullptr);
		FTransform Transform = Entity->GetRelativeTransform();
		Transform.Location = Location;
		Entity->SetRelativeTransform(Transform);
		return Entity;
	}

	/** Gives an entity a rigid body of a motion and a box. */
	void AddBody(WEntity& Entity, EBodyMotion Motion)
	{
		WRigidBodyComponent* const RigidBody = Entity.AddComponent<WRigidBodyComponent>();
		REQUIRE(RigidBody != nullptr);
		RigidBody->Motion = Motion;
		REQUIRE(Entity.AddComponent<WBoxColliderComponent>() != nullptr);
	}

	/** Gives an entity a component that writes down its collisions after a label. */
	void AddTouch(WEntity& Entity, const char* Label)
	{
		WTestTouchComponent* const Touch = Entity.AddComponent<WTestTouchComponent>();
		REQUIRE(Touch != nullptr);
		Touch->Label = Label;
	}

	/** Returns a collision of two bodies, by their numbers, at a point measured from the physics origin. */
	FPhysicsContact MakeCollision(int64 FirstBody, int64 SecondBody)
	{
		FPhysicsContact Contact;
		Contact.FirstBody = FirstBody;
		Contact.SecondBody = SecondBody;
		Contact.Point = FVector(0.5, 0.25, 0.0);
		return Contact;
	}

	/**
	 * The yard: a static floor, a dynamic crate, a dynamic hand below an arm that has no body, at a place where the
	 * hand's world location after the shift is not the location before plus the shift, and a kinematic lift at the
	 * root that a component carries half a metre along X in every second. All but the hand are at places on the grid
	 * of eighths of a metre, which the shift keeps exact.
	 */
	struct FYard
	{
		WEntity* Floor = nullptr;
		WEntity* Crate = nullptr;
		WEntity* Arm = nullptr;
		WEntity* Hand = nullptr;
		WEntity* Lift = nullptr;

		explicit FYard(WScene& Scene)
		{
			Floor = CreateAt(Scene, "Floor", FVector(3.0, 0.0, 0.0));
			AddBody(*Floor, EBodyMotion::Static);
			AddTouch(*Floor, "Floor");
			Crate = CreateAt(Scene, "Crate", FVector(1000.125, 5.25, -2.75));
			AddBody(*Crate, EBodyMotion::Dynamic);
			AddTouch(*Crate, "Crate");
			Arm = CreateAt(Scene, "Arm", FVector(1000.1, 1.0, 0.0));
			Hand = CreateAt(Scene, "Hand", FVector(0.3, 0.7, 0.1), Arm);
			AddBody(*Hand, EBodyMotion::Dynamic);
			Lift = CreateAt(Scene, "Lift", FVector(10.5, 2.25, 0.0));
			AddBody(*Lift, EBodyMotion::Kinematic);
			WTestPlayComponent* const Carrier = Lift->AddComponent<WTestPlayComponent>();
			REQUIRE(Carrier != nullptr);
			Carrier->Label = "Carrier";
			Carrier->Velocity = FVector(0.5, 0.0, 0.0);
		}
	};

	/** What a test does to a game of the yard, in or between its frames. */
	struct FYardScript
	{
		/** Called in the tick of the carrier in every frame, with the scene and the frame's number. */
		std::function<void(WScene& Scene, int64 Frame)> InTick;

		/** Called after every frame, with the scene, the yard and the frame's number. */
		std::function<void(WScene& Scene, const FYard& Yard, int64 Frame)> AfterFrame;

		/** Called before every frame, with the frame's number. */
		std::function<void(int64 Frame)> BeforeFrame;

		/** What the record of the physics calls when a component is told of a touch (FTestPhysicsRecord::OnTouch). */
		std::function<void(WTestTouchComponent& Component, std::string_view Change, WEntity* Other)> OnTouch;
	};

	/**
	 * Plays the yard for FrameCount frames with the tests' recording physics, and returns the calls that the physics
	 * scene was given and the lines that the components and the script wrote, with "Frame N" after each frame.
	 */
	std::vector<std::string> PlayYard(const FYardScript& Script)
	{
		const FScopedSceneTest SceneTest;
		const FScopedPhysicsRecord Record;
		const FScopedTestScene Scene;
		const FYard Yard(*Scene.Get());
		FTestPhysicsRecord::Get().OnTouch = Script.OnTouch;
		FTestComponentStats::Get().OnTick = [&Script](WTestComponent& Component)
		{
			if (Script.InTick)
			{
				Script.InTick(*Component.GetScene(), Component.GetScene()->GetPlayedFrameCount());
			}
		};

		FPlayServices Services;
		Services.PhysicsBackend = WTestPhysicsBackend::StaticClass();
		Scene->BeginPlay(QuarterSecond, Services);
		for (int64 Frame = 1; Frame <= FrameCount; ++Frame)
		{
			if (Script.BeforeFrame)
			{
				Script.BeforeFrame(Frame);
			}
			Scene->StepFrame();
			FTestPhysicsRecord::Get().Calls.push_back(std::format("Frame {}", Frame));
			if (Script.AfterFrame)
			{
				Script.AfterFrame(*Scene.Get(), Yard, Frame);
			}
		}
		Scene->EndPlay();
		return FTestPhysicsRecord::Get().Calls;
	}

	/** Returns the lines after "Frame N". */
	std::vector<std::string> GetLinesAfterFrame(const std::vector<std::string>& Lines, int64 Frame)
	{
		const auto Found = std::ranges::find(Lines, std::format("Frame {}", Frame));
		REQUIRE(Found != Lines.end());
		return std::vector<std::string>(Found + 1, Lines.end());
	}

	/** Returns how many lines begin with a text. */
	std::ptrdiff_t CountLinesStarting(const std::vector<std::string>& Lines, std::string_view Start)
	{
		return std::ranges::count_if(Lines, [Start](const std::string& Line) { return Line.starts_with(Start); });
	}

	/** Writes down the origin that a scene is measured from, after a label, among the calls of the physics. */
	void WriteOrigin(const WScene& Scene, std::string_view Label)
	{
		const FWorldSector Origin = Scene.GetWorldOrigin();
		FTestPhysicsRecord::Get().Calls.push_back(std::format("{} [{}, {}, {}]", Label, Origin.X, Origin.Y, Origin.Z));
	}
}

TEST_SUITE("WScene world origin and physics")
{
	TEST_CASE("The hand of the yard is at a place that a shift by arithmetic would not give")
	{
		// Below its arm, the hand is the sum of the two, which after the shift is another sum than before.
		const FVector Arm(1000.1, 1.0, 0.0);
		const FVector Hand(0.3, 0.7, 0.1);
		const double Shift = 1024.0;
		CHECK((Arm.x + Shift) + Hand.x != (Arm.x + Hand.x) + Shift);
	}

	TEST_CASE(
		"A request from a tick is done at the end of its frame, and the physics is given what it would be without")
	{
		std::vector<std::string> InFrame;
		// The crate touches the floor in the step of the frame, after the tick asked: the floor is told of it with the
		// origin as it was.
		const auto TouchInFrame = [](FYardScript& Script, std::vector<std::string>* OutLines)
		{
			Script.BeforeFrame = [](int64 Frame)
			{
				if (Frame == RebaseFrame)
				{
					FTestPhysicsRecord::Get().Contacts = {MakeCollision(CrateBody, FloorBody)};
				}
			};
			Script.OnTouch = [OutLines](WTestTouchComponent& Component, std::string_view Change, WEntity*)
			{
				if (OutLines != nullptr && Component.Label == "Floor" && Change == "CollisionBegin")
				{
					OutLines->push_back(std::format("Floor told at [{}]", Component.GetScene()->GetWorldOrigin().X));
				}
			};
		};
		FYardScript Rebased;
		TouchInFrame(Rebased, &InFrame);
		Rebased.InTick = [&InFrame](WScene& Scene, int64 Frame)
		{
			if (Frame == RebaseFrame)
			{
				CHECK(Scene.SetWorldOrigin(NewOrigin));
				InFrame.push_back(std::format("Asked, still at [{}]", Scene.GetWorldOrigin().X));
			}
		};
		Rebased.AfterFrame = [](WScene& Scene, const FYard& Yard, int64 Frame)
		{
			if (Frame == RebaseFrame - 1)
			{
				CHECK(Scene.GetWorldOrigin() == FWorldSector());
			}
			if (Frame == RebaseFrame)
			{
				CHECK(Scene.GetWorldOrigin() == NewOrigin);
				CHECK(Yard.Crate->GetRelativeTransform().Location == FVector(2024.125, 5.25, -2.75));
				CHECK(Yard.Arm->GetRelativeTransform().Location == FVector(1000.1 + 1024.0, 1.0, 0.0));
			}
		};
		const FScopedLogCapture Capture;
		FYardScript NotRebased;
		TouchInFrame(NotRebased, nullptr);
		const std::vector<std::string> Moved = PlayYard(Rebased);
		const std::vector<std::string> Still = PlayYard(NotRebased);

		CHECK(InFrame == std::vector<std::string>{"Asked, still at [0]", "Floor told at [0]"});
		const std::vector<std::string> MovedAfter = GetLinesAfterFrame(Moved, RebaseFrame);
		const std::vector<std::string> StillAfter = GetLinesAfterFrame(Still, RebaseFrame);
		CHECK(MovedAfter == StillAfter);
		// The lift was steered in every frame after, and nothing was moved for the shift: not the crate, nor the hand,
		// whose place is no longer what was read back from it plus the shift.
		CHECK(CountLinesStarting(MovedAfter, "SetKinematicTarget 4 ") == FrameCount - RebaseFrame);
		CHECK(CountLinesStarting(Moved, "MoveBody") == 0);
		CHECK(Capture.GetMessages().empty());
	}

	TEST_CASE("A request from a collision callback is done after the telling, and the body that it moved is moved")
	{
		const FPhysicsContact Contact = MakeCollision(CrateBody, FloorBody);
		const auto MakeScript = [&Contact](ERebase Rebase)
		{
			FYardScript Script;
			Script.BeforeFrame = [&Contact](int64 Frame)
			{
				if (Frame == RebaseFrame)
				{
					FTestPhysicsRecord::Get().Contacts = {Contact};
				}
			};
			// Like a portal: the floor's callback puts the crate elsewhere and asks for an origin near it; the crate
			// is told after it, of the same frame, and finds the origin as it was.
			Script.OnTouch = [Rebase](WTestTouchComponent& Component, std::string_view Change, WEntity*)
			{
				WScene* const Scene = Component.GetScene();
				if (Change != "CollisionBegin")
				{
					return;
				}
				if (Component.Label == "Floor")
				{
					Scene->FindEntityByName("Crate")->SetWorldLocation(FVector(500.25, 7.5, 1.0));
					if (Rebase == ERebase::Yes)
					{
						CHECK(Scene->SetWorldOrigin(NewOrigin));
					}
				}
				WriteOrigin(*Scene, std::format("{} told at", Component.Label));
			};
			Script.AfterFrame = [Rebase](WScene& Scene, const FYard&, int64 Frame)
			{
				if (Frame == RebaseFrame)
				{
					CHECK(Scene.GetWorldOrigin() == (Rebase == ERebase::Yes ? NewOrigin : FWorldSector()));
				}
			};
			return Script;
		};

		const FScopedLogCapture Capture;
		const std::vector<std::string> Moved = PlayYard(MakeScript(ERebase::Yes));
		const std::vector<std::string> Still = PlayYard(MakeScript(ERebase::No));

		CHECK(std::ranges::find(Moved, "Floor told at [0, 0, 0]") != Moved.end());
		CHECK(std::ranges::find(Moved, "Crate told at [0, 0, 0]") != Moved.end());
		const std::vector<std::string> MovedAfter = GetLinesAfterFrame(Moved, RebaseFrame);
		const std::vector<std::string> StillAfter = GetLinesAfterFrame(Still, RebaseFrame);
		CHECK(MovedAfter == StillAfter);
		// The next step moves the crate to where the callback put it, in both games, and nothing else.
		CHECK(CountLinesStarting(MovedAfter, "MoveBody") == 1);
		CHECK(CountLinesStarting(MovedAfter, "MoveBody 2 (497.25, 7.5, 1) ") == 1);
		CHECK(Capture.GetMessages().empty());
	}

	TEST_CASE("An entity moved between frames is moved in the next step after the origin moved at once")
	{
		const auto MakeScript = [](ERebase Rebase)
		{
			FYardScript Script;
			Script.AfterFrame = [Rebase](WScene& Scene, const FYard& Yard, int64 Frame)
			{
				if (Frame != RebaseFrame)
				{
					return;
				}
				Yard.Crate->SetWorldLocation(Yard.Crate->GetWorldLocation() + FVector(0.0, 2.5, 0.0));
				if (Rebase == ERebase::Yes)
				{
					CHECK(Scene.SetWorldOrigin(NewOrigin));
					CHECK(Scene.GetWorldOrigin() == NewOrigin);
				}
				// A ray cast between the shift and the step meets the crate where the physics has it, from the same
				// start in the world.
				FTestPhysicsRecord::Get().RayHit = FPhysicsRayHit{CrateBody, FVector(997.125, 5.25, -2.75), {}};
				TObjectPtr<WEntity> HitEntity;
				FVector HitPoint(0.0);
				FVector3f HitNormal(0.0f);
				CHECK(Scene.RayCastPhysics(Yard.Crate->GetWorldLocation(),
					FVector3f(0.0f, -1.0f, 0.0f),
					10.0,
					HitEntity,
					HitPoint,
					HitNormal));
				CHECK(HitEntity.Get() == Yard.Crate);
				const double Added = Rebase == ERebase::Yes ? 1024.0 : 0.0;
				CHECK(HitPoint == FVector(1000.125 + Added, 5.25, -2.75));
				FTestPhysicsRecord::Get().RayHit.reset();
			};
			return Script;
		};

		const FScopedLogCapture Capture;
		const std::vector<std::string> Moved = PlayYard(MakeScript(ERebase::Yes));
		const std::vector<std::string> Still = PlayYard(MakeScript(ERebase::No));

		const std::vector<std::string> MovedAfter = GetLinesAfterFrame(Moved, RebaseFrame);
		const std::vector<std::string> StillAfter = GetLinesAfterFrame(Still, RebaseFrame);
		CHECK(MovedAfter == StillAfter);
		CHECK(CountLinesStarting(MovedAfter, "RayCast (997.125, 7.75, -2.75) ") == 1);
		CHECK(CountLinesStarting(MovedAfter, "MoveBody") == 1);
		CHECK(CountLinesStarting(MovedAfter, "MoveBody 2 (997.125, 7.75, -2.75) ") == 1);
		CHECK(Capture.GetMessages().empty());
	}

	TEST_CASE("An entity turned and not moved between frames is turned in the next step after the origin moved at once")
	{
		const auto MakeScript = [](ERebase Rebase)
		{
			FYardScript Script;
			Script.AfterFrame = [Rebase](WScene& Scene, const FYard& Yard, int64 Frame)
			{
				if (Frame != RebaseFrame)
				{
					return;
				}
				// A quarter turn about Y, at the same place.
				FTransform Transform = Yard.Crate->GetRelativeTransform();
				Transform.Rotation =
					glm::normalize(FQuat(std::sqrt(0.5f), 0.0f, std::sqrt(0.5f), 0.0f) * Transform.Rotation);
				Yard.Crate->SetRelativeTransform(Transform);
				if (Rebase == ERebase::Yes)
				{
					CHECK(Scene.SetWorldOrigin(NewOrigin));
				}
			};
			return Script;
		};

		const FScopedLogCapture Capture;
		const std::vector<std::string> Moved = PlayYard(MakeScript(ERebase::Yes));
		const std::vector<std::string> Still = PlayYard(MakeScript(ERebase::No));

		// The game not moved moves the turned body in the next step, and so does the moved one: a turn is a move.
		const std::vector<std::string> MovedAfter = GetLinesAfterFrame(Moved, RebaseFrame);
		const std::vector<std::string> StillAfter = GetLinesAfterFrame(Still, RebaseFrame);
		CHECK(MovedAfter == StillAfter);
		CHECK(CountLinesStarting(MovedAfter, "MoveBody 2 ") == 1);
		CHECK(Capture.GetMessages().empty());
	}

	TEST_CASE(
		"A body moved or turned and put back exactly after the origin moved is moved by the next step all the same")
	{
		// The limit of D-130 as it is: a body that something had moved when the origin moved is moved by the next step,
		// though by then its entity is back where the physics has the body.
		FVector Way(0.0);
		FQuat Turn(1.0f, 0.0f, 0.0f, 0.0f);
		SUBCASE("moved")
		{
			Way = FVector(0.0, 2.5, 0.0);
		}
		SUBCASE("turned")
		{
			// A quarter turn about Y, at the same place.
			Turn = FQuat(std::sqrt(0.5f), 0.0f, std::sqrt(0.5f), 0.0f);
		}
		const auto MakeScript = [&Way, &Turn](ERebase Rebase)
		{
			FYardScript Script;
			Script.AfterFrame = [&Way, &Turn, Rebase](WScene& Scene, const FYard& Yard, int64 Frame)
			{
				if (Frame != RebaseFrame)
				{
					return;
				}
				const FTransform Before = Yard.Crate->GetRelativeTransform();
				FTransform Changed = Before;
				Changed.Location += Way;
				Changed.Rotation = glm::normalize(Turn * Before.Rotation);
				Yard.Crate->SetRelativeTransform(Changed);
				CHECK(Yard.Crate->GetRelativeTransform() != Before);

				FTransform PutBack = Before;
				if (Rebase == ERebase::Yes)
				{
					CHECK(Scene.SetWorldOrigin(NewOrigin));
					// Exact, as the crate is on the grid of eighths of a metre.
					PutBack.Location.x += 1024.0;
					CHECK(PutBack.Location == FVector(2024.125, 5.25, -2.75));
				}
				Yard.Crate->SetRelativeTransform(PutBack);
			};
			return Script;
		};

		const FScopedLogCapture Capture;
		const std::vector<std::string> Moved = PlayYard(MakeScript(ERebase::Yes));
		const std::vector<std::string> Still = PlayYard(MakeScript(ERebase::No));

		// In the game not moved nothing is left to do.
		std::vector<std::string> MovedAfter = GetLinesAfterFrame(Moved, RebaseFrame);
		const std::vector<std::string> StillAfter = GetLinesAfterFrame(Still, RebaseFrame);
		CHECK(CountLinesStarting(StillAfter, "MoveBody") == 0);
		// In the moved one the crate is moved once, by the first call of the next step, to where it is already and
		// turned as it is already, and nothing else differs.
		CHECK(CountLinesStarting(MovedAfter, "MoveBody") == 1);
		REQUIRE(!MovedAfter.empty());
		CHECK(MovedAfter.front() == "MoveBody 2 (997.125, 5.25, -2.75) (1, 0, 0, 0)");
		std::erase_if(MovedAfter, [](const std::string& Line) { return Line.starts_with("MoveBody 2 "); });
		CHECK(MovedAfter == StillAfter);
		CHECK(Capture.GetMessages().empty());
	}

	TEST_CASE("A component that is told of a move between frames finds the physics moved with it")
	{
		// The carrier casts a ray from the crate's place in the world: as it is told in the moved game, and at the
		// same point of the other game. The recording backend is given no hit, so the ray meets nothing.
		const auto CastFromCrate = [](const WScene& Scene)
		{
			TObjectPtr<WEntity> HitEntity;
			FVector HitPoint(0.0);
			FVector3f HitNormal(0.0f);
			CHECK_FALSE(Scene.RayCastPhysics(Scene.FindEntityByName("Crate")->GetWorldLocation(),
				FVector3f(0.0f, -1.0f, 0.0f),
				10.0,
				HitEntity,
				HitPoint,
				HitNormal));
		};
		const auto MakeScript = [&CastFromCrate](ERebase Rebase)
		{
			FYardScript Script;
			Script.AfterFrame = [Rebase, &CastFromCrate](WScene& Scene, const FYard&, int64 Frame)
			{
				if (Frame != RebaseFrame)
				{
					return;
				}
				if (Rebase == ERebase::No)
				{
					CastFromCrate(Scene);
					return;
				}
				FTestComponentStats::Get().OnWorldOriginShifted = [&CastFromCrate](
																	  WTestComponent& Component, const FVector&)
				{
					if (Component.Label == "Carrier")
					{
						CastFromCrate(*Component.GetScene());
					}
				};
				CHECK(Scene.SetWorldOrigin(NewOrigin));
				FTestComponentStats::Get().OnWorldOriginShifted = nullptr;
			};
			return Script;
		};

		const FScopedLogCapture Capture;
		const std::vector<std::string> Moved = PlayYard(MakeScript(ERebase::Yes));
		const std::vector<std::string> Still = PlayYard(MakeScript(ERebase::No));

		const std::vector<std::string> MovedAfter = GetLinesAfterFrame(Moved, RebaseFrame);
		const std::vector<std::string> StillAfter = GetLinesAfterFrame(Still, RebaseFrame);
		CHECK(MovedAfter == StillAfter);
		CHECK(CountLinesStarting(MovedAfter, "RayCast (997.125, 5.25, -2.75) ") == 1);
		CHECK(Capture.GetMessages().empty());
	}

	TEST_CASE("A kinematic body below a turned parent is steered within a step of double precision of the same game")
	{
		// The target is the place of the body measured from the physics origin: the parent's place plus the turned
		// offset, less the origin. After the shift the sum is made 1,024 metres further out, where double precision
		// is coarser, and its last bit can come out another; such a parent is found by numbers.
		const FQuat Turned = glm::angleAxis(glm::radians(30.0f), FVector3f(0.0f, 1.0f, 0.0f));
		const FVector Offset(0.3, 0.1, 0.7);
		const FVector PhysicsOrigin(1000.0, 0.0, 0.0);
		std::optional<FVector> Found;
		FVector TargetBefore(0.0);
		FVector TargetAfter(0.0);
		for (int32 Step = 0; Step < 64 && !Found.has_value(); ++Step)
		{
			const FVector Parent(1000.0 + Step * 0.0078125, 0.0, 0.0);
			FTransform ParentTransform;
			ParentTransform.Location = Parent;
			ParentTransform.Rotation = Turned;
			FTransform ChildTransform;
			ChildTransform.Location = Offset;
			const FVector Before = FTransform::Combine(ParentTransform, ChildTransform).Location - PhysicsOrigin;
			ParentTransform.Location.x += 1024.0;
			const FVector After = FTransform::Combine(ParentTransform, ChildTransform).Location -
				(PhysicsOrigin + FVector(1024.0, 0.0, 0.0));
			if (Before != After)
			{
				Found = Parent;
				TargetBefore = Before;
				TargetAfter = After;
			}
		}
		REQUIRE_MESSAGE(Found.has_value(), "no parent of 64 tried gives another target after the shift");

		const auto Play = [&Found, &Turned, &Offset](ERebase Rebase)
		{
			const FScopedSceneTest SceneTest;
			const FScopedPhysicsRecord Record;
			const FScopedTestScene Scene;
			// The physics origin is at this first body, 1,000 metres along X.
			WEntity* const Anchor = CreateAt(*Scene.Get(), "Anchor", FVector(1000.0, 0.0, 0.0));
			AddBody(*Anchor, EBodyMotion::Static);
			WEntity* const Parent = CreateAt(*Scene.Get(), "Parent", *Found);
			FTransform Transform = Parent->GetRelativeTransform();
			Transform.Rotation = Turned;
			Parent->SetRelativeTransform(Transform);
			WEntity* const Lift = CreateAt(*Scene.Get(), "Lift", Offset, Parent);
			AddBody(*Lift, EBodyMotion::Kinematic);
			FPlayServices Services;
			Services.PhysicsBackend = WTestPhysicsBackend::StaticClass();
			Scene->BeginPlay(QuarterSecond, Services);
			Scene->StepFrame();
			if (Rebase == ERebase::Yes)
			{
				REQUIRE(Scene->SetWorldOrigin(NewOrigin));
			}
			Scene->StepFrame();
			Scene->EndPlay();
			return FTestPhysicsRecord::Get().FindCalls({"SetKinematicTarget"});
		};
		const std::vector<std::string> Moved = Play(ERebase::Yes);
		const std::vector<std::string> Still = Play(ERebase::No);

		REQUIRE(Moved.size() == 2);
		REQUIRE(Still.size() == 2);
		CHECK(Moved[0] == Still[0]);
		// The record's limit, seen: the target after the shift is another number, by the last bit. Each game is given
		// the sum that the test worked out for it, as the record writes a place (the rotation, which the test does not
		// work out, follows it on the line).
		CHECK(Moved[1] != Still[1]);
		CHECK(
			Still[1].starts_with(std::format("SetKinematicTarget 2 {} ", FTestPhysicsRecord::Describe(TargetBefore))));
		CHECK(Moved[1].starts_with(std::format("SetKinematicTarget 2 {} ", FTestPhysicsRecord::Describe(TargetAfter))));
		// A step of double precision between 1,024 and 2,048 metres, where the moved sum is made, apart at most.
		const double Step = std::ldexp(1.0, -42);
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			CAPTURE(Axis);
			CHECK(std::abs(TargetAfter[Axis] - TargetBefore[Axis]) <= Step);
		}
	}

	TEST_CASE("A game moved before it has made a body measures its physics from where its first body then is")
	{
		// Both at the root and on the grid of eighths of a metre, which the shift keeps exact.
		const auto Play = [](ERebase Rebase, std::vector<FPhysicsBodyDescription>& OutMadeBodies)
		{
			const FScopedSceneTest SceneTest;
			const FScopedPhysicsRecord Record;
			const FScopedTestScene Scene;
			WEntity* const Floor = CreateAt(*Scene.Get(), "Floor", FVector(3.0, 0.0, 0.0));
			AddBody(*Floor, EBodyMotion::Static);
			WEntity* const Crate = CreateAt(*Scene.Get(), "Crate", FVector(1000.125, 5.25, -2.75));
			AddBody(*Crate, EBodyMotion::Dynamic);
			FPlayServices Services;
			Services.PhysicsBackend = WTestPhysicsBackend::StaticClass();
			Scene->BeginPlay(QuarterSecond, Services);
			if (Rebase == ERebase::Yes)
			{
				REQUIRE(Scene->SetWorldOrigin(NewOrigin));
			}
			Scene->StepFrame();
			Scene->StepFrame();
			Scene->EndPlay();
			OutMadeBodies = FTestPhysicsRecord::Get().MadeBodies;
			return FTestPhysicsRecord::Get().Calls;
		};
		const FScopedLogCapture Capture;
		std::vector<FPhysicsBodyDescription> MovedBodies;
		std::vector<FPhysicsBodyDescription> StillBodies;
		const std::vector<std::string> Moved = Play(ERebase::Yes, MovedBodies);
		const std::vector<std::string> Still = Play(ERebase::No, StillBodies);

		// From the first call on, and the bodies made where the other game makes them: the floor at the physics
		// origin, which is where the first body is after the shift.
		CHECK(Moved == Still);
		REQUIRE(MovedBodies.size() == 2);
		REQUIRE(StillBodies.size() == 2);
		CHECK(MovedBodies[0].Location == FVector(0.0));
		CHECK(MovedBodies == StillBodies);
		CHECK(Capture.GetMessages().empty());
	}

	TEST_CASE("A game moved before it has made a body across zero from a first body at a half metre is a metre off")
	{
		// The limit of D-130 as it is: the physics origin is the first body's place rounded to whole metres, a half
		// away from zero, and a move that takes a first body at a half to the other side of zero along an axis rounds
		// it the other way.
		const auto Play = [](ERebase Rebase)
		{
			const FScopedSceneTest SceneTest;
			const FScopedPhysicsRecord Record;
			const FScopedTestScene Scene;
			WEntity* const Floor = CreateAt(*Scene.Get(), "Floor", FVector(-0.5, 0.0, 0.0));
			AddBody(*Floor, EBodyMotion::Static);
			FPlayServices Services;
			Services.PhysicsBackend = WTestPhysicsBackend::StaticClass();
			Scene->BeginPlay(QuarterSecond, Services);
			if (Rebase == ERebase::Yes)
			{
				// A shift of 1,024 metres along X, which puts the floor at 1,023.5 metres.
				REQUIRE(Scene->SetWorldOrigin(FWorldSector{-1, 0, 0}));
			}
			Scene->StepFrame();
			Scene->EndPlay();
			REQUIRE(FTestPhysicsRecord::Get().MadeBodies.size() == 1);
			return FTestPhysicsRecord::Get().MadeBodies[0].Location;
		};
		const FScopedLogCapture Capture;

		// Not moved, -0.5 is rounded to -1, and the floor is made half a metre above that.
		CHECK(Play(ERebase::No) == FVector(0.5, 0.0, 0.0));
		// Moved, 1,023.5 is rounded to 1,024, and the floor is made half a metre below it: a metre from where the game
		// not moved has it.
		CHECK(Play(ERebase::Yes) == FVector(-0.5, 0.0, 0.0));
		CHECK(Capture.GetMessages().empty());
	}

	TEST_CASE("A game moved before it has made a body is a metre off where the move rounds the body up onto a half")
	{
		// The limit of D-130 as it is: ten billion kilometres out, double precision holds a place to 2^-9 metres, so
		// the move rounds a first body at 0.4995 metres onto the half above it, which is rounded away from zero.
		const auto Play = [](ERebase Rebase)
		{
			const FScopedSceneTest SceneTest;
			const FScopedPhysicsRecord Record;
			const FScopedTestScene Scene;
			WEntity* const Floor = CreateAt(*Scene.Get(), "Floor", FVector(0.4995, 0.0, 0.0));
			AddBody(*Floor, EBodyMotion::Static);
			FPlayServices Services;
			Services.PhysicsBackend = WTestPhysicsBackend::StaticClass();
			Scene->BeginPlay(QuarterSecond, Services);
			if (Rebase == ERebase::Yes)
			{
				// A shift of 1e13 metres along X, which puts the floor at 1e13 + 0.5 metres.
				REQUIRE(Scene->SetWorldOrigin(FWorldSector{-9765625000, 0, 0}));
			}
			Scene->StepFrame();
			Scene->EndPlay();
			REQUIRE(FTestPhysicsRecord::Get().MadeBodies.size() == 1);
			return FTestPhysicsRecord::Get().MadeBodies[0].Location;
		};
		const FScopedLogCapture Capture;

		// Not moved, 0.4995 is rounded to 0, and the floor is made where it is.
		CHECK(Play(ERebase::No) == FVector(0.4995, 0.0, 0.0));
		// Moved, 1e13 + 0.5 is rounded to 1e13 + 1, and the floor is made half a metre below that: the physics origin
		// is a metre from where the game not moved has it.
		CHECK(Play(ERebase::Yes) == FVector(-0.5, 0.0, 0.0));
		CHECK(Capture.GetMessages().empty());
	}

	TEST_CASE("A game rebased in the middle is heard sample for sample as the same game not rebased")
	{
		const auto Hear = [](ERebase Rebase)
		{
			const FAudioTest Test;
			Test.AddListener(FVector(1000.0, 0.0, 0.0));
			WAudioSourceComponent* const Source =
				Test.AddSource(MakeTestSound(MakeTestRamp(4000)), FVector(1003.0, 0.0, -4.0));
			Source->bLoop = true;
			Test.BeginPlay();
			std::vector<float> Heard;
			for (int32 Frame = 1; Frame <= 10; ++Frame)
			{
				if (Rebase == ERebase::Yes && Frame == 5)
				{
					REQUIRE(Test.Scene->SetWorldOrigin(FWorldSector{-3, 0, 7}));
				}
				const std::span<const float> Mix = Test.StepFrame();
				Heard.insert(Heard.end(), Mix.begin(), Mix.end());
			}
			Test.Scene->EndPlay();
			CHECK(GetAudioWarnings(Test.Capture).empty());
			return Heard;
		};

		const std::vector<float> Moved = Hear(ERebase::Yes);
		const std::vector<float> Still = Hear(ERebase::No);

		REQUIRE(Moved.size() == static_cast<std::size_t>(10 * TestAudioFrameSamples * 2));
		CHECK(Moved == Still);
		CHECK(CountHeardTestSamples(Still) > 0);
	}
}
