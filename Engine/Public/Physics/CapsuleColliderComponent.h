#pragma once

#include "CoreMinimal.h"

#include "Math/Vector.h"
#include "Object/ObjectMacros.h"
#include "Physics/ColliderComponent.h"

#include <string>

struct FPhysicsShape;

/**
 * A capsule that the rigid body of its entity collides with: a cylinder along the entity's Y axis, rounded off at both
 * ends by half a ball, as a standing figure is often shaped. A capsule stays round across its axis: the entity's scale
 * makes its radius as large as the larger size of the scale along X and Z makes it, and its height as the size of the
 * scale along Y makes it.
 */
WCLASS()
class ENGINE_API WCapsuleColliderComponent : public WColliderComponent
{
	WW_DECLARE_CLASS(WCapsuleColliderComponent, WColliderComponent)

public:
	/** The radius of the cylinder and of its two rounded ends before the entity's scale, in metres. Above zero. */
	WPROPERTY(BlueprintReadOnly, Category = "Physics")
	float Radius = 0.5f;

	/**
	 * The length of the straight part, the cylinder, before the entity's scale, in metres. Above zero. The whole
	 * capsule is longer by its two rounded ends: Height plus twice Radius.
	 */
	WPROPERTY(BlueprintReadOnly, Category = "Physics")
	float Height = 1.0f;

protected:
	bool SizeShape(const FVector3f& Scale, FPhysicsShape& OutShape, std::string& OutProblem) const override;
};
