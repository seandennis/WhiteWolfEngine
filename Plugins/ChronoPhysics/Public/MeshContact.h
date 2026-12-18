#pragma once

#include "CoreMinimal.h"

#include "Math/Vector.h"

/** A contact of a mesh with a body as FMeshContactChoice weighs it: plain numbers, in the world. */
struct FMeshContact
{
	/** Where the two shapes touch, between the points of the contact on each. */
	FVector Point = FVector(0.0);

	/** The normal of the contact, of unit length, the same way for every contact of the two. */
	FVector Normal = FVector(0.0, 1.0, 0.0);

	/** How far apart the two shapes are along the normal, below zero where they overlap. */
	double Distance = 0.0;
};
