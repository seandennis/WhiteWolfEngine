#pragma once

#include "CoreMinimal.h"

#include "Math/Vector.h"
#include "Object/ObjectMacros.h"
#include "Physics/ColliderComponent.h"

#include <string>

struct FPhysicsShape;

/**
 * A ball that the rigid body of its entity collides with. A ball stays round: the entity's scale makes it as large as
 * the largest size of the scale along any axis makes it.
 */
WCLASS()
class ENGINE_API WSphereColliderComponent : public WColliderComponent
{
	WW_DECLARE_CLASS(WSphereColliderComponent, WColliderComponent)

public:
	/** The radius of the ball before the entity's scale, in metres. Above zero. */
	WPROPERTY(BlueprintReadOnly, Category = "Physics")
	float Radius = 0.5f;

protected:
	bool SizeShape(const FVector3f& Scale, FPhysicsShape& OutShape, std::string& OutProblem) const override;
};
