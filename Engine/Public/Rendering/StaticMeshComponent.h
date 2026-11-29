#pragma once

#include "CoreMinimal.h"

#include "Math/Box.h"
#include "Math/Vector.h"
#include "Object/ObjectMacros.h"
#include "Object/ObjectPtr.h"
#include "Scene/Component.h"

#include <optional>

class WMaterial;
class WStaticMesh;
struct FRay;

/**
 * Makes its entity visible: the renderer draws the component's mesh at the entity's place in the world, with the
 * entity's rotation and scale.
 */
WCLASS()
class ENGINE_API WStaticMeshComponent : public WComponent
{
	WW_DECLARE_CLASS(WStaticMeshComponent, WComponent)

public:
	/** The shape to draw. Nothing is drawn while this is null or the mesh has no geometry. */
	WPROPERTY(BlueprintReadWrite, Category = "Rendering")
	TObjectPtr<WStaticMesh> Mesh;

	/** What the surface of the mesh looks like. While this is null the mesh is drawn plain white. */
	WPROPERTY(BlueprintReadWrite, Category = "Rendering")
	TObjectPtr<WMaterial> Material;

	/** Whether the mesh casts a shadow in the light of directional lights. An invisible mesh casts none. */
	WPROPERTY(BlueprintReadWrite, Category = "Rendering")
	bool bCastShadows = true;

	/** Whether the mesh is drawn at all. */
	WPROPERTY(BlueprintReadWrite, Category = "Rendering")
	bool bVisible = true;

	/**
	 * Returns the room that the mesh takes up in the world, where the entity puts it: the smallest box along the
	 * world's axes that contains the box of the mesh (WStaticMesh::GetBounds), which for a mesh that is turned is
	 * somewhat more than the mesh itself. Empty while the component has no mesh with geometry or no entity.
	 */
	FBox GetWorldBounds() const;

	/**
	 * Returns how far along a ray in the world it first meets the mesh where the entity puts it, in metres. What
	 * is met is what is drawn: the fronts of the triangles of a mesh that is visible (WStaticMesh::IntersectRay).
	 *
	 * @param OutNormal If not null, receives which way the surface that the ray meets faces there, in the world and
	 * of unit length, as the entity turns, stretches and mirrors it (FTransform::TransformNormal): towards where the
	 * ray comes from. Unchanged if the ray meets nothing.
	 * @return The distance from where the ray begins, or nothing if the ray misses the mesh, the component is not
	 * visible or has no mesh or no entity, or the entity's scale is zero along an axis.
	 */
	std::optional<double> IntersectRay(const FRay& Ray, FVector3f* OutNormal = nullptr) const;
};
