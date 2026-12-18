#pragma once

#include "CoreMinimal.h"

/**
 * How much work the collision system of an FChronoSystem has done, for the tests that measure what bodies cost it, as
 * FUiStatistics is for the editor's: what a clock would show only on one machine, counted. A test reads it before and
 * after what it measures.
 */
struct FChronoCollisionStatistics
{
	/**
	 * How many shapes of Bullet the collision system has looked at, since it was made, to find what the near callback
	 * asks of a body: whether it has a box that is held on a mesh, and whether it has a triangle of a mesh. Each body
	 * is looked at once, when the collision system is given it, so stepping adds nothing to it.
	 */
	int64 JudgedShapeCount = 0;

	/** How many pairs of bodies Bullet's broadphase gave the narrowphase in the last sub-step. */
	int32 NarrowphasePairCount = 0;

	/** How many of those pairs were of a body with a box that is held on a mesh and a body with a triangle of one. */
	int32 HeldBoxPairCount = 0;
};
