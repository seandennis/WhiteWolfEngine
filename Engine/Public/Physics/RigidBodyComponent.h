#pragma once

#include "CoreMinimal.h"

#include "Object/ObjectMacros.h"
#include "Physics/BodyMotion.h"
#include "Scene/Component.h"

/**
 * Makes its entity a rigid body, which the physics of a game moves as Motion says (D-122): a body that never moves,
 * one that falls, collides and is pushed, or one that follows its entity. The colliders of the same entity
 * (WColliderComponent) are the shape of the body, and Mass is spread over them by their volume
 * (FPhysicsMassProperties).
 *
 * The physics comes from a plugin (WPhysicsBackend). Outside a game the component does nothing: it is saved, copied
 * and shown like any other.
 */
WCLASS()
class ENGINE_API WRigidBodyComponent : public WComponent
{
	WW_DECLARE_CLASS(WRigidBodyComponent, WComponent)

public:
	/** Whether the body never moves, is moved by the physics or follows its entity. */
	WPROPERTY(BlueprintReadWrite, Category = "Physics")
	EBodyMotion Motion = EBodyMotion::Dynamic;

	/**
	 * How heavy the body is, in kilograms, above zero: forces and collisions move a heavy dynamic body less than a
	 * light one. A static body has no use for it, and a kinematic body follows its entity whatever it weighs, though a
	 * plugin may give its library the mass to drive such a body with.
	 */
	WPROPERTY(BlueprintReadWrite, Category = "Physics")
	float Mass = 1.0f;
};
