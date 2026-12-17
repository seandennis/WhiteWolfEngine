#include "ChronoSystem.h"

#include <chrono/collision/bullet/ChCollisionSystemBullet.h>
#include <chrono/core/ChTypes.h>
#include <chrono/core/ChVector3.h>
#include <chrono/physics/ChSystemNSC.h>
#include <chrono/solver/ChSolverPSOR.h>
#include <chrono/timestepper/ChTimestepper.h>

#include <cmath>
#include <limits>
#include <memory>

namespace
{
	/** Gravity, in m/s^2, down the world's Y axis. */
	constexpr double GravityAcceleration = 9.81;

	/** The speed of approach below which a contact does not bounce, as Chrono's documentation suggests, in m/s. */
	constexpr double MinBounceSpeed = 0.15;

	/** The fastest that the solver pushes bodies apart that have sunk into each other, Chrono's default, in m/s. */
	constexpr double MaxPenetrationRecoverySpeed = 0.6;

	/**
	 * How many times the solver goes over the contacts in each sub-step, all of them in every sub-step, as its
	 * tolerance is 0. Chrono's default, which measuring found to be where a stack of boxes stops resting better
	 * (D-125): fewer let it sink and slide further, more cost time and made it rest no better.
	 */
	constexpr int32 SolverIterations = 50;

	/**
	 * Chrono's Bullet collision system, which deletes what that of Chrono 10.0.0 leaves behind.
	 *
	 * ChCollisionSystemBullet's constructor makes the algorithm of segment against segment with new and its destructor
	 * does not delete it (Chrono's ChCollisionSystemBullet.cpp, lines 92 and 111 to 129), so every system would leave a
	 * block of 16 bytes behind, which the leak report of a Debug build finds (D-018). The member is protected, which is
	 * what Chrono offers a subclass. It is set to null after it is deleted, so that a Chrono whose destructor deletes
	 * it too deletes nothing more. What makes this right is the pinned Chrono, which nothing else deletes it in: an
	 * update of Chrono reads those lines again (D-124).
	 */
	class FBulletCollisionSystem final : public chrono::ChCollisionSystemBullet
	{
	public:
		~FBulletCollisionSystem() override
		{
			delete m_collision_seg_seg;
			m_collision_seg_seg = nullptr;
		}
	};
}

FChronoSystem::FChronoSystem()
	: System(std::make_unique<chrono::ChSystemNSC>())
{
	// A system has no collision system until it is given one, and without one nothing collides.
	System->SetCollisionSystem(chrono_types::make_shared<FBulletCollisionSystem>());
	System->SetGravitationalAcceleration(chrono::ChVector3d(0.0, -GravityAcceleration, 0.0));
	// Chrono's defaults; with OpenMP compiled out, the numbers for collision and Eigen reach functions that do nothing.
	System->SetNumThreads(1, 1, 1);
	// Set as an object, never with the deprecated SetSolverType, which writes to standard output when it is misused.
	const std::shared_ptr<chrono::ChSolverPSOR> Solver = chrono_types::make_shared<chrono::ChSolverPSOR>();
	// Set, not left to Chrono's default, so that an update of Chrono changes it only where the plugin says so.
	Solver->SetMaxIterations(SolverIterations);
	System->SetSolver(Solver);
	System->SetTimestepperType(chrono::ChTimestepper::Type::EULER_IMPLICIT_LINEARIZED);
	// Chrono never sets this, and its contact container leaves it uninitialized.
	System->SetMinBounceSpeed(MinBounceSpeed);
	System->SetMaxPenetrationRecoverySpeed(MaxPenetrationRecoverySpeed);
	// Moving a body neither wakes it nor resets its timer, so a body could fall asleep in mid-air.
	System->SetSleepingAllowed(false);
}

FChronoSystem::~FChronoSystem() = default;

chrono::ChSystemNSC& FChronoSystem::GetSystem()
{
	return *System;
}

const chrono::ChSystemNSC& FChronoSystem::GetSystem() const
{
	return *System;
}

void FChronoSystem::Step(double Seconds)
{
	Step(Seconds, FSubStepFunction(), FSubStepFunction());
}

void FChronoSystem::Step(double Seconds, const FSubStepFunction& BeforeSubStep, const FSubStepFunction& AfterSubStep)
{
	WW_CHECKF(std::isfinite(Seconds) && Seconds > 0.0,
		"A Chrono system cannot be stepped for {} seconds: a step lasts a number of seconds above zero",
		Seconds);
	const double SubStepCount = std::ceil(Seconds * SubStepsPerSecond);
	WW_CHECKF(SubStepCount <= static_cast<double>(std::numeric_limits<int32>::max()),
		"A Chrono system cannot be stepped for {} seconds: that is more sub-steps than can be counted",
		Seconds);

	const int32 Count = static_cast<int32>(SubStepCount);
	const double SubStepSeconds = Seconds / SubStepCount;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		if (BeforeSubStep)
		{
			BeforeSubStep(Index, Count);
		}
		// Always 1: a step of the dynamics cannot fail.
		System->DoStepDynamics(SubStepSeconds);
		if (AfterSubStep)
		{
			AfterSubStep(Index, Count);
		}
	}
}
