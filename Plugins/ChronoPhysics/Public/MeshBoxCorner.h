#pragma once

#include "CoreMinimal.h"

#include "Math/Vector.h"

/**
 * A corner of a box over a triangle of a mesh, as FMeshBoxCorners finds it: plain numbers, in the space that the
 * triangle's corners were given in.
 */
struct FMeshBoxCorner
{
	/** The point of the box as Bullet rounds it that is nearest the triangle's plane at the corner. */
	FVector Point = FVector(0.0);

	/** The point of the triangle's plane under Point, which is over the triangle. */
	FVector Foot = FVector(0.0);

	/** How far Point is in front of the plane on the side that the box is on, below zero behind it. */
	double Distance = 0.0;
};
