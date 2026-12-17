#pragma once

#include "CoreMinimal.h"

#include "Math/Vector.h"
#include "Object/ObjectMacros.h"
#include "Physics/ColliderComponent.h"

#include <string>

struct FPhysicsShape;

/**
 * A box that the rigid body of its entity collides with, its edges along the entity's axes. The entity's scale
 * stretches it along each axis, by the size of the scale on that axis: a box one metre wide on an entity of scale 2
 * along X is two metres wide.
 */
WCLASS()
class ENGINE_API WBoxColliderComponent : public WColliderComponent
{
	WW_DECLARE_CLASS(WBoxColliderComponent, WColliderComponent)

public:
	/** Half the size of the box along each axis of the entity, before its scale, in metres. Above zero. */
	WPROPERTY(BlueprintReadOnly, Category = "Physics")
	FVector3f HalfExtents = FVector3f(0.5f);

protected:
	bool SizeShape(const FVector3f& Scale, FPhysicsShape& OutShape, std::string& OutProblem) const override;
};
