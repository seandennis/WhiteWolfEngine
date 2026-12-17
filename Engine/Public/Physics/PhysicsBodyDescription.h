#pragma once

#include "CoreMinimal.h"

#include "Math/Quat.h"
#include "Math/Vector.h"
#include "Physics/BodyMotion.h"
#include "Physics/PhysicsMassProperties.h"
#include "Physics/PhysicsShape.h"

#include <vector>

/**
 * Everything a physics plugin is told of a rigid body when it is made (IPhysicsScene::AddBody): plain data, made of
 * the rigid body and the colliders of an entity.
 */
struct FPhysicsBodyDescription
{
	/** Whether the body never moves, is moved by the physics or follows a target that it is given. */
	EBodyMotion Motion = EBodyMotion::Dynamic;

	/**
	 * Where the origin of the body is, measured from the physics origin (IPhysicsScene): its entity's place in the
	 * world.
	 */
	FVector Location = FVector(0.0);

	/** How the body is turned in the world: its entity's rotation. Of unit length. */
	FQuat Rotation = FQuat(1.0f, 0.0f, 0.0f, 0.0f);

	/**
	 * How the mass of the body is spread over it, which every body is given. A dynamic body moves by it, a static body
	 * has no use for it, and a plugin may give it to its library for a kinematic body, where the library needs a mass
	 * to drive such a body along its path.
	 */
	FPhysicsMassProperties MassProperties;

	/**
	 * The shapes of the body, in its space: what it collides with, and what touches its triggers. A body without a
	 * shape collides with nothing. A dynamic body has no mesh: a surface without an inside cannot be pushed around.
	 */
	std::vector<FPhysicsShape> Shapes;

	bool operator==(const FPhysicsBodyDescription& Other) const = default;
};
