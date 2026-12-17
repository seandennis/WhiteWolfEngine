#include "Math/Quat.h"
#include "Math/Vector.h"
#include "Physics/BodyMotion.h"
#include "Physics/PhysicsBodyDescription.h"
#include "Physics/PhysicsBodyState.h"
#include "Physics/PhysicsContact.h"
#include "Physics/PhysicsMassProperties.h"
#include "Physics/PhysicsScene.h"
#include "Physics/RigidBodyComponent.h"
#include "TestChronoPhysics.h"

#include <doctest/doctest.h>
#include <glm/ext/quaternion_double.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <memory>
#include <numbers>
#include <vector>

namespace
{
	/**
	 * How far a kinematic body may be from where it was put at the end of a step, in metres, and how far turned from
	 * it, in radians: the imposed-motion link is solved by PSOR with the contacts, as closely as its iterations allow.
	 * Measured with a crate ten thousand times as heavy that it carries round, it was 5e-15 metres and 3e-8 radians,
	 * the rounding of a rotation in single precision (D-126).
	 */
	constexpr double KinematicTolerance = 1.0e-6;

	/**
	 * Returns the angle between two rotations, in radians, worked out in double precision from the rotation between
	 * them: the arc cosine of their dot product would make the rounding of single precision a thousandth of a radian.
	 */
	double AngleBetween(const FQuat& First, const FQuat& Second)
	{
		const glm::dquat Between = glm::conjugate(glm::dquat(First)) * glm::dquat(Second);
		const double Sine = glm::length(glm::dvec3(Between.x, Between.y, Between.z));
		return 2.0 * std::atan2(Sine, std::abs(Between.w));
	}
}

TEST_SUITE("FChronoPhysicsScene")
{
	TEST_CASE("A kinematic box that moves sideways pushes a sphere in front of it")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		Game.AddFloor();
		const WRigidBodyComponent* const Pusher = Game.AddBody(FVector(-2.0, 0.5, 0.0), EBodyMotion::Kinematic);
		FChronoGame::AddBox(*Pusher, FVector3f(0.5f));
		const WRigidBodyComponent* const Ball = Game.AddBody(FVector(0.0, BallRadius, 0.0), EBodyMotion::Dynamic);
		FChronoGame::AddBall(*Ball, BallRadius);

		Game.BeginPlay();
		// Two metres a second along X for a second and a half: the box meets the ball after half a second.
		for (int32 Frame = 1; Frame <= 90; ++Frame)
		{
			PlaceEntity(*Pusher, FVector(-2.0 + 2.0 * Frame * FrameSeconds, 0.5, 0.0));
			Game.StepFrames(1);
		}

		// The box's front is at 1.5 metres, and the ball before it, on the floor.
		const FVector BallLocation = GetLocation(*Ball);
		CHECK(BallLocation.x >= 1.5 + BallRadius - 1.0e-2);
		CheckNear(BallLocation.y, FloorTop + BallRadius, 1.0e-2);
		CHECK(CountProblems(Game.GetMessages()) == 0);
	}

	TEST_CASE(
		"A kinematic platform that rises lifts a box resting on it, and one moving sideways carries it by friction")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		const WRigidBodyComponent* const Platform = Game.AddBody(FVector(0.0), EBodyMotion::Kinematic);
		FChronoGame::AddBox(*Platform, FVector3f(2.0f, 0.25f, 2.0f));
		const WRigidBodyComponent* const Crate = Game.AddBody(FVector(0.0, 0.5, 0.0), EBodyMotion::Dynamic);
		FChronoGame::AddBox(*Crate, FVector3f(0.25f));

		Game.BeginPlay();
		Game.StepFrames(30);
		CheckNear(GetLocation(*Crate), FVector(0.0, 0.5, 0.0), 1.0e-3);

		// Half a metre up in a second, and half a second to settle.
		for (int32 Frame = 1; Frame <= 60; ++Frame)
		{
			PlaceEntity(*Platform, FVector(0.0, 0.5 * Frame * FrameSeconds, 0.0));
			Game.StepFrames(1);
		}
		Game.StepFrames(30);
		CheckNear(GetLocation(*Crate), FVector(0.0, 1.0, 0.0), 1.0e-3);

		// A metre along X in two seconds from rest, at half a metre per second squared, which friction holds.
		for (int32 Frame = 1; Frame <= 120; ++Frame)
		{
			const double Seconds = Frame * FrameSeconds;
			PlaceEntity(*Platform, FVector(0.25 * Seconds * Seconds, 0.5, 0.0));
			Game.StepFrames(1);
		}
		CheckNear(GetLocation(*Crate), FVector(1.0, 1.0, 0.0), 1.0e-3);
		CHECK(CountProblems(Game.GetMessages()) == 0);
	}

	TEST_CASE("A kinematic body is where it was put after every step, also under a body ten thousand times as heavy")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		const FActiveChronoPhysics Physics;
		const std::unique_ptr<IPhysicsScene> Scene = Physics.CreateScene();
		const int64 Platform = Scene->AddBody(
			MakeBody(EBodyMotion::Kinematic, FVector(0.0), {MakeBoxShape(FVector3f(2.0f, 0.25f, 2.0f))}));
		// The platform weighs a kilogram, and the crate on it ten tonnes.
		FPhysicsBodyDescription CrateDescription =
			MakeBody(EBodyMotion::Dynamic, FVector(0.0, 0.5, 0.0), {MakeBoxShape(FVector3f(0.25f))});
		CrateDescription.MassProperties = FPhysicsMassProperties::Compute(1.0e4f, CrateDescription.Shapes);
		const int64 Crate = Scene->AddBody(CrateDescription);
		std::vector<FPhysicsContact> Contacts;

		// Round a circle of a metre in four seconds, rising and turning about Y as it goes.
		double FarthestDistance = 0.0;
		double LargestAngle = 0.0;
		for (int32 Frame = 1; Frame <= 240; ++Frame)
		{
			const double Seconds = Frame * FrameSeconds;
			const double Angle = Seconds * std::numbers::pi / 2.0;
			const FVector Location(std::sin(Angle), 0.1 * Seconds, 1.0 - std::cos(Angle));
			const FQuat Rotation = Turn(static_cast<float>(10.0 * Seconds), FVector3f(0.0f, 1.0f, 0.0f));
			Scene->SetKinematicTarget(Platform, Location, Rotation);
			Scene->Step(FrameSeconds, Contacts);
			const FPhysicsBodyState State = Scene->GetBodyState(Platform);
			FarthestDistance = std::max(FarthestDistance, glm::length(State.Location - Location));
			LargestAngle = std::max(LargestAngle, AngleBetween(State.Rotation, Rotation));
		}

		CHECK(FarthestDistance <= KinematicTolerance);
		CHECK(LargestAngle <= KinematicTolerance);
		// The crate went round with it, and rose with it by 0.4 metres.
		CheckNear(Scene->GetBodyState(Crate).Location.y, 0.9, 1.0e-3);
		CHECK(CountProblems(LogCapture.GetMessages()) == 0);
	}

	TEST_CASE("A kinematic body passes through a static and a kinematic box, with no contact reported")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		const FActiveChronoPhysics Physics;
		const std::unique_ptr<IPhysicsScene> Scene = Physics.CreateScene();
		const std::vector<FPhysicsShape> Shapes = {MakeBoxShape(FVector3f(0.5f))};
		const int64 Static = Scene->AddBody(MakeBody(EBodyMotion::Static, FVector(0.0), Shapes));
		const int64 Still = Scene->AddBody(MakeBody(EBodyMotion::Kinematic, FVector(1.5, 0.0, 0.0), Shapes));
		const int64 Mover = Scene->AddBody(MakeBody(EBodyMotion::Kinematic, FVector(-3.0, 0.0, 0.0), Shapes));
		std::vector<FPhysicsContact> Contacts;

		// Six metres along X in a second, through both, where it was put after every step though nothing touches it.
		const FQuat Unturned(1.0f, 0.0f, 0.0f, 0.0f);
		double FarthestDistance = 0.0;
		for (int32 Frame = 1; Frame <= 60; ++Frame)
		{
			const FVector Target(-3.0 + 6.0 * Frame * FrameSeconds, 0.0, 0.0);
			Scene->SetKinematicTarget(Mover, Target, Unturned);
			Scene->Step(FrameSeconds, Contacts);
			CHECK(Contacts.empty());
			FarthestDistance = std::max(FarthestDistance, glm::length(Scene->GetBodyState(Mover).Location - Target));
		}

		CHECK(FarthestDistance <= KinematicTolerance);
		CheckNear(Scene->GetBodyState(Still).Location, FVector(1.5, 0.0, 0.0), KinematicTolerance);
		CHECK(Scene->GetBodyState(Static).Location == FVector(0.0));
		CHECK(CountProblems(LogCapture.GetMessages()) == 0);
	}

	TEST_CASE(
		"A kinematic body turns the shorter way round to a target given as the negated quaternion of a small turn")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		const FActiveChronoPhysics Physics;
		const std::unique_ptr<IPhysicsScene> Scene = Physics.CreateScene();
		const int64 Platform = Scene->AddBody(
			MakeBody(EBodyMotion::Kinematic, FVector(0.0), {MakeBoxShape(FVector3f(2.0f, 0.25f, 2.0f))}));
		std::vector<FPhysicsContact> Contacts;

		// Ten degrees about Y, which the negated quaternion is as well, in a frame: 600 degrees a second.
		const FQuat SmallTurn = Turn(10.0f, FVector3f(0.0f, 1.0f, 0.0f));
		Scene->SetKinematicTarget(Platform, FVector(0.0), -SmallTurn);
		Scene->Step(FrameSeconds, Contacts);

		const FPhysicsBodyState State = Scene->GetBodyState(Platform);
		CHECK(AngleBetween(State.Rotation, SmallTurn) <= KinematicTolerance);
		CheckNear(FVector(State.AngularVelocity), FVector(0.0, 600.0 * std::numbers::pi / 180.0, 0.0), 1.0e-3);
		CHECK(CountProblems(LogCapture.GetMessages()) == 0);
	}

	TEST_CASE("A kinematic body that is moved stands still where it was put, until it is given another target")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		const FActiveChronoPhysics Physics;
		const std::unique_ptr<IPhysicsScene> Scene = Physics.CreateScene();
		const int64 Mover =
			Scene->AddBody(MakeBody(EBodyMotion::Kinematic, FVector(0.0), {MakeBoxShape(FVector3f(0.5f))}));
		std::vector<FPhysicsContact> Contacts;
		const FQuat Unturned(1.0f, 0.0f, 0.0f, 0.0f);
		for (int32 Frame = 1; Frame <= 10; ++Frame)
		{
			Scene->SetKinematicTarget(Mover,
				FVector(6.0 * Frame * FrameSeconds, 0.0, 0.0),
				Turn(6.0f * static_cast<float>(Frame), FVector3f(0.0f, 1.0f, 0.0f)));
			Scene->Step(FrameSeconds, Contacts);
		}

		Scene->MoveBody(Mover, FVector(0.0, 5.0, 0.0), Unturned);
		const FPhysicsBodyState Moved = Scene->GetBodyState(Mover);
		CHECK(Moved.LinearVelocity == FVector3f(0.0f));
		CHECK(Moved.AngularVelocity == FVector3f(0.0f));
		Scene->Step(FrameSeconds, Contacts);

		const FPhysicsBodyState Stepped = Scene->GetBodyState(Mover);
		CheckNear(Stepped.Location, FVector(0.0, 5.0, 0.0), KinematicTolerance);
		CHECK(AngleBetween(Stepped.Rotation, Unturned) <= KinematicTolerance);
		CheckNear(FVector(Stepped.LinearVelocity), FVector(0.0), KinematicTolerance);
		CheckNear(FVector(Stepped.AngularVelocity), FVector(0.0), KinematicTolerance);
		CHECK(CountProblems(LogCapture.GetMessages()) == 0);
	}

	TEST_CASE("A kinematic body that is moved after it was given a target goes from where it was put to that target")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		const FActiveChronoPhysics Physics;
		const std::unique_ptr<IPhysicsScene> Scene = Physics.CreateScene();
		const int64 Mover =
			Scene->AddBody(MakeBody(EBodyMotion::Kinematic, FVector(0.0), {MakeBoxShape(FVector3f(0.5f))}));
		std::vector<FPhysicsContact> Contacts;
		const FQuat Unturned(1.0f, 0.0f, 0.0f, 0.0f);

		// The target is where the body is to be at the end of the next step, whatever moves it before that step.
		Scene->SetKinematicTarget(Mover, FVector(1.0, 0.0, 0.0), Unturned);
		Scene->MoveBody(Mover, FVector(0.0, 5.0, 0.0), Unturned);
		Scene->Step(FrameSeconds, Contacts);

		const FPhysicsBodyState Stepped = Scene->GetBodyState(Mover);
		CheckNear(Stepped.Location, FVector(1.0, 0.0, 0.0), KinematicTolerance);
		// It went the whole way from where it was put in the frame.
		CheckNear(FVector(Stepped.LinearVelocity), FVector(1.0, -5.0, 0.0) / FrameSeconds, 1.0e-3);
		CHECK(CountProblems(LogCapture.GetMessages()) == 0);
	}
}
