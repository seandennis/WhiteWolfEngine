#pragma once

#include "CoreMinimal.h"

#include "Math/Vector.h"

class WStaticMeshComponent;

/** What a ray through a scene meets first; see FSceneRayCast. */
struct FSceneRayHit
{
	/**
	 * The component whose mesh the ray meets. Its entity is the one that a person would say is there. Like every
	 * pointer to an object that nothing registers, it is for now and not for the next frame.
	 */
	const WStaticMeshComponent* Component = nullptr;

	/** How far along the ray that is, in metres from where the ray begins. */
	double Distance = 0.0;

	/**
	 * Which way the surface that the ray meets faces there, in the world and of unit length: towards where the ray
	 * comes from, as only the fronts of triangles are met (WStaticMeshComponent::IntersectRay).
	 */
	FVector3f Normal = FVector3f(0.0f, 1.0f, 0.0f);
};
