#pragma once

#include "CoreMinimal.h"

#include "Math/Vector.h"

/**
 * A point where two rigid bodies touched during a step, as a physics plugin reports it (IPhysicsScene::Step). Two
 * bodies that touched at several points may be reported once for each.
 */
struct FPhysicsContact
{
	/** One of the two bodies, as IPhysicsScene::AddBody named it. */
	int64 FirstBody = 0;

	/** The other body, never the same as the first. */
	int64 SecondBody = 0;

	/** Where the two touched, measured from the physics origin (IPhysicsScene). */
	FVector Point = FVector(0.0);

	/** The direction in which the second body pushes the first there, of unit length, along the world's axes. */
	FVector3f Normal = FVector3f(0.0f, 1.0f, 0.0f);

	/**
	 * True if a trigger is one of the two shapes that touched there (FPhysicsShape::bIsTrigger). Such a contact pushes
	 * nothing: it only says that something is in a trigger.
	 */
	bool bInvolvesTrigger = false;

	bool operator==(const FPhysicsContact& Other) const = default;
};
