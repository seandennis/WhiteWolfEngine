#include "ChronoSystem.h"

#include "Logging/LogMessage.h"
#include "Logging/LogVerbosity.h"
#include "Math/Quat.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Object/Class.h"
#include "Object/ObjectGlobals.h"
#include "Physics/BodyMotion.h"
#include "Physics/BoxColliderComponent.h"
#include "Physics/PhysicsBackend.h"
#include "Physics/PhysicsBackends.h"
#include "Physics/PhysicsBodyDescription.h"
#include "Physics/PhysicsBodyState.h"
#include "Physics/PhysicsContact.h"
#include "Physics/PhysicsMassProperties.h"
#include "Physics/PhysicsScene.h"
#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsShapeKind.h"
#include "Physics/RigidBodyComponent.h"
#include "Physics/SphereColliderComponent.h"
#include "Plugins/PluginManager.h"
#include "Scene/Entity.h"
#include "Scene/PlayServices.h"
#include "Scene/Scene.h"
#include "TestChronoPhysics.h"
#include "TestSupport/FatalErrorException.h"
#include "TestSupport/ScopedLogCapture.h"
#include "TestSupport/ScopedTestPlugins.h"

#include <doctest/doctest.h>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/mat3x3.hpp>
#include <glm/trigonometric.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <iostream>
#include <limits>
#include <memory>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace
{
	/** The length of a frame of the games of the tests. */
	constexpr double FrameSeconds = 1.0 / 60.0;

	/** The length of a sub-step of Chrono's system. */
	constexpr double SubStepSeconds = 1.0 / FChronoSystem::SubStepsPerSecond;

	/** How many sub-steps a frame takes. */
	constexpr int32 SubStepsPerFrame = 4;

	/** Gravity, in m/s^2, down the world's Y axis. */
	constexpr double Gravity = 9.81;

	/** The height of the top of the floors of the tests. */
	constexpr double FloorTop = 0.0;

	/** The radius of the balls of the tests, in metres. */
	constexpr float BallRadius = 0.5f;

	/**
	 * Returns how fast a body moves up after sub-steps in which nothing but gravity pushes it: Chrono's linearized
	 * implicit Euler adds a sub-step of gravity to the velocity in each.
	 */
	double FallVelocity(double StartVelocity, int32 SubStepCount)
	{
		return StartVelocity - Gravity * SubStepSeconds * SubStepCount;
	}

	/**
	 * Returns how far a body moves up in sub-steps in which nothing but gravity pushes it: each sub-step moves it by
	 * the velocity at its end, so by the sum of the velocities after the first, the second and so on.
	 */
	double FallDistance(double StartVelocity, int32 SubStepCount)
	{
		const double Count = static_cast<double>(SubStepCount);
		return SubStepSeconds * (Count * StartVelocity - Gravity * SubStepSeconds * Count * (Count + 1.0) / 2.0);
	}

	/** Returns a rotation by an angle in degrees about an axis, which need not be of unit length. */
	FQuat Turn(float Degrees, const FVector3f& Axis)
	{
		return glm::angleAxis(glm::radians(Degrees), glm::normalize(Axis));
	}

	/** Checks that a number is within a tolerance of what was expected, and says both where it is not. */
	void CheckNear(double Actual, double Expected, double Tolerance)
	{
		INFO("Actual ", Actual, ", expected ", Expected, ", tolerance ", Tolerance);
		CHECK(std::abs(Actual - Expected) <= Tolerance);
	}

	/** Checks that a vector is within a tolerance of what was expected along each axis. */
	void CheckNear(const FVector& Actual, const FVector& Expected, double Tolerance)
	{
		CheckNear(Actual.x, Expected.x, Tolerance);
		CheckNear(Actual.y, Expected.y, Tolerance);
		CheckNear(Actual.z, Expected.z, Tolerance);
	}

	/** Returns how many of the messages are warnings or errors. */
	int32 CountProblems(const std::vector<FLogMessage>& Messages)
	{
		return static_cast<int32>(std::ranges::count_if(Messages,
			[](const FLogMessage& Message)
			{ return Message.Verbosity == ELogVerbosity::Warning || Message.Verbosity == ELogVerbosity::Error; }));
	}

	/** Returns how many of the messages are warnings with a text in them. */
	int32 CountWarnings(const std::vector<FLogMessage>& Messages, std::string_view Part)
	{
		return static_cast<int32>(std::ranges::count_if(Messages,
			[Part](const FLogMessage& Message)
			{ return Message.Verbosity == ELogVerbosity::Warning && Message.Text.find(Part) != std::string::npos; }));
	}

	/** Returns whether the last message that a capture recorded is a fatal error with a text in it. */
	bool IsLastFatalError(const FScopedLogCapture& LogCapture, std::string_view Part)
	{
		const std::vector<FLogMessage> Messages = LogCapture.GetMessages();
		return !Messages.empty() && Messages.back().Verbosity == ELogVerbosity::Fatal &&
			Messages.back().Text.find(Part) != std::string::npos;
	}

	/**
	 * The ChronoPhysics plugin as the only active plugin, for as long as it lives, with the plugin manager pointed at
	 * the plugins beside the engine's library; the plugins and the directory of before are put back when it goes.
	 */
	class FActiveChronoPhysics
	{
	public:
		FActiveChronoPhysics()
			: Plugins(FPluginManager::GetDefaultDirectory())
		{
			std::string Error;
			REQUIRE(FPluginManager::Activate({"ChronoPhysics"}, Error));
		}

		/** Returns a new physics scene of the plugin's backend, as a game makes it. */
		std::unique_ptr<IPhysicsScene> CreateScene() const
		{
			WClass* const Class = FPhysicsBackends::FindActive();
			REQUIRE(Class != nullptr);
			const WPhysicsBackend* const Backend = Cast<WPhysicsBackend>(NewObject(Class));
			REQUIRE(Backend != nullptr);
			std::unique_ptr<IPhysicsScene> Scene = Backend->CreateScene();
			REQUIRE(Scene != nullptr);
			return Scene;
		}

	private:
		const FScopedTestPlugins Plugins;
	};

	/**
	 * A game of a scene with the physics of the ChronoPhysics plugin: the plugin made active, the log captured and a
	 * scene kept in the root set, whose game ends and which is destroyed when it goes.
	 */
	class FChronoGame
	{
	public:
		FChronoGame()
			: Scene(NewObject<WScene>())
		{
			Scene->AddToRoot();
		}

		~FChronoGame()
		{
			if (Scene->IsPlaying())
			{
				Scene->EndPlay();
			}
			// Destroying the scene takes it out of the root set.
			Scene->Destroy();
		}

		FChronoGame(const FChronoGame&) = delete;
		FChronoGame& operator=(const FChronoGame&) = delete;

		/** Returns the scene of the game. */
		WScene& GetScene() const
		{
			return *Scene;
		}

		/** Returns the messages that were logged since the game was made. */
		std::vector<FLogMessage> GetMessages() const
		{
			return LogCapture.GetMessages();
		}

		/** Creates an entity at a place, turned by a rotation, with a rigid body of a motion and a mass. */
		WRigidBodyComponent* AddBody(const FVector& Location,
			EBodyMotion Motion,
			float Mass = 1.0f,
			const FQuat& Rotation = FQuat(1.0f, 0.0f, 0.0f, 0.0f)) const
		{
			WEntity* const Entity = Scene->CreateEntity("Body", nullptr);
			REQUIRE(Entity != nullptr);
			FTransform Transform = Entity->GetRelativeTransform();
			Transform.Location = Location;
			Transform.Rotation = Rotation;
			Entity->SetRelativeTransform(Transform);
			WRigidBodyComponent* const RigidBody = Entity->AddComponent<WRigidBodyComponent>();
			REQUIRE(RigidBody != nullptr);
			RigidBody->Motion = Motion;
			RigidBody->Mass = Mass;
			return RigidBody;
		}

		/** Adds a ball collider of a radius to the entity of a rigid body. */
		static WSphereColliderComponent* AddBall(const WRigidBodyComponent& RigidBody, float Radius)
		{
			WSphereColliderComponent* const Collider = RigidBody.GetOwner()->AddComponent<WSphereColliderComponent>();
			REQUIRE(Collider != nullptr);
			Collider->Radius = Radius;
			return Collider;
		}

		/** Adds a box collider of half extents to the entity of a rigid body. */
		static WBoxColliderComponent* AddBox(const WRigidBodyComponent& RigidBody, const FVector3f& HalfExtents)
		{
			WBoxColliderComponent* const Collider = RigidBody.GetOwner()->AddComponent<WBoxColliderComponent>();
			REQUIRE(Collider != nullptr);
			Collider->HalfExtents = HalfExtents;
			return Collider;
		}

		/** Adds a static box of 10 by 1 by 10 metres whose top is at FloorTop, and returns its collider. */
		WBoxColliderComponent* AddFloor() const
		{
			const WRigidBodyComponent* const Floor = AddBody(FVector(0.0, FloorTop - 0.5, 0.0), EBodyMotion::Static);
			return AddBox(*Floor, FVector3f(5.0f, 0.5f, 5.0f));
		}

		/** Begins the game, in frames of FrameSeconds, with the backend of the active plugin. */
		void BeginPlay() const
		{
			FPlayServices Services;
			Services.PhysicsBackend = FPhysicsBackends::FindActive();
			REQUIRE(Services.PhysicsBackend != nullptr);
			Scene->BeginPlay(FrameSeconds, Services);
		}

		/** Plays frames of the game. */
		void StepFrames(int32 FrameCount) const
		{
			for (int32 Frame = 0; Frame < FrameCount; ++Frame)
			{
				Scene->StepFrame();
			}
		}

	private:
		const FScopedLogCapture LogCapture;
		const FActiveChronoPhysics Physics;
		WScene* Scene;
	};

	/** Returns where an entity is in the world. */
	FVector GetLocation(const WRigidBodyComponent& RigidBody)
	{
		return RigidBody.GetOwner()->GetWorldTransform().Location;
	}

	/** Returns how an entity is turned in the world. */
	FQuat GetRotation(const WRigidBodyComponent& RigidBody)
	{
		return RigidBody.GetOwner()->GetWorldTransform().Rotation;
	}

	/** Returns the shape that a collider gives its body at the scale of 1. */
	FPhysicsShape MakeShape(const WColliderComponent& Collider)
	{
		std::string Problem;
		const std::optional<FPhysicsShape> Shape = Collider.MakeShape(FVector3f(1.0f), Problem);
		REQUIRE(Shape.has_value());
		return *Shape;
	}

	/** Returns a box of half extents for a physics scene, with a friction of 0.5 and no restitution. */
	FPhysicsShape MakeBoxShape(const FVector3f& HalfExtents)
	{
		FPhysicsShape Shape;
		Shape.Kind = EPhysicsShapeKind::Box;
		Shape.HalfExtents = HalfExtents;
		Shape.Friction = 0.5f;
		return Shape;
	}

	/** Returns a ball of a radius for a physics scene, with a friction of 0.5 and no restitution. */
	FPhysicsShape MakeBallShape(float Radius)
	{
		FPhysicsShape Shape;
		Shape.Kind = EPhysicsShapeKind::Sphere;
		Shape.Radius = Radius;
		Shape.Friction = 0.5f;
		return Shape;
	}

	/** Returns the description of a body of a motion at a place, of a kilogram spread over its shapes. */
	FPhysicsBodyDescription MakeBody(
		EBodyMotion Motion, const FVector& Location, const std::vector<FPhysicsShape>& Shapes)
	{
		FPhysicsBodyDescription Description;
		Description.Motion = Motion;
		Description.Location = Location;
		Description.MassProperties = FPhysicsMassProperties::Compute(1.0f, Shapes);
		Description.Shapes = Shapes;
		return Description;
	}

	/** Adds a static box of 10 by 1 by 10 metres whose top is at FloorTop to a physics scene. */
	int64 AddFloor(IPhysicsScene& Scene)
	{
		return Scene.AddBody(MakeBody(
			EBodyMotion::Static, FVector(0.0, FloorTop - 0.5, 0.0), {MakeBoxShape(FVector3f(5.0f, 0.5f, 5.0f))}));
	}

	/** Steps a physics scene for a number of frames. */
	void StepFrames(IPhysicsScene& Scene, int32 FrameCount)
	{
		std::vector<FPhysicsContact> Contacts;
		for (int32 Frame = 0; Frame < FrameCount; ++Frame)
		{
			Scene.Step(FrameSeconds, Contacts);
		}
	}

	/**
	 * Plays a game in which three balls and two boxes, turned this way and that, fall onto a floor and onto each other,
	 * and returns the places and rotations of the five, frame by frame, as the numbers that they are made of.
	 */
	std::vector<double> PlayPile()
	{
		const FChronoGame Game;
		Game.AddFloor();
		std::vector<const WRigidBodyComponent*> Bodies;
		for (const FVector& Location : {FVector(0.0, 1.0, 0.0), FVector(0.3, 2.2, 0.1), FVector(-0.2, 3.4, -0.3)})
		{
			const WRigidBodyComponent* const Ball = Game.AddBody(Location, EBodyMotion::Dynamic);
			FChronoGame::AddBall(*Ball, BallRadius);
			Bodies.push_back(Ball);
		}
		const WRigidBodyComponent* const LeaningBox =
			Game.AddBody(FVector(0.6, 2.0, 0.4), EBodyMotion::Dynamic, 2.0f, Turn(30.0f, FVector3f(1.0f, 1.0f, 0.0f)));
		FChronoGame::AddBox(*LeaningBox, FVector3f(0.4f, 0.3f, 0.2f));
		Bodies.push_back(LeaningBox);
		const WRigidBodyComponent* const TurnedBox =
			Game.AddBody(FVector(0.4, 4.0, -0.2), EBodyMotion::Dynamic, 0.5f, Turn(45.0f, FVector3f(0.0f, 0.0f, 1.0f)));
		FChronoGame::AddBox(*TurnedBox, FVector3f(0.3f));
		Bodies.push_back(TurnedBox);

		std::vector<double> Numbers;
		Game.BeginPlay();
		for (int32 Frame = 0; Frame < 180; ++Frame)
		{
			Game.StepFrames(1);
			for (const WRigidBodyComponent* const Body : Bodies)
			{
				const FTransform Transform = Body->GetOwner()->GetWorldTransform();
				Numbers.insert(Numbers.end(),
					{Transform.Location.x,
						Transform.Location.y,
						Transform.Location.z,
						Transform.Rotation.w,
						Transform.Rotation.x,
						Transform.Rotation.y,
						Transform.Rotation.z});
			}
		}
		return Numbers;
	}

	/** What the fatal error of a step that lasts no time above zero says. */
	constexpr std::string_view NoTimeError = "has to last a finite time above zero";

	/** What the fatal error of a body that the scene does not have says. */
	constexpr std::string_view NoBodyError = "The physics scene has no body";
}

TEST_SUITE("FChronoPhysicsScene")
{
	TEST_CASE("FindActive finds the Chrono backend once ChronoPhysics is active, and none before")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		const FScopedTestPlugins Plugins(FPluginManager::GetDefaultDirectory());

		CHECK(FPhysicsBackends::FindActive() == nullptr);

		std::string Error;
		REQUIRE(FPluginManager::Activate({"ChronoPhysics"}, Error));
		const WClass* const Backend = FPhysicsBackends::FindActive();
		REQUIRE(Backend != nullptr);
		CHECK(Backend->GetName() == "WChronoPhysicsBackend");
		CHECK(Backend->GetPluginName() == "ChronoPhysics");
		CHECK(CountProblems(LogCapture.GetMessages()) == 0);

		REQUIRE(FPluginManager::Activate({}, Error));
		CHECK(FPhysicsBackends::FindActive() == nullptr);
	}

	TEST_CASE("A sphere comes to rest on a static box with its centre a radius above the box's top")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		const WRigidBodyComponent* const Floor = Game.AddFloor()->GetOwner()->FindComponent<WRigidBodyComponent>();
		const WRigidBodyComponent* const Ball = Game.AddBody(FVector(0.0, 2.0, 0.0), EBodyMotion::Dynamic);
		FChronoGame::AddBall(*Ball, BallRadius);

		Game.BeginPlay();
		// Two seconds: it lands after about 0.55 of one and does not bounce, as its restitution is 0.
		Game.StepFrames(120);

		CheckNear(GetLocation(*Ball), FVector(0.0, FloorTop + BallRadius, 0.0), 1.0e-3);
		CheckNear(glm::length(Ball->GetLinearVelocity()), 0.0, 1.0e-3);
		// A static body's entity is never written, and its velocities are read as none.
		CHECK(GetLocation(*Floor) == FVector(0.0, FloorTop - 0.5, 0.0));
		CHECK(Floor->GetLinearVelocity() == FVector3f(0.0f));
		CHECK(Floor->GetAngularVelocity() == FVector3f(0.0f));
		CHECK(CountProblems(Game.GetMessages()) == 0);
	}

	TEST_CASE("A static box does not move when a sphere lands on it")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		const FActiveChronoPhysics Physics;
		const std::unique_ptr<IPhysicsScene> Scene = Physics.CreateScene();
		const int64 Floor = AddFloor(*Scene);
		const int64 Ball =
			Scene->AddBody(MakeBody(EBodyMotion::Dynamic, FVector(0.0, 2.0, 0.0), {MakeBallShape(BallRadius)}));

		StepFrames(*Scene, 120);

		const FPhysicsBodyState FloorState = Scene->GetBodyState(Floor);
		CHECK(FloorState.Location == FVector(0.0, FloorTop - 0.5, 0.0));
		CHECK(FloorState.Rotation == FQuat(1.0f, 0.0f, 0.0f, 0.0f));
		CHECK(FloorState.LinearVelocity == FVector3f(0.0f));
		CHECK(FloorState.AngularVelocity == FVector3f(0.0f));
		// It has landed on the box.
		CheckNear(Scene->GetBodyState(Ball).Location, FVector(0.0, FloorTop + BallRadius, 0.0), 1.0e-3);
	}

	TEST_CASE("A box of 2 by 1 by 0.5 metres rests on its largest face, at a quarter of a metre")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		Game.AddFloor();
		// Turned about X, its Z axis, along which it is half a metre long, is upright.
		const FQuat Upright = Turn(-90.0f, FVector3f(1.0f, 0.0f, 0.0f));
		const WRigidBodyComponent* const Box =
			Game.AddBody(FVector(0.0, 1.0, 0.0), EBodyMotion::Dynamic, 1.0f, Upright);
		FChronoGame::AddBox(*Box, FVector3f(1.0f, 0.5f, 0.25f));

		Game.BeginPlay();
		Game.StepFrames(120);

		CheckNear(GetLocation(*Box), FVector(0.0, FloorTop + 0.25, 0.0), 1.0e-3);
		// It lands flat, and so is turned as it was.
		CheckNear(std::abs(glm::dot(GetRotation(*Box), Upright)), 1.0, 1.0e-6);
	}

	TEST_CASE("A collider off its entity's origin collides where the entity's rotation puts it")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		Game.AddFloor();
		// Turned a quarter about Z, the entity's X axis points up: the ball is a metre above the origin and half a
		// metre along Z from it, and so is the centre of mass.
		const FQuat Turned = Turn(90.0f, FVector3f(0.0f, 0.0f, 1.0f));
		const WRigidBodyComponent* const Body =
			Game.AddBody(FVector(2.0, 3.0, -1.0), EBodyMotion::Dynamic, 1.0f, Turned);
		FChronoGame::AddBall(*Body, BallRadius)->Offset = FVector3f(1.0f, 0.0f, 0.5f);

		Game.BeginPlay();
		Game.StepFrames(120);

		// The ball rests on the floor, with the origin a metre below its centre.
		CheckNear(GetLocation(*Body), FVector(2.0, FloorTop + BallRadius - 1.0, -1.0), 1.0e-3);
		CheckNear(std::abs(glm::dot(GetRotation(*Body), Turned)), 1.0, 1.0e-6);
		CHECK(CountProblems(Game.GetMessages()) == 0);
	}

	TEST_CASE("A velocity set before the first frame moves a body at that velocity in its first frame, less gravity")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		const FVector Start(2.0, 5.0, -1.0);
		WRigidBodyComponent* const Body = Game.AddBody(Start, EBodyMotion::Dynamic);
		FChronoGame::AddBall(*Body, BallRadius);

		Game.BeginPlay();
		// As a component would in its BeginPlay: the body is made in the first frame, after the components begin.
		Body->SetLinearVelocity(FVector3f(1.0f, 2.0f, -3.0f));
		Game.StepFrames(1);

		CheckNear(GetLocation(*Body),
			Start + FVector(FrameSeconds, FallDistance(2.0, SubStepsPerFrame), -3.0 * FrameSeconds),
			1.0e-9);
		CheckNear(Body->GetLinearVelocity().x, 1.0, 1.0e-6);
		CheckNear(Body->GetLinearVelocity().y, FallVelocity(2.0, SubStepsPerFrame), 1.0e-6);
		CheckNear(Body->GetLinearVelocity().z, -3.0, 1.0e-6);
	}

	TEST_CASE("An impulse changes a body's velocity by the impulse over its mass, and adds to how fast it falls")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		const FVector Start(0.0, 5.0, 0.0);
		WRigidBodyComponent* const Body = Game.AddBody(Start, EBodyMotion::Dynamic, 2.0f);
		FChronoGame::AddBall(*Body, BallRadius);

		Game.BeginPlay();
		// A frame of falling first, so that the impulse is given to a body that moves already.
		Game.StepFrames(1);
		Body->AddImpulse(FVector3f(4.0f, 1.0f, -1.0f));
		Game.StepFrames(1);

		CheckNear(Body->GetLinearVelocity().x, 2.0, 1.0e-6);
		CheckNear(Body->GetLinearVelocity().y, FallVelocity(0.5, 2 * SubStepsPerFrame), 1.0e-6);
		CheckNear(Body->GetLinearVelocity().z, -0.5, 1.0e-6);
		const double FirstFrameFall = FallDistance(0.0, SubStepsPerFrame);
		const double SecondFrameFall = FallDistance(FallVelocity(0.5, SubStepsPerFrame), SubStepsPerFrame);
		CheckNear(GetLocation(*Body),
			Start + FVector(2.0 * FrameSeconds, FirstFrameFall + SecondFrameFall, -0.5 * FrameSeconds),
			1.0e-9);
	}

	TEST_CASE("A force for one step changes the velocity by the force over the mass times a frame, and no more after")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		// Turned, so that the force is along the world's axes and not the body's.
		WRigidBodyComponent* const Body =
			Game.AddBody(FVector(0.0, 5.0, 0.0), EBodyMotion::Dynamic, 2.0f, Turn(90.0f, FVector3f(0.0f, 1.0f, 0.0f)));
		// Its centre of mass is half a metre off its origin, where a force would turn it.
		FChronoGame::AddBall(*Body, BallRadius)->Offset = FVector3f(0.0f, 0.5f, 0.0f);

		Game.BeginPlay();
		Body->AddForce(FVector3f(12.0f, 0.0f, 0.0f));
		Game.StepFrames(1);
		CheckNear(Body->GetLinearVelocity().x, 12.0 / 2.0 * FrameSeconds, 1.0e-6);
		// A force acts at the centre of mass, and turns nothing.
		CheckNear(FVector(Body->GetAngularVelocity()), FVector(0.0), 1.0e-9);

		// The step after it has no force: the accumulator was emptied.
		Game.StepFrames(1);
		CheckNear(Body->GetLinearVelocity().x, 0.1, 1.0e-6);
		CheckNear(Body->GetLinearVelocity().y, FallVelocity(0.0, 2 * SubStepsPerFrame), 1.0e-6);
		CheckNear(FVector(Body->GetAngularVelocity()), FVector(0.0), 1.0e-9);
	}

	TEST_CASE("A force given to a falling body that touches nothing reaches its step")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		const FVector Start(0.0, 5.0, 0.0);
		WRigidBodyComponent* const Body = Game.AddBody(Start, EBodyMotion::Dynamic, 2.0f);
		FChronoGame::AddBall(*Body, BallRadius);

		Game.BeginPlay();
		// Steps without a contact, in which Chrono works out no force unless it is told to.
		Game.StepFrames(10);
		CHECK(Body->GetLinearVelocity().x == 0.0f);
		Body->AddForce(FVector3f(12.0f, 0.0f, 0.0f));
		Game.StepFrames(1);
		CheckNear(Body->GetLinearVelocity().x, 0.1, 1.0e-6);
		Game.StepFrames(1);
		CheckNear(Body->GetLinearVelocity().x, 0.1, 1.0e-6);
		// Gravity went on pulling as before, frame after frame.
		CheckNear(GetLocation(*Body).y, Start.y + FallDistance(0.0, 12 * SubStepsPerFrame), 1.0e-9);
	}

	TEST_CASE("A body whose centre of mass is off its entity's origin turns about its centre of mass")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		const FVector Start(0.0, 10.0, 0.0);
		WRigidBodyComponent* const Body = Game.AddBody(Start, EBodyMotion::Dynamic);
		// Its only collider is a metre along X from the origin, and so is its centre of mass.
		const FVector3f CenterOffset(1.0f, 0.0f, 0.0f);
		FChronoGame::AddBall(*Body, BallRadius)->Offset = CenterOffset;

		Game.BeginPlay();
		// Half a turn about Y in a second.
		Body->SetAngularVelocity(FVector3f(0.0f, std::numbers::pi_v<float>, 0.0f));
		for (int32 Frame = 1; Frame <= 60; ++Frame)
		{
			Game.StepFrames(1);
			// Gravity pulls at the centre of mass and turns nothing: the centre falls straight down.
			const FVector Center = GetLocation(*Body) + FVector(GetRotation(*Body) * CenterOffset);
			CheckNear(Center, FVector(1.0, Start.y + FallDistance(0.0, Frame * SubStepsPerFrame), 0.0), 1.0e-6);
		}
		// Half a turn later the origin is on the other side of the centre of mass.
		CheckNear(GetLocation(*Body).x, 2.0, 1.0e-6);
		CheckNear(GetLocation(*Body).z, 0.0, 1.0e-6);
	}

	TEST_CASE("A body whose inertia has products of inertia keeps its angular momentum")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		WRigidBodyComponent* const Body = Game.AddBody(FVector(0.0, 20.0, 0.0), EBodyMotion::Dynamic, 3.0f);
		// Two colliders off the origin along two axes each, so that the inertia about the centre of mass has products.
		WBoxColliderComponent* const Box = FChronoGame::AddBox(*Body, FVector3f(0.4f, 0.2f, 0.1f));
		Box->Offset = FVector3f(0.6f, 0.4f, 0.0f);
		WSphereColliderComponent* const Ball = FChronoGame::AddBall(*Body, 0.3f);
		Ball->Offset = FVector3f(-0.4f, 0.0f, 0.5f);
		const FPhysicsMassProperties MassProperties =
			FPhysicsMassProperties::Compute(3.0f, std::vector<FPhysicsShape>{MakeShape(*Box), MakeShape(*Ball)});
		REQUIRE(std::abs(MassProperties.InertiaOffDiagonal.x) > 0.05);
		REQUIRE(std::abs(MassProperties.InertiaOffDiagonal.y) > 0.05);
		REQUIRE(std::abs(MassProperties.InertiaOffDiagonal.z) > 0.05);
		const FVector Diagonal = MassProperties.InertiaDiagonal;
		const FVector OffDiagonal = MassProperties.InertiaOffDiagonal;
		const glm::dmat3 Inertia(Diagonal.x,
			OffDiagonal.x,
			OffDiagonal.y,
			OffDiagonal.x,
			Diagonal.y,
			OffDiagonal.z,
			OffDiagonal.y,
			OffDiagonal.z,
			Diagonal.z);

		Game.BeginPlay();
		const FVector3f StartVelocity(1.0f, 2.0f, 0.5f);
		Body->SetAngularVelocity(StartVelocity);
		const FVector StartMomentum = Inertia * FVector(StartVelocity);
		double LargestDrift = 0.0;
		for (int32 Frame = 0; Frame < 60; ++Frame)
		{
			Game.StepFrames(1);
			// The tensor turned into the world, times the angular velocity there.
			const glm::dmat3 Turned = glm::dmat3(glm::mat3_cast(GetRotation(*Body)));
			const FVector Momentum = Turned * Inertia * glm::transpose(Turned) * FVector(Body->GetAngularVelocity());
			LargestDrift = std::max(LargestDrift, glm::length(Momentum - StartMomentum) / glm::length(StartMomentum));
		}
		CHECK(LargestDrift < 1.0e-2);
	}

	TEST_CASE("Two colliders of restitution 1 and 0 combine to no bounce, as the smaller of the two")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		for (const float FloorRestitution : {0.0f, 1.0f})
		{
			CAPTURE(FloorRestitution);
			const FChronoGame Game;
			Game.AddFloor()->Restitution = FloorRestitution;
			const WRigidBodyComponent* const Ball = Game.AddBody(FVector(0.0, 1.5, 0.0), EBodyMotion::Dynamic);
			FChronoGame::AddBall(*Ball, BallRadius)->Restitution = 1.0f;

			Game.BeginPlay();
			// It lands at about 4.4 m/s after a little under half a second, and has landed once it rests or rises.
			bool bHasLanded = false;
			double HighestAfterLanding = 0.0;
			for (int32 Frame = 0; Frame < 90; ++Frame)
			{
				Game.StepFrames(1);
				const double Height = GetLocation(*Ball).y;
				bHasLanded = bHasLanded || Height < FloorTop + BallRadius + 0.01 || Ball->GetLinearVelocity().y > 0.0f;
				if (bHasLanded)
				{
					HighestAfterLanding = std::max(HighestAfterLanding, Height);
				}
			}
			REQUIRE(bHasLanded);
			if (FloorRestitution == 0.0f)
			{
				CHECK(HighestAfterLanding < FloorTop + BallRadius + 0.01);
			}
			else
			{
				// Of restitution 1 both, it bounces back up to near where it was let go.
				CHECK(HighestAfterLanding > 1.3);
			}
		}
	}

	TEST_CASE("A box slid along a floor stops as their friction says, the smaller of the two")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		for (const float FloorFriction : {0.0f, 0.5f})
		{
			CAPTURE(FloorFriction);
			const FChronoGame Game;
			Game.AddFloor()->Friction = FloorFriction;
			WRigidBodyComponent* const Box = Game.AddBody(FVector(-2.0, FloorTop + 0.5, 0.0), EBodyMotion::Dynamic);
			FChronoGame::AddBox(*Box, FVector3f(0.5f))->Friction = 1.0f;

			Game.BeginPlay();
			Box->SetLinearVelocity(FVector3f(3.0f, 0.0f, 0.0f));
			Game.StepFrames(90);

			if (FloorFriction == 0.0f)
			{
				// Without friction it slides on at the speed it was given, 4.5 metres in a second and a half.
				CheckNear(Box->GetLinearVelocity().x, 3.0, 1.0e-3);
				CheckNear(GetLocation(*Box).x, 2.5, 1.0e-2);
			}
			else
			{
				// Slowed by 0.5 g, it stops after 9 / 9.81 metres, in about 0.6 seconds.
				CheckNear(Box->GetLinearVelocity().x, 0.0, 1.0e-3);
				CheckNear(GetLocation(*Box).x, -2.0 + 9.0 / Gravity, 2.0e-2);
			}
		}
	}

	TEST_CASE("Playing the same scene of several bodies twice in one process gives the same transforms to the last bit")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const std::vector<double> First = PlayPile();
		const std::vector<double> Second = PlayPile();

		REQUIRE(First.size() == Second.size());
		int32 DifferentCount = 0;
		for (std::size_t Index = 0; Index < First.size(); ++Index)
		{
			DifferentCount += First[Index] == Second[Index] ? 0 : 1;
		}
		CHECK(DifferentCount == 0);
	}

	TEST_CASE("A game of the plugin's scenes logs no warning and no error, and writes nothing to standard output")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		std::optional<std::string> Written;
		{
			const FChronoGame Game;
			Game.AddFloor();
			for (const FVector& Location : {FVector(0.0, 1.0, 0.0), FVector(0.2, 2.5, 0.0), FVector(3.0, 1.0, 1.0)})
			{
				const WRigidBodyComponent* const Ball = Game.AddBody(Location, EBodyMotion::Dynamic);
				FChronoGame::AddBall(*Ball, BallRadius);
			}
			const WRigidBodyComponent* const Box = Game.AddBody(FVector(-2.0, 2.0, 0.0), EBodyMotion::Dynamic);
			FChronoGame::AddBox(*Box, FVector3f(0.5f));
			// Asked before the capture, where a failure is reported to the reader: BeginPlay requires the backend.
			REQUIRE(FPhysicsBackends::FindActive() != nullptr);

			FScopedStandardStreamsCapture Capture;
			REQUIRE(Capture.IsCapturing());
			Game.BeginPlay();
			Game.StepFrames(120);
			Game.GetScene().EndPlay();
			Written = Capture.Finish();
			CHECK(CountProblems(Game.GetMessages()) == 0);
		}
		REQUIRE(Written.has_value());
		CHECK(*Written == "");
	}

	TEST_CASE("A body is where its description puts it, at rest, until a step moves it")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		const FActiveChronoPhysics Physics;
		const std::unique_ptr<IPhysicsScene> Scene = Physics.CreateScene();
		FPhysicsShape OffCenter = MakeBallShape(BallRadius);
		OffCenter.Offset = FVector3f(0.5f, -0.25f, 1.0f);
		FPhysicsBodyDescription Description = MakeBody(EBodyMotion::Dynamic, FVector(1.5, 2.5, -3.5), {OffCenter});
		Description.Rotation = Turn(40.0f, FVector3f(1.0f, 2.0f, 3.0f));

		const int64 Body = Scene->AddBody(Description);

		const FPhysicsBodyState State = Scene->GetBodyState(Body);
		CHECK(State.Location == Description.Location);
		CheckNear(std::abs(glm::dot(State.Rotation, Description.Rotation)), 1.0, 1.0e-7);
		CHECK(State.LinearVelocity == FVector3f(0.0f));
		CHECK(State.AngularVelocity == FVector3f(0.0f));
	}

	TEST_CASE("Moving a body puts it at a place and a rotation and keeps how it moves and turns")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		const FActiveChronoPhysics Physics;
		const std::unique_ptr<IPhysicsScene> Scene = Physics.CreateScene();
		FPhysicsShape OffCenter = MakeBallShape(BallRadius);
		OffCenter.Offset = FVector3f(1.0f, 0.0f, 0.0f);
		const int64 Body = Scene->AddBody(MakeBody(EBodyMotion::Dynamic, FVector(0.0), {OffCenter}));
		Scene->SetLinearVelocity(Body, FVector3f(1.0f, 2.0f, 3.0f));
		Scene->SetAngularVelocity(Body, FVector3f(0.5f, -1.0f, 2.0f));

		const FQuat Rotation = Turn(120.0f, FVector3f(0.0f, 1.0f, 1.0f));
		Scene->MoveBody(Body, FVector(4.0, -2.0, 7.0), Rotation);

		const FPhysicsBodyState State = Scene->GetBodyState(Body);
		CHECK(State.Location == FVector(4.0, -2.0, 7.0));
		CheckNear(std::abs(glm::dot(State.Rotation, Rotation)), 1.0, 1.0e-7);
		CheckNear(FVector(State.LinearVelocity), FVector(1.0, 2.0, 3.0), 1.0e-6);
		CheckNear(FVector(State.AngularVelocity), FVector(0.5, -1.0, 2.0), 1.0e-6);
	}

	TEST_CASE("A body added after the first step collides")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		const FActiveChronoPhysics Physics;
		const std::unique_ptr<IPhysicsScene> Scene = Physics.CreateScene();
		AddFloor(*Scene);
		StepFrames(*Scene, 1);

		const int64 Ball =
			Scene->AddBody(MakeBody(EBodyMotion::Dynamic, FVector(0.0, 1.0, 0.0), {MakeBallShape(BallRadius)}));
		StepFrames(*Scene, 120);

		CheckNear(Scene->GetBodyState(Ball).Location, FVector(0.0, FloorTop + BallRadius, 0.0), 1.0e-3);
	}

	TEST_CASE("A removed body collides no more, and the numbers of bodies are never given again")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		const FActiveChronoPhysics Physics;
		const std::unique_ptr<IPhysicsScene> Scene = Physics.CreateScene();
		const int64 Floor = AddFloor(*Scene);
		const int64 Ball =
			Scene->AddBody(MakeBody(EBodyMotion::Dynamic, FVector(0.0, 1.0, 0.0), {MakeBallShape(BallRadius)}));
		CHECK(Floor == 1);
		CHECK(Ball == 2);

		Scene->RemoveBody(Floor);
		StepFrames(*Scene, 60);

		// It fell through where the floor was.
		CheckNear(Scene->GetBodyState(Ball).Location.y, 1.0 + FallDistance(0.0, 60 * SubStepsPerFrame), 1.0e-9);
		CHECK(Scene->AddBody(MakeBody(EBodyMotion::Static, FVector(0.0), {})) == 3);
	}

	TEST_CASE("A ball falls from where it rested once the floor under it is destroyed during a game")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		WEntity* const Floor = Game.AddFloor()->GetOwner();
		const WRigidBodyComponent* const Ball = Game.AddBody(FVector(0.5, 1.0, -0.5), EBodyMotion::Dynamic);
		FChronoGame::AddBall(*Ball, BallRadius);

		Game.BeginPlay();
		Game.StepFrames(90);
		const FVector Resting = GetLocation(*Ball);
		CheckNear(Resting, FVector(0.5, FloorTop + BallRadius, -0.5), 1.0e-3);
		const double RestingVelocity = Ball->GetLinearVelocity().y;
		CheckNear(RestingVelocity, 0.0, 1.0e-3);

		// Destroyed while Chrono still holds its contact with the ball, which the next step finds no more.
		Floor->Destroy();
		Game.StepFrames(30);

		// From there it falls as through air.
		CheckNear(GetLocation(*Ball),
			Resting + FVector(0.0, FallDistance(RestingVelocity, 30 * SubStepsPerFrame), 0.0),
			1.0e-6);
		CHECK(CountProblems(Game.GetMessages()) == 0);
	}

	TEST_CASE("A box falls once the box under it is destroyed during a game, and the box beside them stays at rest")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		Game.AddFloor();
		const FVector3f HalfExtents(0.5f);
		const WRigidBodyComponent* const Lower = Game.AddBody(FVector(0.0, FloorTop + 0.5, 0.0), EBodyMotion::Dynamic);
		FChronoGame::AddBox(*Lower, HalfExtents);
		const WRigidBodyComponent* const Upper = Game.AddBody(FVector(0.0, FloorTop + 1.5, 0.0), EBodyMotion::Dynamic);
		FChronoGame::AddBox(*Upper, HalfExtents);
		const WRigidBodyComponent* const Beside = Game.AddBody(FVector(2.0, FloorTop + 0.5, 0.0), EBodyMotion::Dynamic);
		FChronoGame::AddBox(*Beside, HalfExtents);

		Game.BeginPlay();
		Game.StepFrames(60);
		CheckNear(GetLocation(*Upper), FVector(0.0, FloorTop + 1.5, 0.0), 1.0e-3);
		const FVector BesideResting = GetLocation(*Beside);

		// Destroyed while Chrono holds its contacts with the floor and with the box on it.
		Lower->GetOwner()->Destroy();
		Game.StepFrames(120);

		CheckNear(GetLocation(*Upper), FVector(0.0, FloorTop + 0.5, 0.0), 1.0e-3);
		CheckNear(GetLocation(*Beside), BesideResting, 1.0e-6);
		CHECK(CountProblems(Game.GetMessages()) == 0);
	}

	TEST_CASE("A kinematic body is at its last target from the next step on, at rest, and what lands on it rests there")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		const FActiveChronoPhysics Physics;
		const std::unique_ptr<IPhysicsScene> Scene = Physics.CreateScene();
		const int64 Platform = Scene->AddBody(
			MakeBody(EBodyMotion::Kinematic, FVector(0.0, -20.0, 0.0), {MakeBoxShape(FVector3f(2.0f, 0.5f, 2.0f))}));
		const int64 Ball =
			Scene->AddBody(MakeBody(EBodyMotion::Dynamic, FVector(0.0, 1.0, 0.0), {MakeBallShape(BallRadius)}));

		Scene->SetKinematicTarget(Platform, FVector(5.0, 5.0, 5.0), Turn(90.0f, FVector3f(0.0f, 1.0f, 0.0f)));
		const FQuat Rotation = Turn(30.0f, FVector3f(0.0f, 1.0f, 0.0f));
		Scene->SetKinematicTarget(Platform, FVector(0.0, -0.5, 0.0), Rotation);
		CHECK(Scene->GetBodyState(Platform).Location == FVector(0.0, -20.0, 0.0));
		StepFrames(*Scene, 1);
		FPhysicsBodyState State = Scene->GetBodyState(Platform);
		CHECK(State.Location == FVector(0.0, -0.5, 0.0));
		CheckNear(std::abs(glm::dot(State.Rotation, Rotation)), 1.0, 1.0e-7);
		CHECK(State.LinearVelocity == FVector3f(0.0f));
		CHECK(State.AngularVelocity == FVector3f(0.0f));

		// Without a new target it stays.
		StepFrames(*Scene, 120);
		State = Scene->GetBodyState(Platform);
		CHECK(State.Location == FVector(0.0, -0.5, 0.0));
		CheckNear(Scene->GetBodyState(Ball).Location, FVector(0.0, 0.5, 0.0), 1.0e-3);
	}

	TEST_CASE("A kinematic body that is moved after it reached its target stays where it was moved")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		const FActiveChronoPhysics Physics;
		const std::unique_ptr<IPhysicsScene> Scene = Physics.CreateScene();
		const int64 Platform =
			Scene->AddBody(MakeBody(EBodyMotion::Kinematic, FVector(0.0), {MakeBoxShape(FVector3f(2.0f, 0.5f, 2.0f))}));
		const FQuat Unturned(1.0f, 0.0f, 0.0f, 0.0f);
		Scene->SetKinematicTarget(Platform, FVector(1.0, 2.0, 3.0), Unturned);
		StepFrames(*Scene, 1);
		REQUIRE(Scene->GetBodyState(Platform).Location == FVector(1.0, 2.0, 3.0));

		const FQuat Turned = Turn(45.0f, FVector3f(1.0f, 0.0f, 0.0f));
		Scene->MoveBody(Platform, FVector(-4.0, 5.0, -6.0), Turned);
		StepFrames(*Scene, 2);

		// The target was reached, and is not taken again.
		const FPhysicsBodyState State = Scene->GetBodyState(Platform);
		CHECK(State.Location == FVector(-4.0, 5.0, -6.0));
		CheckNear(std::abs(glm::dot(State.Rotation, Turned)), 1.0, 1.0e-7);
	}

	TEST_CASE("Forces, impulses, velocities and targets move only the bodies whose motion they are for")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		const FActiveChronoPhysics Physics;
		const std::unique_ptr<IPhysicsScene> Scene = Physics.CreateScene();
		const std::vector<FPhysicsShape> Shapes = {MakeBoxShape(FVector3f(0.5f))};
		const int64 Static = Scene->AddBody(MakeBody(EBodyMotion::Static, FVector(0.0, 0.0, 0.0), Shapes));
		const int64 Kinematic = Scene->AddBody(MakeBody(EBodyMotion::Kinematic, FVector(5.0, 0.0, 0.0), Shapes));
		const int64 Dynamic = Scene->AddBody(MakeBody(EBodyMotion::Dynamic, FVector(10.0, 0.0, 0.0), Shapes));

		for (const int64 Body : {Static, Kinematic})
		{
			Scene->AddForce(Body, FVector3f(100.0f, 0.0f, 0.0f));
			Scene->AddImpulse(Body, FVector3f(100.0f, 0.0f, 0.0f));
			Scene->SetLinearVelocity(Body, FVector3f(100.0f, 0.0f, 0.0f));
			Scene->SetAngularVelocity(Body, FVector3f(100.0f, 0.0f, 0.0f));
		}
		Scene->SetKinematicTarget(Static, FVector(0.0, 7.0, 0.0), FQuat(1.0f, 0.0f, 0.0f, 0.0f));
		Scene->SetKinematicTarget(Dynamic, FVector(10.0, 7.0, 0.0), FQuat(1.0f, 0.0f, 0.0f, 0.0f));
		StepFrames(*Scene, 1);

		for (const int64 Body : {Static, Kinematic})
		{
			const FPhysicsBodyState State = Scene->GetBodyState(Body);
			CHECK(State.Location == (Body == Static ? FVector(0.0) : FVector(5.0, 0.0, 0.0)));
			CHECK(State.LinearVelocity == FVector3f(0.0f));
			CHECK(State.AngularVelocity == FVector3f(0.0f));
		}
		CheckNear(
			Scene->GetBodyState(Dynamic).Location, FVector(10.0, FallDistance(0.0, SubStepsPerFrame), 0.0), 1.0e-9);
	}

	TEST_CASE("Capsules and meshes collide with nothing yet, which a scene warns of once for each kind")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		const FActiveChronoPhysics Physics;
		const std::unique_ptr<IPhysicsScene> Scene = Physics.CreateScene();
		FPhysicsShape Capsule;
		Capsule.Kind = EPhysicsShapeKind::Capsule;
		Capsule.Radius = 0.5f;
		Capsule.Height = 1.0f;
		FPhysicsShape Mesh;
		Mesh.Kind = EPhysicsShapeKind::Mesh;
		Mesh.Vertices = {FVector3f(-5.0f, 0.0f, -5.0f), FVector3f(-5.0f, 0.0f, 5.0f), FVector3f(5.0f, 0.0f, 0.0f)};
		Mesh.Indices = {0, 1, 2};

		Scene->AddBody(MakeBody(EBodyMotion::Static, FVector(0.0, -0.5, 0.0), {Mesh}));
		Scene->AddBody(MakeBody(EBodyMotion::Static, FVector(0.0, -2.0, 0.0), {Mesh, Mesh}));
		const int64 Falling = Scene->AddBody(MakeBody(EBodyMotion::Dynamic, FVector(0.0, 2.0, 0.0), {Capsule}));
		Scene->AddBody(MakeBody(EBodyMotion::Dynamic, FVector(0.0, 9.0, 0.0), {Capsule, MakeBallShape(0.5f)}));
		const int64 Floor = AddFloor(*Scene);
		CHECK(Floor == 5);
		StepFrames(*Scene, 60);

		const std::vector<FLogMessage> Messages = LogCapture.GetMessages();
		CHECK(CountWarnings(Messages, "capsule") == 1);
		CHECK(CountWarnings(Messages, "mesh") == 1);
		CHECK(CountProblems(Messages) == 2);
		// The capsule fell through the meshes and the box as through air.
		CheckNear(Scene->GetBodyState(Falling).Location.y, 2.0 + FallDistance(0.0, 60 * SubStepsPerFrame), 1.0e-9);
	}

	TEST_CASE("A trigger collides with nothing")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		const FActiveChronoPhysics Physics;
		const std::unique_ptr<IPhysicsScene> Scene = Physics.CreateScene();
		FPhysicsShape Trigger = MakeBoxShape(FVector3f(5.0f, 0.5f, 5.0f));
		Trigger.bIsTrigger = true;
		Scene->AddBody(MakeBody(EBodyMotion::Static, FVector(0.0, -0.5, 0.0), {Trigger}));
		const int64 Ball =
			Scene->AddBody(MakeBody(EBodyMotion::Dynamic, FVector(0.0, 1.0, 0.0), {MakeBallShape(BallRadius)}));

		StepFrames(*Scene, 60);

		CheckNear(Scene->GetBodyState(Ball).Location.y, 1.0 + FallDistance(0.0, 60 * SubStepsPerFrame), 1.0e-9);
		CHECK(CountProblems(LogCapture.GetMessages()) == 0);
	}

	TEST_CASE("A step reports no contacts and a ray meets nothing")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		const FActiveChronoPhysics Physics;
		const std::unique_ptr<IPhysicsScene> Scene = Physics.CreateScene();
		AddFloor(*Scene);
		Scene->AddBody(
			MakeBody(EBodyMotion::Dynamic, FVector(0.0, FloorTop + BallRadius, 0.0), {MakeBallShape(BallRadius)}));

		std::vector<FPhysicsContact> Contacts(3);
		Scene->Step(FrameSeconds, Contacts);

		CHECK(Contacts.empty());
		CHECK_FALSE(Scene->RayCast(FVector(0.0, 5.0, 0.0), FVector3f(0.0f, -1.0f, 0.0f), 10.0).has_value());
	}

	TEST_CASE("Naming a body that a scene does not have is a fatal error")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		const FActiveChronoPhysics Physics;
		const std::unique_ptr<IPhysicsScene> Scene = Physics.CreateScene();
		const int64 Removed = Scene->AddBody(MakeBody(EBodyMotion::Dynamic, FVector(0.0), {}));
		Scene->RemoveBody(Removed);
		const FVector Location(1.0);
		const FQuat Rotation(1.0f, 0.0f, 0.0f, 0.0f);
		const FVector3f Vector(1.0f);

		for (const int64 Body : {Removed, Removed + 1, int64{0}})
		{
			CAPTURE(Body);
			CHECK_THROWS_AS(Scene->MoveBody(Body, Location, Rotation), FFatalErrorException);
			CHECK_THROWS_AS(Scene->SetKinematicTarget(Body, Location, Rotation), FFatalErrorException);
			CHECK_THROWS_AS(Scene->AddForce(Body, Vector), FFatalErrorException);
			CHECK_THROWS_AS(Scene->AddImpulse(Body, Vector), FFatalErrorException);
			CHECK_THROWS_AS(Scene->SetLinearVelocity(Body, Vector), FFatalErrorException);
			CHECK_THROWS_AS(Scene->SetAngularVelocity(Body, Vector), FFatalErrorException);
			CHECK_THROWS_AS(static_cast<void>(Scene->GetBodyState(Body)), FFatalErrorException);
			CHECK(IsLastFatalError(LogCapture, NoBodyError));
			// Last: without the check, Chrono would be asked to remove a body that is not its own, which is undefined.
			CHECK_THROWS_AS(Scene->RemoveBody(Body), FFatalErrorException);
			CHECK(IsLastFatalError(LogCapture, NoBodyError));
		}
	}

	TEST_CASE("A step of no time, of less or of what is not a number of seconds is a fatal error")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		const FActiveChronoPhysics Physics;
		const std::unique_ptr<IPhysicsScene> Scene = Physics.CreateScene();
		std::vector<FPhysicsContact> Contacts;

		for (const double Seconds :
			{0.0, -FrameSeconds, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()})
		{
			CAPTURE(Seconds);
			CHECK_THROWS_AS(Scene->Step(Seconds, Contacts), FFatalErrorException);
			CHECK(IsLastFatalError(LogCapture, NoTimeError));
		}
	}

	TEST_CASE("A description of a body that is not as the interface asks is a fatal error, and makes no body")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		const FActiveChronoPhysics Physics;
		const std::unique_ptr<IPhysicsScene> Scene = Physics.CreateScene();
		constexpr double NotANumber = std::numeric_limits<double>::quiet_NaN();
		constexpr double Infinity = std::numeric_limits<double>::infinity();
		constexpr float NotANumberFloat = std::numeric_limits<float>::quiet_NaN();
		constexpr float InfinityFloat = std::numeric_limits<float>::infinity();
		const FPhysicsBodyDescription Valid = MakeBody(
			EBodyMotion::Dynamic, FVector(0.0, 1.0, 0.0), {MakeBoxShape(FVector3f(0.5f)), MakeBallShape(0.5f)});

		struct FBadDescription
		{
			std::string_view Name;
			FPhysicsBodyDescription Description;
			std::string_view Error;
		};
		std::vector<FBadDescription> BadDescriptions;
		const auto AddBad = [&](std::string_view Name,
								std::string_view Error,
								const std::function<void(FPhysicsBodyDescription&)>& Change)
		{
			FPhysicsBodyDescription Description = Valid;
			Change(Description);
			BadDescriptions.push_back({Name, Description, Error});
		};
		constexpr std::string_view PlacementError = "A physics body cannot be put at";
		constexpr std::string_view MassError = "A dynamic physics body needs a mass";
		constexpr std::string_view MeshError = "A dynamic physics body cannot have a mesh";
		constexpr std::string_view ShapeError = "A physics shape needs sizes";
		AddBad("location not a number",
			PlacementError,
			[&](FPhysicsBodyDescription& Bad) { Bad.Location.y = NotANumber; });
		AddBad("location infinite", PlacementError, [&](FPhysicsBodyDescription& Bad) { Bad.Location.z = -Infinity; });
		AddBad("rotation of length 2",
			PlacementError,
			[](FPhysicsBodyDescription& Bad) { Bad.Rotation = FQuat(2.0f, 0.0f, 0.0f, 0.0f); });
		AddBad("rotation of length 1.0002",
			PlacementError,
			[](FPhysicsBodyDescription& Bad) { Bad.Rotation = FQuat(1.0002f, 0.0f, 0.0f, 0.0f); });
		AddBad("rotation of no length",
			PlacementError,
			[](FPhysicsBodyDescription& Bad) { Bad.Rotation = FQuat(0.0f, 0.0f, 0.0f, 0.0f); });
		AddBad("rotation not a number",
			PlacementError,
			[&](FPhysicsBodyDescription& Bad) { Bad.Rotation = FQuat(1.0f, NotANumberFloat, 0.0f, 0.0f); });
		AddBad("mass of 0", MassError, [](FPhysicsBodyDescription& Bad) { Bad.MassProperties.Mass = 0.0; });
		AddBad("mass below 0", MassError, [](FPhysicsBodyDescription& Bad) { Bad.MassProperties.Mass = -1.0; });
		AddBad("mass not a number",
			MassError,
			[&](FPhysicsBodyDescription& Bad) { Bad.MassProperties.Mass = NotANumber; });
		AddBad("mass infinite", MassError, [&](FPhysicsBodyDescription& Bad) { Bad.MassProperties.Mass = Infinity; });
		AddBad("centre of mass not a number",
			MassError,
			[&](FPhysicsBodyDescription& Bad) { Bad.MassProperties.CenterOfMass.x = NotANumber; });
		AddBad("moment of inertia of 0",
			MassError,
			[](FPhysicsBodyDescription& Bad) { Bad.MassProperties.InertiaDiagonal.y = 0.0; });
		AddBad("moment of inertia infinite",
			MassError,
			[&](FPhysicsBodyDescription& Bad) { Bad.MassProperties.InertiaDiagonal.z = Infinity; });
		AddBad("product of inertia not a number",
			MassError,
			[&](FPhysicsBodyDescription& Bad) { Bad.MassProperties.InertiaOffDiagonal.z = NotANumber; });
		AddBad("dynamic with a mesh",
			MeshError,
			[](FPhysicsBodyDescription& Bad)
			{
				FPhysicsShape Mesh;
				Mesh.Kind = EPhysicsShapeKind::Mesh;
				Mesh.Vertices = {FVector3f(0.0f), FVector3f(1.0f, 0.0f, 0.0f), FVector3f(0.0f, 0.0f, 1.0f)};
				Mesh.Indices = {0, 1, 2};
				Bad.Shapes.push_back(Mesh);
			});
		AddBad("box of no depth", ShapeError, [](FPhysicsBodyDescription& Bad) { Bad.Shapes[0].HalfExtents.z = 0.0f; });
		AddBad("box infinite",
			ShapeError,
			[&](FPhysicsBodyDescription& Bad) { Bad.Shapes[0].HalfExtents.x = InfinityFloat; });
		AddBad(
			"ball of a radius below 0", ShapeError, [](FPhysicsBodyDescription& Bad) { Bad.Shapes[1].Radius = -1.0f; });
		AddBad("ball of a radius not a number",
			ShapeError,
			[&](FPhysicsBodyDescription& Bad) { Bad.Shapes[1].Radius = NotANumberFloat; });
		AddBad("offset infinite",
			ShapeError,
			[&](FPhysicsBodyDescription& Bad) { Bad.Shapes[1].Offset.y = InfinityFloat; });
		AddBad("friction below 0", ShapeError, [](FPhysicsBodyDescription& Bad) { Bad.Shapes[0].Friction = -0.5f; });
		AddBad("friction infinite",
			ShapeError,
			[&](FPhysicsBodyDescription& Bad) { Bad.Shapes[0].Friction = InfinityFloat; });
		AddBad(
			"restitution below 0", ShapeError, [](FPhysicsBodyDescription& Bad) { Bad.Shapes[1].Restitution = -0.1f; });
		AddBad(
			"restitution above 1", ShapeError, [](FPhysicsBodyDescription& Bad) { Bad.Shapes[1].Restitution = 1.5f; });
		AddBad("restitution not a number",
			ShapeError,
			[&](FPhysicsBodyDescription& Bad) { Bad.Shapes[1].Restitution = NotANumberFloat; });

		for (const FBadDescription& Bad : BadDescriptions)
		{
			CAPTURE(Bad.Name);
			CHECK_THROWS_AS(Scene->AddBody(Bad.Description), FFatalErrorException);
			CHECK(IsLastFatalError(LogCapture, Bad.Error));
		}

		// What is at the bounds is taken: no friction, a restitution of 0 or 1, a rotation that rounding has taken a
		// little from unit length, and a static or kinematic body, whose mass is not looked at, without one.
		FPhysicsBodyDescription AtBounds = Valid;
		AtBounds.Rotation = FQuat(1.00005f, 0.0f, 0.0f, 0.0f);
		AtBounds.Shapes[0].Friction = 0.0f;
		AtBounds.Shapes[0].Restitution = 1.0f;
		AtBounds.Shapes[1].Restitution = 0.0f;
		const int64 AtBoundsBody = Scene->AddBody(AtBounds);
		CHECK(AtBoundsBody == 1);
		// Chrono is given the rotation of unit length.
		CHECK(Scene->GetBodyState(AtBoundsBody).Rotation == FQuat(1.0f, 0.0f, 0.0f, 0.0f));
		for (const EBodyMotion Motion : {EBodyMotion::Static, EBodyMotion::Kinematic})
		{
			FPhysicsBodyDescription Massless = Valid;
			Massless.Motion = Motion;
			Massless.MassProperties = FPhysicsMassProperties();
			Massless.MassProperties.Mass = 0.0;
			Scene->AddBody(Massless);
		}
		CHECK(Scene->AddBody(Valid) == 4);
	}

	TEST_CASE("Moving, steering or pushing a body with what is not finite or a rotation not of unit length is fatal")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		const FActiveChronoPhysics Physics;
		const std::unique_ptr<IPhysicsScene> Scene = Physics.CreateScene();
		const std::vector<FPhysicsShape> Shapes = {MakeBoxShape(FVector3f(0.5f))};
		const int64 Static = Scene->AddBody(MakeBody(EBodyMotion::Static, FVector(0.0, 0.0, 0.0), Shapes));
		const int64 Kinematic = Scene->AddBody(MakeBody(EBodyMotion::Kinematic, FVector(5.0, 0.0, 0.0), Shapes));
		const int64 Dynamic = Scene->AddBody(MakeBody(EBodyMotion::Dynamic, FVector(10.0, 0.0, 0.0), Shapes));
		const FVector NotFinite(0.0, std::numeric_limits<double>::quiet_NaN(), 0.0);
		const FQuat Unit(1.0f, 0.0f, 0.0f, 0.0f);
		const FQuat Long(0.0f, 0.0f, 2.0f, 0.0f);
		const FVector3f NotFiniteVector(std::numeric_limits<float>::infinity(), 0.0f, 0.0f);
		constexpr std::string_view PlacementError = "A physics body cannot be put at";
		constexpr std::string_view VectorError = "A physics body cannot be pushed, or set moving";

		for (const int64 Body : {Static, Kinematic, Dynamic})
		{
			CAPTURE(Body);
			CHECK_THROWS_AS(Scene->MoveBody(Body, NotFinite, Unit), FFatalErrorException);
			CHECK(IsLastFatalError(LogCapture, PlacementError));
			CHECK_THROWS_AS(Scene->MoveBody(Body, FVector(1.0), Long), FFatalErrorException);
			CHECK(IsLastFatalError(LogCapture, PlacementError));
			CHECK_THROWS_AS(Scene->SetKinematicTarget(Body, NotFinite, Unit), FFatalErrorException);
			CHECK(IsLastFatalError(LogCapture, PlacementError));
			CHECK_THROWS_AS(Scene->SetKinematicTarget(Body, FVector(1.0), Long), FFatalErrorException);
			CHECK(IsLastFatalError(LogCapture, PlacementError));
			CHECK_THROWS_AS(Scene->AddForce(Body, NotFiniteVector), FFatalErrorException);
			CHECK(IsLastFatalError(LogCapture, VectorError));
			CHECK_THROWS_AS(Scene->AddImpulse(Body, NotFiniteVector), FFatalErrorException);
			CHECK(IsLastFatalError(LogCapture, VectorError));
			CHECK_THROWS_AS(Scene->SetLinearVelocity(Body, NotFiniteVector), FFatalErrorException);
			CHECK(IsLastFatalError(LogCapture, VectorError));
			CHECK_THROWS_AS(Scene->SetAngularVelocity(Body, NotFiniteVector), FFatalErrorException);
			CHECK(IsLastFatalError(LogCapture, VectorError));
		}

		// None of it reached a body.
		StepFrames(*Scene, 1);
		CHECK(Scene->GetBodyState(Static).Location == FVector(0.0));
		CHECK(Scene->GetBodyState(Kinematic).Location == FVector(5.0, 0.0, 0.0));
		const FPhysicsBodyState State = Scene->GetBodyState(Dynamic);
		CheckNear(State.Location, FVector(10.0, FallDistance(0.0, SubStepsPerFrame), 0.0), 1.0e-9);
		CheckNear(FVector(State.AngularVelocity), FVector(0.0), 1.0e-9);
	}
}

TEST_SUITE("FScopedStandardStreamsCapture")
{
	TEST_CASE("The capture finds what printf, std::cout and std::cerr write while it captures")
	{
		std::optional<std::string> Written;
		{
			FScopedStandardStreamsCapture Capture;
			REQUIRE(Capture.IsCapturing());
			std::printf("a");
			std::cout << "b";
			std::cerr << "c";
			Written = Capture.Finish();
		}
		REQUIRE(Written.has_value());
		CHECK(Written->size() == 3);
		CHECK(Written->find('a') != std::string::npos);
		CHECK(Written->find('b') != std::string::npos);
		CHECK(Written->find('c') != std::string::npos);
	}
}
