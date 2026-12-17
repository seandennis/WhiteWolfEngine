#pragma once

#include "CoreMinimal.h"

#include "Math/Vector.h"

/** Where a ray meets a shape of a rigid body first, as a physics plugin says it (IPhysicsScene::RayCast). */
struct FPhysicsRayHit
{
	/** The body whose shape the ray meets, as IPhysicsScene::AddBody named it. */
	int64 Body = 0;

	/** Where the ray meets the shape, measured from the physics origin (IPhysicsScene). */
	FVector Point = FVector(0.0);

	/** Which way the surface faces there, of unit length, along the world's axes: towards where the ray comes from. */
	FVector3f Normal = FVector3f(0.0f, 1.0f, 0.0f);

	/** How far along the ray the point is from where the ray begins, in metres. */
	double Distance = 0.0;

	bool operator==(const FPhysicsRayHit& Other) const = default;
};
