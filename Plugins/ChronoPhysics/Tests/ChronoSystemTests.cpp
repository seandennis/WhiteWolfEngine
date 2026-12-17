#include "ChronoSystem.h"

#include "Logging/LogMessage.h"
#include "Logging/LogVerbosity.h"
#include "Plugins/PluginDescriptor.h"
#include "Plugins/PluginManager.h"
#include "TestChronoPhysics.h"
#include "TestSupport/FatalErrorException.h"
#include "TestSupport/ScopedLogCapture.h"
#include "TestSupport/ScopedTestPlugins.h"

#include <chrono/collision/ChCollisionShapeBox.h>
#include <chrono/collision/ChCollisionShapeSphere.h>
#include <chrono/collision/ChCollisionSystem.h>
#include <chrono/collision/bullet/ChCollisionSystemBullet.h>
#include <chrono/core/ChTypes.h>
#include <chrono/core/ChVector3.h>
#include <chrono/physics/ChBody.h>
#include <chrono/physics/ChContactContainerNSC.h>
#include <chrono/physics/ChContactMaterialNSC.h>
#include <chrono/physics/ChSystemNSC.h>
#include <chrono/solver/ChIterativeSolverVI.h>
#include <chrono/solver/ChSolver.h>
#include <chrono/timestepper/ChTimestepper.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace
{
	/**
	 * Adds a fixed box of 10 by 1 by 10 metres to a system, whose top is the plane y = 0, for balls to land on.
	 *
	 * @return The box's body.
	 */
	std::shared_ptr<chrono::ChBody> AddGround(chrono::ChSystemNSC& System)
	{
		const std::shared_ptr<chrono::ChBody> Ground = chrono_types::make_shared<chrono::ChBody>();
		Ground->SetFixed(true);
		Ground->SetPos(chrono::ChVector3d(0.0, -0.5, 0.0));
		Ground->EnableCollision(true);
		Ground->AddCollisionShape(chrono_types::make_shared<chrono::ChCollisionShapeBox>(
			chrono_types::make_shared<chrono::ChContactMaterialNSC>(), 10.0, 1.0, 10.0));
		System.AddBody(Ground);
		return Ground;
	}

	/**
	 * Adds a ball of a kilogram, which collides, to a system, at rest with its centre at a height above the origin.
	 *
	 * @return The ball's body.
	 */
	std::shared_ptr<chrono::ChBody> AddBall(chrono::ChSystemNSC& System, double Height)
	{
		const std::shared_ptr<chrono::ChBody> Ball = chrono_types::make_shared<chrono::ChBody>();
		Ball->SetMass(1.0);
		// A solid ball's: two fifths of its mass times the square of its radius.
		const double Inertia = 0.4 * BallRadius * BallRadius;
		Ball->SetInertiaXX(chrono::ChVector3d(Inertia, Inertia, Inertia));
		Ball->SetPos(chrono::ChVector3d(0.0, Height, 0.0));
		Ball->EnableCollision(true);
		Ball->AddCollisionShape(chrono_types::make_shared<chrono::ChCollisionShapeSphere>(
			chrono_types::make_shared<chrono::ChContactMaterialNSC>(), BallRadius));
		System.AddBody(Ball);
		return Ball;
	}

	/** Steps a system for a number of frames of a game. */
	void StepFrames(FChronoSystem& System, int32 FrameCount)
	{
		for (int32 Frame = 0; Frame < FrameCount; ++Frame)
		{
			System.Step(FrameSeconds);
		}
	}

	/** What the fatal error of a step that lasts no number of seconds above zero says. */
	constexpr std::string_view NoSecondsError = "a step lasts a number of seconds above zero";

	/** What the fatal error of a step of more sub-steps than an int32 counts says. */
	constexpr std::string_view TooManySubStepsError = "more sub-steps than can be counted";
}

TEST_SUITE("FChronoSystem")
{
	TEST_CASE("The ChronoPhysics descriptor is found beside the engine, and the plugin activates")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		const FScopedTestPlugins Plugins(FPluginManager::GetDefaultDirectory());

		const std::vector<FPluginDescriptor> Available = FPluginManager::GetAvailable();
		const auto Found = std::ranges::find_if(
			Available, [](const FPluginDescriptor& Descriptor) { return Descriptor.Name == "ChronoPhysics"; });
		REQUIRE(Found != Available.end());
		CHECK(Found->Version.ToString() == "1.0.0");
		CHECK(Found->Dependencies.empty());

		std::string Error;
		CHECK(FPluginManager::Activate({"ChronoPhysics"}, Error));
		CHECK(Error.empty());
		CHECK(FPluginManager::IsActive("ChronoPhysics"));
		CHECK(FPluginManager::IsLoaded("ChronoPhysics"));
		CHECK(CountProblems(LogCapture.GetMessages()) == 0);
	}

	TEST_CASE("A system collides with Chrono's Bullet collision system and falls at 9.81 m/s^2 down the Y axis")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoSystem System;
		const chrono::ChSystemNSC& Chrono = System.GetSystem();

		CHECK(std::dynamic_pointer_cast<chrono::ChCollisionSystemBullet>(Chrono.GetCollisionSystem()) != nullptr);
		CHECK(Chrono.GetGravitationalAcceleration().x() == 0.0);
		CHECK(Chrono.GetGravitationalAcceleration().y() == -9.81);
		CHECK(Chrono.GetGravitationalAcceleration().z() == 0.0);
	}

	TEST_CASE("A system steps on one thread with the PSOR solver and the linearized implicit Euler time stepper")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoSystem System;
		const chrono::ChSystemNSC& Chrono = System.GetSystem();

		CHECK(Chrono.GetNumThreadsChrono() == 1U);
		CHECK(Chrono.GetNumThreadsCollision() == 1U);
		CHECK(Chrono.GetNumThreadsEigen() == 1U);
		CHECK(Chrono.GetSolverType() == chrono::ChSolver::Type::PSOR);
		CHECK(Chrono.GetTimestepperType() == chrono::ChTimestepper::Type::EULER_IMPLICIT_LINEARIZED);
	}

	TEST_CASE("A system's solver goes over the contacts 50 times in every sub-step")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		FChronoSystem System;
		const std::shared_ptr<chrono::ChIterativeSolverVI> Solver =
			std::dynamic_pointer_cast<chrono::ChIterativeSolverVI>(System.GetSystem().GetSolver());

		REQUIRE(Solver != nullptr);
		CHECK(Solver->GetMaxIterations() == 50);
		// With a tolerance of 0, no sub-step ends its iterations early.
		CHECK(Solver->GetTolerance() == 0.0);
	}

	TEST_CASE("A system's contacts bounce from 0.15 m/s on, and none of its bodies falls asleep")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoSystem System;
		const chrono::ChSystemNSC& Chrono = System.GetSystem();

		const std::shared_ptr<chrono::ChContactContainerNSC> Contacts =
			std::dynamic_pointer_cast<chrono::ChContactContainerNSC>(Chrono.GetContactContainer());
		REQUIRE(Contacts != nullptr);
		CHECK(Contacts->GetMinBounceSpeed() == 0.15);
		CHECK_FALSE(Chrono.IsSleepingAllowed());
	}

	TEST_CASE("A body that has sunk into another is pushed out of it at 0.6 m/s, and no faster")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		FChronoSystem System;
		AddGround(System.GetSystem());
		// Sunk 0.2 metres into the box, which one sub-step would take it out of at 48 m/s.
		const double StartHeight = BallRadius - 0.2;
		const std::shared_ptr<chrono::ChBody> Ball = AddBall(System.GetSystem(), StartHeight);

		System.Step(FrameSeconds);

		// Chrono has no function that reads the speed back, so it is seen in what it does: the solver gives the ball
		// that speed up and out in each of the four sub-steps, whatever gravity does in them.
		const double RecoverySpeed = 0.6;
		CHECK(Ball->GetPosDt().y() == doctest::Approx(RecoverySpeed).epsilon(1.0e-3));
		CHECK(Ball->GetPos().y() - StartHeight == doctest::Approx(RecoverySpeed * FrameSeconds).epsilon(1.0e-3));
	}

	TEST_CASE("Stepping a system for a sixtieth of a second from its start takes four sub-steps and reaches that time")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		FChronoSystem System;

		System.Step(FrameSeconds);

		const chrono::ChSystemNSC& Chrono = System.GetSystem();
		CHECK(Chrono.GetNumSteps() == 4U);
		CHECK(Chrono.GetStep() == 1.0 / 240.0);
		// Four additions of a 240th of a second give a 60th exactly; after more, Chrono's time drifts by rounding.
		CHECK(Chrono.GetChTime() == FrameSeconds);
	}

	TEST_CASE("A step that is no whole number of sub-steps is taken in the next whole number of equal sub-steps")
	{
		const FScopedChronoPhysicsTest PhysicsTest;

		// 2.4 sub-steps of a 240th of a second.
		FChronoSystem System;
		System.Step(0.01);
		CHECK(System.GetSystem().GetNumSteps() == 3U);
		CHECK(System.GetSystem().GetStep() == 0.01 / 3.0);

		// Less than one.
		FChronoSystem ShortSystem;
		ShortSystem.Step(1.0e-9);
		CHECK(ShortSystem.GetSystem().GetNumSteps() == 1U);
		CHECK(ShortSystem.GetSystem().GetStep() == 1.0e-9);
	}

	TEST_CASE("Stepping for no time, for less or for what is not a number of seconds is a fatal error")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		FChronoSystem System;

		CHECK_THROWS_AS(System.Step(0.0), FFatalErrorException);
		CHECK(IsLastFatalError(LogCapture, NoSecondsError));
		CHECK_THROWS_AS(System.Step(-FrameSeconds), FFatalErrorException);
		CHECK(IsLastFatalError(LogCapture, NoSecondsError));
		CHECK_THROWS_AS(System.Step(std::numeric_limits<double>::quiet_NaN()), FFatalErrorException);
		CHECK(IsLastFatalError(LogCapture, NoSecondsError));
		// Infinitely many sub-steps would be too many to count too, but infinity is no number of seconds.
		CHECK_THROWS_AS(System.Step(std::numeric_limits<double>::infinity()), FFatalErrorException);
		CHECK(IsLastFatalError(LogCapture, NoSecondsError));

		CHECK(System.GetSystem().GetNumSteps() == 0U);
		CHECK(System.GetSystem().GetChTime() == 0.0);
	}

	TEST_CASE("A step calls its functions before and after each sub-step, with its index and how many there are")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		FChronoSystem System;
		const chrono::ChSystemNSC& Chrono = System.GetSystem();
		std::vector<std::string> Calls;
		const auto WriteDown = [&](std::string_view When)
		{
			return [&Calls, &Chrono, When](int32 SubStepIndex, int32 SubStepCount)
			{
				Calls.push_back(std::string(When) + " " + std::to_string(SubStepIndex) + " of " +
					std::to_string(SubStepCount) + " after " + std::to_string(Chrono.GetNumSteps()));
			};
		};

		// 2.4 sub-steps of a 240th of a second, taken in three.
		System.Step(0.01, WriteDown("Before"), WriteDown("After"));

		const std::vector<std::string> Expected = {"Before 0 of 3 after 0",
			"After 0 of 3 after 1",
			"Before 1 of 3 after 1",
			"After 1 of 3 after 2",
			"Before 2 of 3 after 2",
			"After 2 of 3 after 3"};
		CHECK(Calls == Expected);
	}

	TEST_CASE("A step with empty functions steps as one without, and a step that is a fatal error calls neither")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		FChronoSystem System;
		int32 CallCount = 0;
		const FChronoSystem::FSubStepFunction Count = [&CallCount](int32, int32)
		{
			++CallCount;
		};

		System.Step(FrameSeconds, FChronoSystem::FSubStepFunction(), Count);
		System.Step(FrameSeconds, Count, FChronoSystem::FSubStepFunction());
		CHECK(CallCount == 2 * SubStepsPerFrame);
		CHECK(System.GetSystem().GetNumSteps() == 2U * SubStepsPerFrame);

		CHECK_THROWS_AS(System.Step(0.0, Count, Count), FFatalErrorException);
		CHECK(IsLastFatalError(LogCapture, NoSecondsError));
		CHECK_THROWS_AS(System.Step(std::numeric_limits<double>::max(), Count, Count), FFatalErrorException);
		CHECK(IsLastFatalError(LogCapture, TooManySubStepsError));
		CHECK(CallCount == 2 * SubStepsPerFrame);
	}

	TEST_CASE("Stepping for longer than an int32 of sub-steps is a fatal error")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedLogCapture LogCapture;
		FChronoSystem System;

		// One sub-step more than an int32 counts.
		const double TooManySubSteps = static_cast<double>(std::numeric_limits<int32>::max()) + 1.0;
		CHECK_THROWS_AS(System.Step(TooManySubSteps / FChronoSystem::SubStepsPerSecond), FFatalErrorException);
		CHECK(IsLastFatalError(LogCapture, TooManySubStepsError));
		// So many seconds that their sub-steps are no finite number.
		CHECK_THROWS_AS(System.Step(std::numeric_limits<double>::max()), FFatalErrorException);
		CHECK(IsLastFatalError(LogCapture, TooManySubStepsError));

		CHECK(System.GetSystem().GetNumSteps() == 0U);
		CHECK(System.GetSystem().GetChTime() == 0.0);
	}

	TEST_CASE("A body let go from rest falls in a sixtieth of a second as far as four sub-steps of gravity take it")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		FChronoSystem System;
		const double StartHeight = 2.0;
		const std::shared_ptr<chrono::ChBody> Ball = AddBall(System.GetSystem(), StartHeight);

		System.Step(FrameSeconds);

		// The linearized implicit Euler time stepper gives each sub-step its velocity first and then moves by it, so
		// after n sub-steps of length h a body has fallen g h^2 (1 + 2 + ... + n): 10 g h^2 after four.
		const double ExpectedFall = 10.0 * 9.81 * SubStepSeconds * SubStepSeconds;
		CHECK(std::abs((StartHeight - Ball->GetPos().y()) - ExpectedFall) < 1.0e-6);
		CHECK(std::abs(Ball->GetPosDt().y() + 4.0 * 9.81 * SubStepSeconds) < 1.0e-6);
		CHECK(Ball->GetPos().x() == 0.0);
		CHECK(Ball->GetPos().z() == 0.0);
	}

	TEST_CASE("Making, stepping and destroying ten systems, each with a ball on a box, leaves no memory behind")
	{
		// What this test checks is the report of leaked memory at the end of the run, which fails the run: Chrono
		// 10.0.0's own Bullet collision system leaves a block behind for every system (D-124).
		const FScopedChronoPhysicsTest PhysicsTest;
		for (int32 SystemIndex = 0; SystemIndex < 10; ++SystemIndex)
		{
			FChronoSystem System;
			AddGround(System.GetSystem());
			const std::shared_ptr<chrono::ChBody> Ball = AddBall(System.GetSystem(), 1.0);

			StepFrames(System, 60);

			CHECK(std::abs(Ball->GetPos().y() - BallRadius) < 1.0e-3);
			CHECK(System.GetSystem().GetNumContacts() > 0U);
		}
	}

	TEST_CASE("A body added after the first step collides once the collision system is told of it")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		FChronoSystem System;
		AddGround(System.GetSystem());
		System.Step(FrameSeconds);

		// The collision system is told of the bodies once, at the first step, and AddBody tells it nothing after
		// (D-124).
		const std::shared_ptr<chrono::ChBody> Ball = AddBall(System.GetSystem(), 1.0);
		System.GetSystem().GetCollisionSystem()->BindItem(Ball);
		StepFrames(System, 60);

		CHECK(std::abs(Ball->GetPos().y() - BallRadius) < 1.0e-3);
		CHECK(System.GetSystem().GetNumContacts() > 0U);
	}
}
