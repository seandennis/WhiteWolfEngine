#pragma once

#include "CoreMinimal.h"

#include "Math/Vector.h"
#include "Object/ObjectMacros.h"
#include "Object/ObjectPtr.h"
#include "Physics/ColliderComponent.h"

#include <string>

class WStaticMesh;
struct FPhysicsShape;

/**
 * The surface of a mesh, which the rigid body of its entity collides with, for a shape that no box, ball or capsule
 * fits, such as the ground of a level. It has no inside, so it shapes only a body that does not move or that its
 * entity moves (EBodyMotion::Static and Kinematic): a moving body needs a shape with an inside to be pushed around.
 * As a trigger, too, it is a surface: a body wholly inside a closed mesh touches none of its triangles. The entity's
 * scale stretches and mirrors it as it stretches and mirrors the mesh that a WStaticMeshComponent draws, so that what
 * collides is what is seen. A triangle without an area, which names a corner twice or has its corners in one line at
 * the scale, has no surface and is left out.
 */
WCLASS()
class ENGINE_API WMeshColliderComponent : public WColliderComponent
{
	WW_DECLARE_CLASS(WMeshColliderComponent, WColliderComponent)

public:
	/** The mesh whose triangles are the surface. The collider makes no shape while this is null or has no geometry. */
	WPROPERTY(BlueprintReadOnly, Category = "Physics")
	TObjectPtr<WStaticMesh> Mesh;

protected:
	bool SizeShape(const FVector3f& Scale, FPhysicsShape& OutShape, std::string& OutProblem) const override;
};
