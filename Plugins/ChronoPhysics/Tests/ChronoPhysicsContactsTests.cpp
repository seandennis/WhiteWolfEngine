#include "Math/Quat.h"
#include "Math/Vector.h"
#include "Physics/BodyMotion.h"
#include "Physics/BoxColliderComponent.h"
#include "Physics/MeshColliderComponent.h"
#include "Physics/PhysicsContact.h"
#include "Physics/PhysicsScene.h"
#include "Physics/PhysicsShape.h"
#include "Physics/RigidBodyComponent.h"
#include "Physics/SphereColliderComponent.h"
#include "Rendering/MeshShapes.h"
#include "Scene/Entity.h"
#include "TestChronoPhysics.h"

#include <doctest/doctest.h>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

TEST_SUITE("FChronoPhysicsScene")
{
	TEST_CASE("A step reports a pair of bodies that touch once, between them, with how the second pushes the first")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		const FActiveChronoPhysics Physics;
		const std::unique_ptr<IPhysicsScene> Scene = Physics.CreateScene();
		const int64 Ball =
			Scene->AddBody(MakeBody(EBodyMotion::Dynamic, FVector(0.3, 1.0, -0.2), {MakeBallShape(BallRadius)}));
		const int64 Floor = AddFloor(*Scene);
		StepFrames(*Scene, 60);

		std::vector<FPhysicsContact> Contacts;
		Scene->Step(FrameSeconds, Contacts);

		// The lower number first: the floor, the second, pushes the ball, the first, up.
		REQUIRE(Contacts.size() == 1);
		const FPhysicsContact& Contact = Contacts[0];
		CHECK(Contact.FirstBody == Ball);
		CHECK(Contact.SecondBody == Floor);
		CHECK_FALSE(Contact.bInvolvesTrigger);
		CheckNear(Contact.Point, FVector(0.3, FloorTop, -0.2), 1.0e-3);
		CheckNear(glm::dot(Contact.Normal, FVector3f(0.0f, 1.0f, 0.0f)), 1.0, 1.0e-6);
		CHECK(CountProblems(LogCapture.GetMessages()) == 0);
	}

	TEST_CASE("A step reports of a pair the contact that it found first, where the bodies were as the step began")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		const FActiveChronoPhysics Physics;
		const std::unique_ptr<IPhysicsScene> Scene = Physics.CreateScene();
		AddFloor(*Scene);
		FPhysicsShape Slider = MakeBallShape(BallRadius);
		Slider.Friction = 0.0f;
		const int64 Ball = Scene->AddBody(MakeBody(EBodyMotion::Dynamic, FVector(0.0, BallRadius, 0.0), {Slider}));
		StepFrames(*Scene, 10);

		// Ten centimetres in each sub-step, sliding without friction.
		Scene->SetLinearVelocity(Ball, FVector3f(24.0f, 0.0f, 0.0f));
		const double Start = Scene->GetBodyState(Ball).Location.x;
		std::vector<FPhysicsContact> Contacts;
		Scene->Step(FrameSeconds, Contacts);

		REQUIRE(Contacts.size() == 1);
		CheckNear(Contacts[0].Point.x, Start, 1.0e-3);
		CheckNear(Scene->GetBodyState(Ball).Location.x, Start + 0.4, 1.0e-3);
		CHECK(CountProblems(LogCapture.GetMessages()) == 0);
	}

	TEST_CASE("A step reports two boxes that rest half a millimetre apart as touching, though neither pushes the other")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		const FActiveChronoPhysics Physics;
		const std::unique_ptr<IPhysicsScene> Scene = Physics.CreateScene();
		AddFloor(*Scene);
		const std::vector<FPhysicsShape> Shapes = {MakeBoxShape(FVector3f(0.5f))};
		const int64 Left = Scene->AddBody(MakeBody(EBodyMotion::Dynamic, FVector(0.0, 0.5, 0.0), Shapes));
		const int64 Right = Scene->AddBody(MakeBody(EBodyMotion::Dynamic, FVector(1.0005, 0.5, 0.0), Shapes));
		StepFrames(*Scene, 30);

		// Within the millimetre that a touch may be apart, where the solver gives no force.
		std::vector<FPhysicsContact> Contacts;
		Scene->Step(FrameSeconds, Contacts);

		const auto Found = std::ranges::find_if(Contacts,
			[Left, Right](const FPhysicsContact& Contact)
			{ return Contact.FirstBody == Left && Contact.SecondBody == Right; });
		REQUIRE(Found != Contacts.end());
		CHECK_FALSE(Found->bInvolvesTrigger);
		CheckNear(Found->Point.x, 0.50025, 1.0e-4);
		CheckNear(glm::dot(Found->Normal, FVector3f(-1.0f, 0.0f, 0.0f)), 1.0, 1.0e-6);
		CHECK(CountProblems(LogCapture.GetMessages()) == 0);
	}

	TEST_CASE("A step reports no touch of shapes 2 centimetres apart, solid or of a trigger, though Chrono finds them")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		const FActiveChronoPhysics Physics;
		const std::unique_ptr<IPhysicsScene> Scene = Physics.CreateScene();
		const int64 Floor = AddFloor(*Scene);
		const std::vector<FPhysicsShape> Shapes = {MakeBoxShape(FVector3f(0.5f))};
		const int64 Left = Scene->AddBody(MakeBody(EBodyMotion::Dynamic, FVector(0.0, 0.5, 0.0), Shapes));
		const int64 Right = Scene->AddBody(MakeBody(EBodyMotion::Dynamic, FVector(1.02, 0.5, 0.0), Shapes));
		FPhysicsShape Trigger = MakeBoxShape(FVector3f(0.5f));
		Trigger.bIsTrigger = true;
		Scene->AddBody(MakeBody(EBodyMotion::Static, FVector(-1.02, 0.5, 0.0), {Trigger}));
		StepFrames(*Scene, 30);

		// The boxes, and the left box and the trigger, are within the envelope of 3 centimetres of each.
		std::vector<FPhysicsContact> Contacts;
		Scene->Step(FrameSeconds, Contacts);

		REQUIRE(Contacts.size() == 2);
		CHECK(Contacts[0].FirstBody == Floor);
		CHECK(Contacts[0].SecondBody == Left);
		CHECK(Contacts[1].FirstBody == Floor);
		CHECK(Contacts[1].SecondBody == Right);
		CHECK(CountProblems(LogCapture.GetMessages()) == 0);
	}

	TEST_CASE("A step reports no contact of a body that was taken out before it, and the other falls")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		const FActiveChronoPhysics Physics;
		const std::unique_ptr<IPhysicsScene> Scene = Physics.CreateScene();
		const int64 Floor = AddFloor(*Scene);
		const int64 Ball =
			Scene->AddBody(MakeBody(EBodyMotion::Dynamic, FVector(0.0, 1.0, 0.0), {MakeBallShape(BallRadius)}));
		std::vector<FPhysicsContact> Contacts;
		StepFrames(*Scene, 60);
		Scene->Step(FrameSeconds, Contacts);
		REQUIRE(Contacts.size() == 1);
		const double Resting = Scene->GetBodyState(Ball).Location.y;

		// Chrono's contact container still holds the contact with the floor that is taken out here.
		Scene->RemoveBody(Floor);
		Scene->Step(FrameSeconds, Contacts);

		CHECK(Contacts.empty());
		CHECK(Scene->GetBodyState(Ball).Location.y < Resting - 1.0e-3);
		CHECK(CountProblems(LogCapture.GetMessages()) == 0);
	}

	TEST_CASE("A sphere landing on a box begins one collision of both, and the box dropping away ends it once")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		const WRigidBodyComponent* const Platform =
			Game.AddBody(FVector(0.0, FloorTop - 0.5, 0.0), EBodyMotion::Kinematic);
		FChronoGame::AddBox(*Platform, FVector3f(5.0f, 0.5f, 5.0f));
		const WChronoTestTouchComponent* const PlatformTouch = AddTouch(*Platform, "Platform");
		const WRigidBodyComponent* const Ball = Game.AddBody(FVector(0.0, 1.5, 0.0), EBodyMotion::Dynamic);
		FChronoGame::AddBall(*Ball, BallRadius);
		const WChronoTestTouchComponent* const BallTouch = AddTouch(*Ball, "Ball");

		Game.BeginPlay();
		Game.StepFrames(90);

		CHECK(BallTouch->Calls == std::vector<std::string>{"CollisionBegin Platform"});
		CHECK(PlatformTouch->Calls == std::vector<std::string>{"CollisionBegin Ball"});
		// Where the ball first touched the platform's top, the platform pushing it up and it pushing the platform down.
		CheckNear(BallTouch->LastPoint, FVector(0.0, FloorTop, 0.0), 1.0e-2);
		CheckNear(glm::dot(BallTouch->LastNormal, FVector3f(0.0f, 1.0f, 0.0f)), 1.0, 1.0e-6);
		CheckNear(glm::dot(PlatformTouch->LastNormal, FVector3f(0.0f, -1.0f, 0.0f)), 1.0, 1.0e-6);

		// A metre down in a frame, faster than the ball can fall after it.
		PlaceEntity(*Platform, FVector(0.0, FloorTop - 1.5, 0.0));
		Game.StepFrames(10);

		CHECK(BallTouch->Calls == std::vector<std::string>{"CollisionBegin Platform", "CollisionEnd Platform"});
		CHECK(PlatformTouch->Calls == std::vector<std::string>{"CollisionBegin Ball", "CollisionEnd Ball"});
		CHECK(CountProblems(Game.GetMessages()) == 0);
	}

	TEST_CASE("A collision with a body whose entity is destroyed ends in the next frame, with the other told of null")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		WEntity* const Floor = Game.AddFloor()->GetOwner();
		Floor->SetName("Floor");
		const WRigidBodyComponent* const Ball = Game.AddBody(FVector(0.0, 1.0, 0.0), EBodyMotion::Dynamic);
		FChronoGame::AddBall(*Ball, BallRadius);
		const WChronoTestTouchComponent* const BallTouch = AddTouch(*Ball, "Ball");

		Game.BeginPlay();
		Game.StepFrames(60);
		REQUIRE(BallTouch->Calls == std::vector<std::string>{"CollisionBegin Floor"});

		// Its body is taken out while Chrono still holds its contact with the ball.
		Floor->Destroy();
		Game.StepFrames(1);

		CHECK(BallTouch->Calls == std::vector<std::string>{"CollisionBegin Floor", "CollisionEnd null"});
		CHECK(CountProblems(Game.GetMessages()) == 0);
	}

	TEST_CASE(
		"A sphere falling through a trigger box larger than itself enters and leaves once, as fast as through air")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		const WRigidBodyComponent* const Zone = Game.AddBody(FVector(0.0), EBodyMotion::Static);
		FChronoGame::AddBox(*Zone, FVector3f(2.0f, 1.0f, 2.0f))->bIsTrigger = true;
		const WChronoTestTouchComponent* const ZoneTouch = AddTouch(*Zone, "Zone");
		const WRigidBodyComponent* const Ball = Game.AddBody(FVector(0.0, 3.0, 0.0), EBodyMotion::Dynamic);
		FChronoGame::AddBall(*Ball, BallRadius);
		const WChronoTestTouchComponent* const BallTouch = AddTouch(*Ball, "Ball");

		// The ball goes into the zone after about half a second and is through it after about a second.
		Game.BeginPlay();
		Game.StepFrames(70);

		CHECK(BallTouch->Calls == std::vector<std::string>{"TriggerEnter Zone", "TriggerLeave Zone"});
		CHECK(ZoneTouch->Calls == std::vector<std::string>{"TriggerEnter Ball", "TriggerLeave Ball"});
		CheckNear(GetLocation(*Ball).y, 3.0 + FallDistance(0.0, 70 * SubStepsPerFrame), 1.0e-9);
		CHECK(CountProblems(Game.GetMessages()) == 0);
	}

	TEST_CASE("A sphere falling through a trigger mesh enters and leaves it once, as fast as through air")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		const WRigidBodyComponent* const Zone = Game.AddBody(FVector(0.0), EBodyMotion::Static);
		FChronoGame::AddMesh(*Zone, FMeshShapes::CreatePlane(4.0f, 4.0f))->bIsTrigger = true;
		const WChronoTestTouchComponent* const ZoneTouch = AddTouch(*Zone, "Zone");
		const WRigidBodyComponent* const Ball = Game.AddBody(FVector(0.0, 2.0, 0.0), EBodyMotion::Dynamic);
		FChronoGame::AddBall(*Ball, BallRadius);
		const WChronoTestTouchComponent* const BallTouch = AddTouch(*Ball, "Ball");

		// The ball reaches the plane after about half a second and is through it after about 0.7 seconds.
		Game.BeginPlay();
		Game.StepFrames(50);

		CHECK(BallTouch->Calls == std::vector<std::string>{"TriggerEnter Zone", "TriggerLeave Zone"});
		CHECK(ZoneTouch->Calls == std::vector<std::string>{"TriggerEnter Ball", "TriggerLeave Ball"});
		CheckNear(GetLocation(*Ball).y, 2.0 + FallDistance(0.0, 50 * SubStepsPerFrame), 1.0e-9);
		CHECK(CountProblems(Game.GetMessages()) == 0);
	}

	TEST_CASE("Two static bodies of which one has a trigger collider call nothing")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		const WRigidBodyComponent* const Zone = Game.AddBody(FVector(0.0), EBodyMotion::Static);
		FChronoGame::AddBox(*Zone, FVector3f(2.0f, 1.0f, 2.0f))->bIsTrigger = true;
		const WChronoTestTouchComponent* const ZoneTouch = AddTouch(*Zone, "Zone");
		const WRigidBodyComponent* const Rock = Game.AddBody(FVector(0.5, 0.0, 0.0), EBodyMotion::Static);
		FChronoGame::AddBall(*Rock, BallRadius);
		const WChronoTestTouchComponent* const RockTouch = AddTouch(*Rock, "Rock");

		Game.BeginPlay();
		Game.StepFrames(30);

		CHECK(ZoneTouch->Calls.empty());
		CHECK(RockTouch->Calls.empty());
		CHECK(CountProblems(Game.GetMessages()) == 0);
	}

	TEST_CASE("A trigger moved by a kinematic body enters a static body that it reaches")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		const WRigidBodyComponent* const Zone = Game.AddBody(FVector(-3.0, 0.0, 0.0), EBodyMotion::Kinematic);
		FChronoGame::AddBox(*Zone, FVector3f(0.5f))->bIsTrigger = true;
		const WChronoTestTouchComponent* const ZoneTouch = AddTouch(*Zone, "Zone");
		const WRigidBodyComponent* const Rock = Game.AddBody(FVector(0.0), EBodyMotion::Static);
		FChronoGame::AddBall(*Rock, BallRadius);
		AddTouch(*Rock, "Rock");

		Game.BeginPlay();
		for (int32 Frame = 1; Frame <= 60; ++Frame)
		{
			PlaceEntity(*Zone, FVector(-3.0 + 3.0 * Frame * FrameSeconds, 0.0, 0.0));
			Game.StepFrames(1);
		}

		CHECK(ZoneTouch->Calls == std::vector<std::string>{"TriggerEnter Rock"});
		CHECK(CountProblems(Game.GetMessages()) == 0);
	}

	TEST_CASE("A sphere and a floor that both keep all their speed bounce it above half its fall, and with none not")
	{
		for (const float Restitution : {1.0f, 0.0f})
		{
			CAPTURE(Restitution);
			const FScopedChronoPhysicsTest PhysicsTest;
			const FChronoGame Game;
			Game.AddFloor()->Restitution = Restitution;
			const WRigidBodyComponent* const Ball = Game.AddBody(FVector(0.0, 2.5, 0.0), EBodyMotion::Dynamic);
			FChronoGame::AddBall(*Ball, BallRadius)->Restitution = Restitution;

			// Two metres down, which takes 0.64 seconds, and the highest that it rises after.
			Game.BeginPlay();
			Game.StepFrames(42);
			double Highest = GetLocation(*Ball).y;
			for (int32 Frame = 0; Frame < 60; ++Frame)
			{
				Game.StepFrames(1);
				Highest = std::max(Highest, GetLocation(*Ball).y);
			}

			if (Restitution > 0.0f)
			{
				CHECK(Highest > FloorTop + BallRadius + 1.0);
			}
			else
			{
				CHECK(Highest < FloorTop + BallRadius + 1.0e-2);
			}
			CHECK(CountProblems(Game.GetMessages()) == 0);
		}
	}

	TEST_CASE("A box on a slope where both have much friction stays, and one where the box has none slides")
	{
		for (const float Friction : {1.0f, 0.0f})
		{
			CAPTURE(Friction);
			const FScopedChronoPhysicsTest PhysicsTest;
			const FChronoGame Game;
			// A slope of 20 degrees, whose friction of 1 holds what lies on it up to 45.
			const FQuat Tilt = Turn(20.0f, FVector3f(0.0f, 0.0f, 1.0f));
			const WRigidBodyComponent* const Slope = Game.AddBody(FVector(0.0), EBodyMotion::Static, 1.0f, Tilt);
			FChronoGame::AddBox(*Slope, FVector3f(5.0f, 0.5f, 5.0f))->Friction = 1.0f;
			const FVector Up(Tilt * FVector3f(0.0f, 1.0f, 0.0f));
			const FVector Start = Up * 0.755;
			const WRigidBodyComponent* const Crate = Game.AddBody(Start, EBodyMotion::Dynamic, 1.0f, Tilt);
			FChronoGame::AddBox(*Crate, FVector3f(0.25f))->Friction = Friction;

			Game.BeginPlay();
			Game.StepFrames(60);

			const double Moved = glm::length(GetLocation(*Crate) - Start);
			if (Friction > 0.0f)
			{
				CHECK(Moved < 1.0e-2);
			}
			else
			{
				// Half of 3.36 m/s^2 for a second is 1.68 metres.
				CHECK(Moved > 1.0);
			}
			CHECK(CountProblems(Game.GetMessages()) == 0);
		}
	}
}
