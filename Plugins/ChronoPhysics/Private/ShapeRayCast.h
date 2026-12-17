#pragma once

#include "CoreMinimal.h"

#include "Math/Vector.h"

#include <optional>

struct FPhysicsShape;

/**
 * Where a ray meets a shape of a physics body, worked out in double precision in the space of the body, for the ray
 * casts of FChronoPhysicsScene (D-126).
 *
 * The shapes are met where they are, not where Chrono's collision system last saw them, which is at the start of the
 * last sub-step of a step, and with their own surfaces, not those grown by the collision envelope: a box with its
 * sharp edges, a ball, a capsule along the Y axis of its body, and each triangle of a mesh. A ray meets a box, a
 * ball or a capsule only where it goes into it: one that begins inside such a shape does not meet that shape, so that
 * a ray cast from inside a body finds what is around it. A triangle has no inside and is met from either side, as it
 * collides on both.
 */
class FShapeRayCast
{
public:
	/**
	 * Returns how far along a ray it first meets a shape, if it does within a distance.
	 *
	 * @param Shape The shape, in the space of its body, with sizes as IPhysicsScene::AddBody takes them.
	 * @param Origin Where the ray begins, in the space of the body.
	 * @param Direction Which way it goes, in the space of the body. Of unit length.
	 * @param MaxDistance How far along the ray to look. Not below zero.
	 * @param OutNormal Receives, where the ray meets the shape, which way the shape's surface faces there, of unit
	 * length and in the space of the body: towards where the ray comes from. Left as it was otherwise.
	 * @return The distance from Origin to where the ray meets the shape, from 0 to MaxDistance, or nothing.
	 */
	static std::optional<double> Intersect(const FPhysicsShape& Shape,
		const FVector& Origin,
		const FVector& Direction,
		double MaxDistance,
		FVector& OutNormal);
};
