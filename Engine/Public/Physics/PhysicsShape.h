#pragma once

#include "CoreMinimal.h"

#include "Math/Vector.h"
#include "Physics/PhysicsShapeKind.h"

#include <vector>

/**
 * One shape of a rigid body, as a physics plugin is given it (IPhysicsScene::AddBody): plain data, which the plugin
 * turns into a shape of its library. It is what one collider of the body's entity makes of itself at the entity's
 * scale (WColliderComponent::MakeShape).
 *
 * A shape lies in the space of its body, whose origin and axes are its entity's place and rotation in the world,
 * without the entity's scale: that is in the sizes already. A shape is not turned against its body: the edges of a
 * box and the axis of a capsule lie along the body's axes. Every size of a box, a ball or a capsule is above zero
 * and finite. Lengths are metres.
 */
struct FPhysicsShape
{
	/** Which of the sizes below the shape has. */
	EPhysicsShapeKind Kind = EPhysicsShapeKind::Box;

	/** Where the shape is in the space of its body: the middle of a box, a ball or a capsule, the origin of a mesh. */
	FVector3f Offset = FVector3f(0.0f);

	/** A box: half its size along each axis of the body. */
	FVector3f HalfExtents = FVector3f(0.0f);

	/** A ball or a capsule: its radius. */
	float Radius = 0.0f;

	/** A capsule: the length of its straight part, along the body's Y axis, without the two half balls. */
	float Height = 0.0f;

	/** A mesh: the corners of its triangles, measured from Offset along the body's axes. */
	std::vector<FVector3f> Vertices;

	/**
	 * A mesh: every three indices name the corners of one triangle, counter-clockwise as seen from its front. There is
	 * at least one triangle, every index names a corner, and every triangle has an area: its three corners are
	 * different and, as far as double precision tells, not in one line.
	 */
	std::vector<uint32> Indices;

	/** How much the surface holds what slides on it: 0 for none, and more the rougher it is. Not below zero. */
	float Friction = 0.0f;

	/**
	 * How much of its speed a body keeps, bouncing off the surface: 0 for none, 1 for all of it. From 0 to 1. Where
	 * two shapes meet, a plugin combines the two as its library does.
	 */
	float Restitution = 0.0f;

	/**
	 * True for a trigger: a region that bodies go through without colliding, which only says what touches it. A
	 * trigger has no mass (FPhysicsMassProperties).
	 */
	bool bIsTrigger = false;

	bool operator==(const FPhysicsShape& Other) const = default;
};
