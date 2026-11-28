#pragma once

#include "CoreMinimal.h"

#include "Math/Box.h"

class WEntity;

/** The room in the world that what entities show takes up: the box of their meshes. */
class FEntityMeshBounds
{
public:
	/**
	 * Adds to a box the room that the meshes of an entity, and of everything below it in the tree, take up in the
	 * world: the box of every static mesh component (WStaticMeshComponent::GetWorldBounds). An entity that shows no
	 * mesh adds nothing, and neither does a mesh without geometry.
	 */
	static void Add(const WEntity& Entity, FBox& Bounds);
};
