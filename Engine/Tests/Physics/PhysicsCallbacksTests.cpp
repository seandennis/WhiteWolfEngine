#include "Scene/Component.h"

#include "Logging/LogMessage.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Physics/BodyMotion.h"
#include "Physics/BoxColliderComponent.h"
#include "Physics/PhysicsBodyState.h"
#include "Physics/PhysicsContact.h"
#include "Physics/RigidBodyComponent.h"
#include "Physics/SphereColliderComponent.h"
#include "Physics/TestPhysics.h"
#include "Scene/Entity.h"
#include "Scene/PlayServices.h"
#include "Scene/Scene.h"
#include "Scene/TestSceneObjects.h"
#include "TestSupport/FatalErrorException.h"
#include "TestSupport/ScopedLogCapture.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <format>
#include <initializer_list>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace
{
	/** The length of a frame in these tests: a quarter of a second, which the calls write as "Step 0.25". */
	constexpr double QuarterSecond = 0.25;

	/** The calls of the tests' physics scenes, and the lines that the components wrote between them, in order. */
	using FCalls = std::vector<std::string>;

	/**
	 * The normal of most contacts of these tests: of unit length and with no component zero, so that it reads the same
	 * turned round, "(-0.48, -0.6, -0.64)", where a zero would be written "-0".
	 */
	const FVector3f SlantedNormal(0.48f, 0.6f, 0.64f);

	/** Returns what a game is given to have the tests' recording physics (WTestPhysicsBackend). */
	FPlayServices MakeTestPhysics()
	{
		FPlayServices Services;
		Services.PhysicsBackend = WTestPhysicsBackend::StaticClass();
		return Services;
	}

	/** Returns a contact of two bodies, by their numbers, through shapes that are no trigger. */
	FPhysicsContact MakeCollision(
		int64 FirstBody, int64 SecondBody, const FVector& Point = FVector(0.0), const FVector3f& Normal = SlantedNormal)
	{
		FPhysicsContact Contact;
		Contact.FirstBody = FirstBody;
		Contact.SecondBody = SecondBody;
		Contact.Point = Point;
		Contact.Normal = Normal;
		return Contact;
	}

	/** Returns a contact of two bodies, by their numbers, in which a trigger is one of the shapes that touch. */
	FPhysicsContact MakeTriggerContact(int64 FirstBody, int64 SecondBody)
	{
		FPhysicsContact Contact = MakeCollision(FirstBody, SecondBody);
		Contact.bInvolvesTrigger = true;
		return Contact;
	}

	/** Adds a component that writes down what it is told of collisions and triggers, after a label. */
	WTestTouchComponent* AddTouch(WEntity& Entity, const std::string& Label)
	{
		WTestTouchComponent* const Touch = Entity.AddComponent<WTestTouchComponent>();
		REQUIRE(Touch != nullptr);
		Touch->Label = Label;
		return Touch;
	}

	/**
	 * Creates an entity at a place, below a parent or at the root, with a rigid body of a motion and a component that
	 * writes down what it is told after the entity's name.
	 */
	WEntity* CreateBody(
		WScene& Scene, const std::string& Name, const FVector& Location, EBodyMotion Motion, WEntity* Parent = nullptr)
	{
		WEntity* const Entity = Scene.CreateEntity(Name, Parent);
		REQUIRE(Entity != nullptr);
		FTransform Transform = Entity->GetRelativeTransform();
		Transform.Location = Location;
		Entity->SetRelativeTransform(Transform);
		WRigidBodyComponent* const RigidBody = Entity->AddComponent<WRigidBodyComponent>();
		REQUIRE(RigidBody != nullptr);
		RigidBody->Motion = Motion;
		AddTouch(*Entity, Name);
		return Entity;
	}

	/** Returns true if the last message that was logged mentions Text: the message of a fatal error a test caught. */
	bool LastMessageMentions(const FScopedLogCapture& Capture, std::string_view Text)
	{
		const std::vector<FLogMessage> Messages = Capture.GetMessages();
		return !Messages.empty() && Messages.back().Text.find(Text) != std::string::npos;
	}

	/** A test of what a game tells components of touches: the log, the record of the physics and a scene. */
	struct FTouchTest
	{
		const FScopedLogCapture Capture;
		const FScopedSceneTest SceneTest;
		const FScopedPhysicsRecord Record;
		const FScopedTestScene Scene;

		/** Begins the game of the scene in frames of a quarter of a second, with the tests' recording physics. */
		void BeginPlay() const
		{
			Scene->BeginPlay(QuarterSecond, MakeTestPhysics());
		}

		/**
		 * Plays a frame whose step reports contacts, and returns what was written down after the step in it: what the
		 * components were told, and what they caused.
		 */
		FCalls StepWith(const std::vector<FPhysicsContact>& Contacts) const
		{
			FTestPhysicsRecord& Physics = FTestPhysicsRecord::Get();
			Physics.Contacts = Contacts;
			Physics.Calls.clear();
			Scene->StepFrame();

			const auto Step = std::ranges::find(Physics.Calls, std::format("Step {}", QuarterSecond));
			REQUIRE(Step != Physics.Calls.end());
			return FCalls(std::next(Step), Physics.Calls.end());
		}
	};
}

TEST_SUITE("WComponent physics callbacks")
{
	TEST_CASE("A collision that begins is told to every component of both entities that has begun play")
	{
		const FTouchTest Test;
		// The origin of the physics is (10, 2, 0), where the first body is, rounded.
		WEntity* const Crate = CreateBody(*Test.Scene.Get(), "Crate", FVector(10.4, 2.2, 0.0), EBodyMotion::Dynamic);
		AddTouch(*Crate, "Crate 2");
		WEntity* const Floor = CreateBody(*Test.Scene.Get(), "Floor", FVector(10.0, 0.0, 0.0), EBodyMotion::Static);
		REQUIRE(Crate->GetId() < Floor->GetId());
		Test.BeginPlay();
		// Told first, the crate adds a component to the floor, which has not begun play when the floor is told.
		FTestPhysicsRecord::Get().OnTouch = [Floor](WTestTouchComponent& Component, std::string_view, WEntity*)
		{
			if (Component.Label == "Crate")
			{
				AddTouch(*Floor, "Late");
			}
		};

		// The normal is the way the crate, the second body, pushes the floor; a second point of the pair is not told.
		const FCalls Told = Test.StepWith({MakeCollision(2, 1, FVector(0.5, -0.5, 0.25), SlantedNormal),
			MakeCollision(1, 2, FVector(9.0, 9.0, 9.0), FVector3f(0.0f, 1.0f, 0.0f))});

		CHECK(Told ==
			FCalls{"Crate CollisionBegin Floor (10.5, 1.5, 0.25) (-0.48, -0.6, -0.64)",
				"Crate 2 CollisionBegin Floor (10.5, 1.5, 0.25) (-0.48, -0.6, -0.64)",
				"Floor CollisionBegin Crate (10.5, 1.5, 0.25) (0.48, 0.6, 0.64)"});
		CHECK(GetPhysicsWarnings(Test.Capture).empty());
	}

	TEST_CASE("A collision that goes on is told nothing more, and one that ends is told once to each component")
	{
		const FTouchTest Test;
		CreateBody(*Test.Scene.Get(), "Crate", FVector(0.0, 1.0, 0.0), EBodyMotion::Dynamic);
		CreateBody(*Test.Scene.Get(), "Floor", FVector(0.0), EBodyMotion::Static);
		Test.BeginPlay();

		const FCalls Began = Test.StepWith({MakeCollision(1, 2)});
		const FCalls WentOn = Test.StepWith({MakeCollision(1, 2)});
		const FCalls WentOnElsewhere = Test.StepWith({MakeCollision(2, 1, FVector(3.0, 0.0, 0.0), -SlantedNormal)});
		const FCalls Ended = Test.StepWith({});
		const FCalls AfterEnd = Test.StepWith({});

		CHECK(Began ==
			FCalls{"Crate CollisionBegin Floor (0, 1, 0) (0.48, 0.6, 0.64)",
				"Floor CollisionBegin Crate (0, 1, 0) (-0.48, -0.6, -0.64)"});
		CHECK(WentOn.empty());
		CHECK(WentOnElsewhere.empty());
		CHECK(Ended == FCalls{"Crate CollisionEnd Floor", "Floor CollisionEnd Crate"});
		CHECK(AfterEnd.empty());
	}

	TEST_CASE("Bodies that touch through a trigger enter and leave it, and are told of no collision")
	{
		const FTouchTest Test;
		CreateBody(*Test.Scene.Get(), "Crate", FVector(0.0, 1.0, 0.0), EBodyMotion::Dynamic);
		CreateBody(*Test.Scene.Get(), "Zone", FVector(0.0), EBodyMotion::Static);
		Test.BeginPlay();

		const FCalls Entered = Test.StepWith({MakeTriggerContact(2, 1)});
		const FCalls WentOn = Test.StepWith({MakeTriggerContact(1, 2)});
		const FCalls Left = Test.StepWith({});

		CHECK(Entered == FCalls{"Crate TriggerEnter Zone", "Zone TriggerEnter Crate"});
		CHECK(WentOn.empty());
		CHECK(Left == FCalls{"Crate TriggerLeave Zone", "Zone TriggerLeave Crate"});
	}

	TEST_CASE("A body that touches another through a trigger and a solid collider is told of both, each on its own")
	{
		const FTouchTest Test;
		WEntity* const Crate = CreateBody(*Test.Scene.Get(), "Crate", FVector(0.0, 1.0, 0.0), EBodyMotion::Dynamic);
		WBoxColliderComponent* const Sensor = Crate->AddComponent<WBoxColliderComponent>();
		REQUIRE(Sensor != nullptr);
		Sensor->bIsTrigger = true;
		REQUIRE(Crate->AddComponent<WSphereColliderComponent>() != nullptr);
		CreateBody(*Test.Scene.Get(), "Floor", FVector(0.0), EBodyMotion::Static);
		Test.BeginPlay();

		const FCalls BothBegan = Test.StepWith({MakeTriggerContact(1, 2), MakeCollision(1, 2)});
		const FCalls TriggerLeft = Test.StepWith({MakeCollision(1, 2)});
		const FCalls Swapped = Test.StepWith({MakeTriggerContact(1, 2)});
		const FCalls BothEnded = Test.StepWith({});

		CHECK(BothBegan ==
			FCalls{"Crate TriggerEnter Floor",
				"Floor TriggerEnter Crate",
				"Crate CollisionBegin Floor (0, 1, 0) (0.48, 0.6, 0.64)",
				"Floor CollisionBegin Crate (0, 1, 0) (-0.48, -0.6, -0.64)"});
		CHECK(TriggerLeft == FCalls{"Crate TriggerLeave Floor", "Floor TriggerLeave Crate"});
		CHECK(Swapped ==
			FCalls{"Crate CollisionEnd Floor",
				"Floor CollisionEnd Crate",
				"Crate TriggerEnter Floor",
				"Floor TriggerEnter Crate"});
		CHECK(BothEnded == FCalls{"Crate TriggerLeave Floor", "Floor TriggerLeave Crate"});
		CHECK(GetPhysicsWarnings(Test.Capture).empty());
	}

	TEST_CASE("Components are told after the step, and find every entity where the step put it")
	{
		const FTouchTest Test;
		// The origin of the physics is (0, 5, 0), where the crate is made.
		WEntity* const Crate = CreateBody(*Test.Scene.Get(), "Crate", FVector(0.0, 5.0, 0.0), EBodyMotion::Dynamic);
		CreateBody(*Test.Scene.Get(), "Floor", FVector(0.0), EBodyMotion::Static);
		Test.BeginPlay();
		FTestPhysicsRecord& Physics = FTestPhysicsRecord::Get();
		FPhysicsBodyState Fallen;
		Fallen.Location = FVector(0.0, -4.0, 0.0);
		Physics.StatesAfterNextStep[1] = Fallen;
		Physics.OnTouch = [Crate](WTestTouchComponent& Component, std::string_view, WEntity*)
		{
			FTestPhysicsRecord::Get().Calls.push_back(std::format(
				"{} finds the crate at {}", Component.Label, FTestPhysicsRecord::Describe(Crate->GetWorldLocation())));
		};
		Physics.Contacts = {MakeCollision(1, 2, FVector(0.0, -4.5, 0.0))};
		Physics.Calls.clear();

		Test.Scene->StepFrame();

		CHECK(Physics.Calls ==
			FCalls{"AddBody 1",
				"AddBody 2",
				"Step 0.25",
				"Crate CollisionBegin Floor (0, 0.5, 0) (0.48, 0.6, 0.64)",
				"Crate finds the crate at (0, 1, 0)",
				"Floor CollisionBegin Crate (0, 0.5, 0) (-0.48, -0.6, -0.64)",
				"Floor finds the crate at (0, 1, 0)"});
	}

	TEST_CASE("Ends are told before beginnings, by the identifiers of the pairs' entities, and a trigger first")
	{
		const FTouchTest Test;
		// The bodies are made in the order of the scene, Parent, Child, Root and Far, which is not that of the
		// identifiers, Parent, Root, Child and Far: the pairs go by the identifiers, the lower of a pair first, so that
		// Parent and Far come before Root and Child.
		WEntity* const Parent = CreateBody(*Test.Scene.Get(), "Parent", FVector(0.0), EBodyMotion::Static);
		WEntity* const Root = CreateBody(*Test.Scene.Get(), "Root", FVector(3.0, 0.0, 0.0), EBodyMotion::Static);
		WEntity* const Child =
			CreateBody(*Test.Scene.Get(), "Child", FVector(0.0, 0.0, 3.0), EBodyMotion::Static, Parent);
		WEntity* const Far = CreateBody(*Test.Scene.Get(), "Far", FVector(0.0, 0.0, -3.0), EBodyMotion::Static);
		REQUIRE(Parent->GetId() < Root->GetId());
		REQUIRE(Root->GetId() < Child->GetId());
		REQUIRE(Child->GetId() < Far->GetId());
		constexpr int64 ParentBody = 1;
		constexpr int64 ChildBody = 2;
		constexpr int64 RootBody = 3;
		constexpr int64 FarBody = 4;
		Test.BeginPlay();

		const FCalls Began = Test.StepWith({MakeCollision(RootBody, ChildBody),
			MakeTriggerContact(ChildBody, RootBody),
			MakeCollision(FarBody, ParentBody),
			MakeCollision(ChildBody, ParentBody),
			MakeCollision(RootBody, ParentBody)});
		const FCalls Changed =
			Test.StepWith({MakeCollision(RootBody, ParentBody), MakeTriggerContact(ParentBody, ChildBody)});

		CHECK(Began ==
			FCalls{"Parent CollisionBegin Root (0, 0, 0) (-0.48, -0.6, -0.64)",
				"Root CollisionBegin Parent (0, 0, 0) (0.48, 0.6, 0.64)",
				"Parent CollisionBegin Child (0, 0, 0) (-0.48, -0.6, -0.64)",
				"Child CollisionBegin Parent (0, 0, 0) (0.48, 0.6, 0.64)",
				"Parent CollisionBegin Far (0, 0, 0) (-0.48, -0.6, -0.64)",
				"Far CollisionBegin Parent (0, 0, 0) (0.48, 0.6, 0.64)",
				"Root TriggerEnter Child",
				"Child TriggerEnter Root",
				"Root CollisionBegin Child (0, 0, 0) (0.48, 0.6, 0.64)",
				"Child CollisionBegin Root (0, 0, 0) (-0.48, -0.6, -0.64)"});
		CHECK(Changed ==
			FCalls{"Parent CollisionEnd Child",
				"Child CollisionEnd Parent",
				"Parent CollisionEnd Far",
				"Far CollisionEnd Parent",
				"Root TriggerLeave Child",
				"Child TriggerLeave Root",
				"Root CollisionEnd Child",
				"Child CollisionEnd Root",
				"Parent TriggerEnter Child",
				"Child TriggerEnter Parent"});
	}

	TEST_CASE("An entity that a component destroys when it is told is not told, and nothing is told twice")
	{
		const FTouchTest Test;
		WEntity* const Crate = CreateBody(*Test.Scene.Get(), "Crate", FVector(0.0), EBodyMotion::Dynamic);
		AddTouch(*Crate, "Crate 2");
		CreateBody(*Test.Scene.Get(), "Floor", FVector(0.0, -1.0, 0.0), EBodyMotion::Static);
		CreateBody(*Test.Scene.Get(), "Wall", FVector(2.0, 0.0, 0.0), EBodyMotion::Static);
		Test.BeginPlay();
		FTestPhysicsRecord::Get().OnTouch = [](WTestTouchComponent& Component, std::string_view Change, WEntity* Other)
		{
			if (Component.Label == "Crate" && Change == "CollisionBegin" && Other != nullptr)
			{
				Other->Destroy();
			}
		};

		// The floor's rigid body takes its body out as the floor is destroyed, and the test's physics then reports
		// none of its contacts.
		const std::vector<FPhysicsContact> Contacts = {MakeCollision(1, 2), MakeCollision(2, 3)};
		const FCalls Began = Test.StepWith(Contacts);
		const FCalls Ended = Test.StepWith(Contacts);
		const FCalls AfterEnd = Test.StepWith(Contacts);

		CHECK(Began ==
			FCalls{"Crate CollisionBegin Floor (0, 0, 0) (0.48, 0.6, 0.64)",
				"RemoveBody 2",
				"Crate 2 CollisionBegin null (0, 0, 0) (0.48, 0.6, 0.64)",
				"Wall CollisionBegin null (0, 0, 0) (-0.48, -0.6, -0.64)"});
		CHECK(Ended == FCalls{"Crate CollisionEnd null", "Crate 2 CollisionEnd null", "Wall CollisionEnd null"});
		CHECK(AfterEnd.empty());
		CHECK(Test.Scene->FindEntityByName("Floor") == nullptr);
	}

	TEST_CASE("A body taken out of the physics during a touch ends it, and an entity destroyed is not told")
	{
		const FTouchTest Test;
		CreateBody(*Test.Scene.Get(), "Crate", FVector(0.0), EBodyMotion::Dynamic);
		WEntity* const Floor = CreateBody(*Test.Scene.Get(), "Floor", FVector(0.0, -1.0, 0.0), EBodyMotion::Static);
		WEntity* const Zone = CreateBody(*Test.Scene.Get(), "Zone", FVector(0.0, 1.0, 0.0), EBodyMotion::Static);
		Test.BeginPlay();
		const std::vector<FPhysicsContact> Contacts = {MakeCollision(1, 2), MakeTriggerContact(1, 3)};
		const FCalls Began = Test.StepWith(Contacts);

		// Between two frames, as a component's Tick might: the floor stays without its rigid body, and the zone goes.
		FTestPhysicsRecord::Get().Calls.clear();
		WRigidBodyComponent* const FloorBody = Floor->FindComponent<WRigidBodyComponent>();
		REQUIRE(FloorBody != nullptr);
		FloorBody->Destroy();
		Zone->Destroy();
		const FCalls Removed = FTestPhysicsRecord::Get().Calls;
		const FCalls Ended = Test.StepWith(Contacts);
		const FCalls AfterEnd = Test.StepWith(Contacts);

		CHECK(Began ==
			FCalls{"Crate CollisionBegin Floor (0, 0, 0) (0.48, 0.6, 0.64)",
				"Floor CollisionBegin Crate (0, 0, 0) (-0.48, -0.6, -0.64)",
				"Crate TriggerEnter Zone",
				"Zone TriggerEnter Crate"});
		CHECK(Removed == FCalls{"RemoveBody 2", "RemoveBody 3"});
		CHECK(Ended == FCalls{"Crate CollisionEnd Floor", "Floor CollisionEnd Crate", "Crate TriggerLeave null"});
		CHECK(AfterEnd.empty());
	}

	TEST_CASE("An entity that gets a new body while it touches is told the end of the old pair and a new beginning")
	{
		const FTouchTest Test;
		WEntity* const Crate = CreateBody(*Test.Scene.Get(), "Crate", FVector(0.0, 1.0, 0.0), EBodyMotion::Dynamic);
		CreateBody(*Test.Scene.Get(), "Floor", FVector(0.0), EBodyMotion::Static);
		Test.BeginPlay();
		const FCalls Began = Test.StepWith({MakeCollision(1, 2)});

		// Between two frames: the crate's rigid body goes, taking body 1 out, and a new one comes, which begins in the
		// next frame and is made body 3 by its step. Pairs are kept by bodies, so the crate on the floor is a new pair.
		WRigidBodyComponent* const OldBody = Crate->FindComponent<WRigidBodyComponent>();
		REQUIRE(OldBody != nullptr);
		OldBody->Destroy();
		REQUIRE(Crate->AddComponent<WRigidBodyComponent>() != nullptr);
		// The test's physics reports no contact of the removed body 1.
		const FCalls Replaced = Test.StepWith({MakeCollision(1, 2), MakeCollision(3, 2)});

		CHECK(Began ==
			FCalls{"Crate CollisionBegin Floor (0, 1, 0) (0.48, 0.6, 0.64)",
				"Floor CollisionBegin Crate (0, 1, 0) (-0.48, -0.6, -0.64)"});
		CHECK(FTestPhysicsRecord::Get().FindCalls({"AddBody ", "RemoveBody "}) == FCalls{"AddBody 3"});
		CHECK(Replaced ==
			FCalls{"Crate CollisionEnd Floor",
				"Floor CollisionEnd Crate",
				"Crate CollisionBegin Floor (0, 1, 0) (0.48, 0.6, 0.64)",
				"Floor CollisionBegin Crate (0, 1, 0) (-0.48, -0.6, -0.64)"});
		CHECK(GetPhysicsWarnings(Test.Capture).empty());
	}

	TEST_CASE("The end of a game ends no pair: its components end play and are told nothing of what touched")
	{
		const FTouchTest Test;
		CreateBody(*Test.Scene.Get(), "Crate", FVector(0.0, 1.0, 0.0), EBodyMotion::Dynamic);
		CreateBody(*Test.Scene.Get(), "Floor", FVector(0.0), EBodyMotion::Static);
		CreateBody(*Test.Scene.Get(), "Zone", FVector(0.0, 2.0, 0.0), EBodyMotion::Static);
		Test.BeginPlay();
		const FCalls Began = Test.StepWith({MakeCollision(1, 2), MakeTriggerContact(1, 3)});
		FTestPhysicsRecord::Get().Calls.clear();

		Test.Scene->EndPlay();

		CHECK(Began.size() == 4);
		// The rigid bodies end play in the reverse of the scene's order, each taking its body out, and the physics
		// scene goes: no collision ends and no trigger is left.
		CHECK(
			FTestPhysicsRecord::Get().Calls == FCalls{"RemoveBody 3", "RemoveBody 2", "RemoveBody 1", "DestroyScene"});
		for (const WEntity* const Entity : Test.Scene->GetAllEntities())
		{
			const WTestTouchComponent* const Touch = Entity->FindComponent<WTestTouchComponent>();
			REQUIRE(Touch != nullptr);
			CHECK_FALSE(Touch->HasBegunPlay());
		}
	}

	TEST_CASE("A component that destroys its own entity when it is told ends the telling of that entity")
	{
		const FTouchTest Test;
		WEntity* const Crate = CreateBody(*Test.Scene.Get(), "Crate", FVector(0.0), EBodyMotion::Dynamic);
		AddTouch(*Crate, "Crate 2");
		CreateBody(*Test.Scene.Get(), "Floor", FVector(0.0, -1.0, 0.0), EBodyMotion::Static);
		Test.BeginPlay();
		FTestPhysicsRecord::Get().OnTouch = [](WTestTouchComponent& Component, std::string_view Change, WEntity*)
		{
			if (Component.Label == "Crate" && Change == "CollisionBegin")
			{
				Component.GetOwner()->Destroy();
			}
		};

		const std::vector<FPhysicsContact> Contacts = {MakeCollision(1, 2)};
		const FCalls Began = Test.StepWith(Contacts);
		const FCalls Ended = Test.StepWith(Contacts);
		const FCalls AfterEnd = Test.StepWith(Contacts);

		// The crate's second component is not told, and the floor, told after the crate, finds it gone.
		CHECK(Began ==
			FCalls{"Crate CollisionBegin Floor (0, 0, 0) (0.48, 0.6, 0.64)",
				"RemoveBody 1",
				"Floor CollisionBegin null (0, 0, 0) (-0.48, -0.6, -0.64)"});
		CHECK(Ended == FCalls{"Floor CollisionEnd null"});
		CHECK(AfterEnd.empty());
		CHECK(Test.Scene->FindEntityByName("Crate") == nullptr);
	}

	TEST_CASE("A component that one before it destroys when their entity is told is not told")
	{
		const FTouchTest Test;
		WEntity* const Crate = CreateBody(*Test.Scene.Get(), "Crate", FVector(0.0), EBodyMotion::Dynamic);
		WTestTouchComponent* const CrateTwo = AddTouch(*Crate, "Crate 2");
		CreateBody(*Test.Scene.Get(), "Floor", FVector(0.0, -1.0, 0.0), EBodyMotion::Static);
		Test.BeginPlay();
		// Only when the crate is told of the beginning, after which the second component is gone.
		FTestPhysicsRecord::Get().OnTouch = [CrateTwo](
												WTestTouchComponent& Component, std::string_view Change, WEntity*)
		{
			if (Component.Label == "Crate" && Change == "CollisionBegin")
			{
				CrateTwo->Destroy();
			}
		};

		const FCalls Began = Test.StepWith({MakeCollision(1, 2)});
		const FCalls Ended = Test.StepWith({});

		CHECK(Began ==
			FCalls{"Crate CollisionBegin Floor (0, 0, 0) (0.48, 0.6, 0.64)",
				"Floor CollisionBegin Crate (0, 0, 0) (-0.48, -0.6, -0.64)"});
		CHECK(Ended == FCalls{"Crate CollisionEnd Floor", "Floor CollisionEnd Crate"});
		CHECK(Crate->GetComponents().size() == 2);
	}

	TEST_CASE("A new body given the number of a body made before is a fatal error, also once that body is gone")
	{
		for (const bool bIsFirstBodyGone : {false, true})
		{
			CAPTURE(bIsFirstBodyGone);
			const FTouchTest Test;
			WEntity* const Crate = CreateBody(*Test.Scene.Get(), "Crate", FVector(0.0), EBodyMotion::Dynamic);
			Test.BeginPlay();
			Test.StepWith({});
			if (bIsFirstBodyGone)
			{
				WRigidBodyComponent* const CrateBody = Crate->FindComponent<WRigidBodyComponent>();
				REQUIRE(CrateBody != nullptr);
				CrateBody->Destroy();
			}
			// Attached during the game, the floor's rigid body begins in the next frame, whose step makes its body.
			CreateBody(*Test.Scene.Get(), "Floor", FVector(0.0, -1.0, 0.0), EBodyMotion::Static);
			FTestPhysicsRecord::Get().NextBodyNumber = 1;

			CHECK_THROWS_AS(Test.StepWith({}), FFatalErrorException);

			CHECK(LastMessageMentions(
				Test.Capture, "gave a new body the number 1, which it gave a body of the game before"));
			CHECK_NOTHROW(Test.Scene->EndPlay());
		}
	}

	TEST_CASE("A contact of a body that the game does not have or of one body with itself is a fatal error")
	{
		for (const int64 OtherBody : {int64{7}, int64{1}})
		{
			CAPTURE(OtherBody);
			const FTouchTest Test;
			CreateBody(*Test.Scene.Get(), "Crate", FVector(0.0), EBodyMotion::Dynamic);
			CreateBody(*Test.Scene.Get(), "Floor", FVector(0.0, -1.0, 0.0), EBodyMotion::Static);
			Test.BeginPlay();

			CHECK_THROWS_AS(Test.StepWith({MakeCollision(1, OtherBody)}), FFatalErrorException);

			CHECK(LastMessageMentions(Test.Capture,
				OtherBody == 1 ? "reported a contact of body 1 with itself"
							   : "named body 7, which the game does not have"));
			CHECK_NOTHROW(Test.Scene->EndPlay());
		}
	}

	TEST_CASE("A component cannot begin, step or end its game, or destroy its scene, when it is told of a touch")
	{
		/** One of the functions of a scene that a component must not call in a game, as it might call it. */
		struct FForbiddenCall
		{
			const char* Name;
			void (*Call)(WScene& Played);
		};
		constexpr FForbiddenCall ForbiddenCalls[] = {
			{"BeginPlay",
				[](WScene& Played)
				{
					Played.BeginPlay(QuarterSecond, MakeTestPhysics());
				}},
			{"StepFrame",
				[](WScene& Played)
				{
					Played.StepFrame();
				}},
			{"EndPlay",
				[](WScene& Played)
				{
					Played.EndPlay();
				}},
			{"Destroy",
				[](WScene& Played)
				{
					Played.Destroy();
				}},
		};

		for (const FForbiddenCall& Forbidden : ForbiddenCalls)
		{
			CAPTURE(Forbidden.Name);
			const FTouchTest Test;
			CreateBody(*Test.Scene.Get(), "Crate", FVector(0.0), EBodyMotion::Dynamic);
			CreateBody(*Test.Scene.Get(), "Zone", FVector(0.0, 1.0, 0.0), EBodyMotion::Static);
			Test.BeginPlay();
			FTestPhysicsRecord::Get().OnTouch = [&Forbidden](WTestTouchComponent& Component, std::string_view, WEntity*)
			{
				Forbidden.Call(*Component.GetScene());
			};

			CHECK_THROWS_AS(Test.StepWith({MakeTriggerContact(1, 2)}), FFatalErrorException);

			CHECK(LastMessageMentions(Test.Capture,
				"from inside a component's BeginPlay, Tick or EndPlay, or a collision or trigger callback"));
			FTestPhysicsRecord::Get().OnTouch = nullptr;
			if (std::string_view(Forbidden.Name) != "Destroy")
			{
				// The call was counted until it ended in the fatal error, and the game can still end.
				CHECK(Test.Scene->IsPlaying());
				CHECK_NOTHROW(Test.Scene->EndPlay());
			}
		}
	}

	TEST_CASE("Every collision and trigger callback is a play call, from inside which a game cannot be stepped")
	{
		for (const std::string_view Callback : {"CollisionBegin", "CollisionEnd", "TriggerEnter", "TriggerLeave"})
		{
			CAPTURE(Callback);
			const FTouchTest Test;
			CreateBody(*Test.Scene.Get(), "Crate", FVector(0.0), EBodyMotion::Dynamic);
			CreateBody(*Test.Scene.Get(), "Zone", FVector(0.0, 1.0, 0.0), EBodyMotion::Static);
			Test.BeginPlay();
			FTestPhysicsRecord::Get().OnTouch = [Callback](
													WTestTouchComponent& Component, std::string_view Change, WEntity*)
			{
				if (Change == Callback)
				{
					Component.GetScene()->StepFrame();
				}
			};
			const bool bIsTrigger = Callback.starts_with("Trigger");
			const FPhysicsContact Contact = bIsTrigger ? MakeTriggerContact(1, 2) : MakeCollision(1, 2);
			const bool bIsEnd = Callback.ends_with("End") || Callback.ends_with("Leave");

			if (bIsEnd)
			{
				Test.StepWith({Contact});
				CHECK_THROWS_AS(Test.StepWith({}), FFatalErrorException);
			}
			else
			{
				CHECK_THROWS_AS(Test.StepWith({Contact}), FFatalErrorException);
			}

			CHECK(LastMessageMentions(Test.Capture,
				"cannot play a frame from inside a component's BeginPlay, Tick or EndPlay, or a collision or trigger "
				"callback"));
			FTestPhysicsRecord::Get().OnTouch = nullptr;
			CHECK_NOTHROW(Test.Scene->EndPlay());
		}
	}
}
