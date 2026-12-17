#pragma once

#include "CoreMinimal.h"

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
 * gravity of 9.81 m/s^2 down the Y axis, runs on the thread that steps it, solves its contacts with the PSOR solver
 * in 50 iterations (D-125), integrates with the time stepper EULER_IMPLICIT_LINEARIZED, lets a contact bounce from
 * 0.15 m/s on, recovers from penetration at 0.6 m/s at most and lets no body sleep. Chrono is built without OpenMP and
 * SIMD, so nothing on its path starts a thread.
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

private:
	std::unique_ptr<chrono::ChSystemNSC> System;
};
