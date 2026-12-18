#pragma once

#include "CoreMinimal.h"

#include "ChronoCollisionStatistics.h"

#include <functional>
#include <memory>

namespace chrono
{
	class ChSystemNSC;
}

/**
 * A Chrono system of rigid bodies with non-smooth contacts, set up in one place and the same way on every machine
 * (D-124).
 *
 * Chrono's own defaults are not relied on: the system collides with Chrono's Bullet collision system, falls with a
 * gravity of 9.81 m/s^2 down the Y axis, runs on the thread that steps it, solves its contacts with the
 * Barzilai-Borwein solver in at most 50 iterations, each island of bodies that touch on its own (D-125), integrates
 * with the time stepper EULER_IMPLICIT_LINEARIZED, lets a contact bounce from 0.15 m/s on, recovers from penetration at
 * 0.6 m/s at most and lets no body sleep. Chrono is built without OpenMP and SIMD, so nothing on its path starts a
 * thread.
 *
 * Chrono's system is reached with GetSystem, for whoever adds bodies to it and reads them back, which includes Chrono's
 * headers: this header includes none. A body that is added after the first step is not known to the collision system
 * until the collision system is told of it (ChCollisionSystem::BindItem).
 *
 * Create, step and destroy it on one thread.
 */
class FChronoSystem
{
public:
	/** How many sub-steps Step takes in a second: a frame of a sixtieth of a second is four. */
	static constexpr double SubStepsPerSecond = 240.0;

	/** Makes Chrono's system, set up as the class comment says, at the time 0. */
	CHRONOPHYSICS_API FChronoSystem();

	/** Destroys Chrono's system with every body in it. */
	CHRONOPHYSICS_API ~FChronoSystem();

	FChronoSystem(const FChronoSystem&) = delete;
	FChronoSystem& operator=(const FChronoSystem&) = delete;

	/** Returns Chrono's system. */
	CHRONOPHYSICS_API chrono::ChSystemNSC& GetSystem();

	/** Returns Chrono's system. */
	CHRONOPHYSICS_API const chrono::ChSystemNSC& GetSystem() const;

	/**
	 * What is done before or after a sub-step of a step: given the index of the sub-step, from 0, and how many
	 * sub-steps the step has.
	 */
	using FSubStepFunction = std::function<void(int32 SubStepIndex, int32 SubStepCount)>;

	/**
	 * Advances the system by a length of time, in ceil(Seconds * SubStepsPerSecond) sub-steps of equal length.
	 *
	 * Chrono adds the length of each sub-step to its time, so its time drifts from the sum of what was stepped by the
	 * rounding of those additions.
	 *
	 * A fatal error if Seconds is not a number of seconds above zero, or so many that the sub-steps cannot be counted
	 * in an int32.
	 *
	 * @param Seconds How long to advance the system for.
	 */
	CHRONOPHYSICS_API void Step(double Seconds);

	/**
	 * Advances the system as Step(Seconds) does, and calls a function before each sub-step and another after it, so
	 * that whoever steers bodies or reads contacts does so at every sub-step: Chrono finds the contacts of a sub-step
	 * at its start, from where the bodies are then, and solves them in it, so after a sub-step its contact container
	 * holds them with their forces. Neither function is called where Seconds is a fatal error.
	 *
	 * @param Seconds How long to advance the system for.
	 * @param BeforeSubStep Called before each sub-step; nothing is called where it is empty.
	 * @param AfterSubStep Called after each sub-step; nothing is called where it is empty.
	 */
	CHRONOPHYSICS_API void Step(
		double Seconds, const FSubStepFunction& BeforeSubStep, const FSubStepFunction& AfterSubStep);

	/** Returns how much work the collision system has done, for the tests that measure what bodies cost it. */
	CHRONOPHYSICS_API const FChronoCollisionStatistics& GetCollisionStatistics() const;

private:
	/** What the collision system counts, which outlives Chrono's system and its collision system. */
	FChronoCollisionStatistics CollisionStatistics;

	std::unique_ptr<chrono::ChSystemNSC> System;
};
