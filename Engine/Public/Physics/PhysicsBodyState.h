#pragma once

#include "CoreMinimal.h"

#include "Math/Quat.h"
#include "Math/Vector.h"

/** Where a rigid body is and how it moves, as a physics plugin says it (IPhysicsScene::GetBodyState). */
struct FPhysicsBodyState
{
	/** Where the origin of the body is, measured from the physics origin (IPhysicsScene). */
	FVector Location = FVector(0.0);

	/** How the body is turned in the world. Of unit length. */
	FQuat Rotation = FQuat(1.0f, 0.0f, 0.0f, 0.0f);

	/** How fast the centre of mass of the body moves, along the world's axes, in metres per second. */
	FVector3f LinearVelocity = FVector3f(0.0f);

	/**
	 * How fast the body turns about its centre of mass, in radians per second: about the axis that the vector points
	 * along, in the world, counter-clockwise as seen from where it points, as fast as it is long.
	 */
	FVector3f AngularVelocity = FVector3f(0.0f);

	bool operator==(const FPhysicsBodyState& Other) const = default;
};
