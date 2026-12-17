#pragma once

#include "CoreMinimal.h"

#include "Math/Vector.h"
#include "Object/ObjectMacros.h"
#include "Physics/PhysicsShape.h"
#include "Scene/Component.h"

#include <optional>
#include <string>

/**
 * A shape of the rigid body of its entity (WRigidBodyComponent), what the body collides with: a box, a ball, a
 * capsule or a mesh, one subclass for each (D-122). Several colliders on one entity make one body of several shapes.
 * The surface of every kind has the friction and restitution of its collider, and a collider that is a trigger is a
 * region that bodies go through, which says only what touches it.
 *
 * The class is abstract: an entity is given one of its subclasses. Outside a game a collider does nothing: it is
 * saved, copied and shown like any other component.
 */
WCLASS()
class ENGINE_API WColliderComponent : public WComponent
{
	WW_DECLARE_CLASS(WColliderComponent, WComponent)

public:
	/**
	 * How much the surface holds what slides on it: 0 for ice, about 0.5 for wood on wood, and more the rougher it
	 * is. Finite: a value below zero is taken as zero.
	 */
	WPROPERTY(BlueprintReadOnly, Category = "Physics")
	float Friction = 0.5f;

	/**
	 * How much of its speed a body keeps, bouncing off the surface: 0 for none, 1 for all of it. Finite: a value below
	 * 0 is taken as 0, and one above 1 as 1.
	 */
	WPROPERTY(BlueprintReadOnly, Category = "Physics")
	float Restitution = 0.0f;

	/** Whether the collider is a trigger: a region that bodies go through without colliding, and that has no mass. */
	WPROPERTY(BlueprintReadOnly, Category = "Physics")
	bool bIsTrigger = false;

	/** Where the middle of the shape is, measured from the entity's origin along its axes, before its scale. */
	WPROPERTY(BlueprintReadOnly, Category = "Physics")
	FVector3f Offset = FVector3f(0.0f);

	/**
	 * Makes the shape that the collider gives a body whose entity has a scale, in the space of the body
	 * (FPhysicsShape): with the entity's place and rotation, without its scale, which is in the shape's sizes.
	 *
	 * The scale stretches the offset, sign and all, so that a shape sits where the entity's mesh is drawn, mirrored
	 * or not. How it sizes the shape is the subclass's: a box by each axis, a ball by the largest axis, a capsule by
	 * the larger of X and Z and by Y, a mesh by all three, mirroring it where the entity mirrors it. The shape has the
	 * friction and the restitution of the collider, taken into what they can be as those properties say.
	 *
	 * The shape of a mesh collider is a copy of the corners and the triangles of its mesh: make a shape for a body
	 * that is being made, not to see whether a collider has changed.
	 *
	 * @param Scale The world scale of the entity.
	 * @param OutProblem Receives why the collider makes no shape, if it makes none, in words that follow "the
	 * collider is left out:", such as "its radius at the scale of its entity is 0, and has to be finite and above
	 * zero".
	 * @return The shape, or nothing if the scale or a value of the collider is not finite, the shape would have a
	 * size that is not finite and above zero, or a mesh collider has no mesh with triangles.
	 */
	std::optional<FPhysicsShape> MakeShape(const FVector3f& Scale, std::string& OutProblem) const;

protected:
	/** Returns true if a number can be a size of a shape: finite and above zero. */
	static bool IsShapeSize(float Value);

	/**
	 * Gives a shape the kind and the sizes of the collider at an entity's scale, which is finite, and leaves the rest
	 * of it as it is.
	 *
	 * @param Scale The world scale of the entity.
	 * @param OutShape Receives the kind and the sizes.
	 * @param OutProblem Receives why there is no such shape, in words as MakeShape says, if there is none.
	 * @return False if the collider has no such shape, as when a size would not be finite and above zero.
	 */
	virtual bool SizeShape(const FVector3f& Scale, FPhysicsShape& OutShape, std::string& OutProblem) const = 0;
};
