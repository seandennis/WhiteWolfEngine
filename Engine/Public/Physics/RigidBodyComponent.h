#pragma once

#include "CoreMinimal.h"

#include "Math/Vector.h"
#include "Object/ObjectMacros.h"
#include "Physics/BodyMotion.h"
#include "Scene/Component.h"
#include "Scene/EndPlayReason.h"

#include <optional>

/**
 * Makes its entity a rigid body, which the physics of a game moves as Motion says (D-122): a body that never moves,
 * one that falls, collides and is pushed, or one that follows its entity. The colliders of the same entity
 * (WColliderComponent) are the shape of the body, and Mass is spread over them by their volume
 * (FPhysicsMassProperties).
 *
 * The physics comes from a plugin (WPhysicsBackend). In a game, the body is made in the first step of the physics
 * after the component begins play, from Motion, Mass, the colliders and the entity's scale as they are then; what
 * changes in them after that does not reach the body, and is warned about once. The functions that push the body and
 * set its velocities can be called before the body exists, in BeginPlay or before the game begins: the impulses and
 * velocities that they are given are kept until a step has a body to give them to, also for an entity that is placed
 * only steps later, while a force lasts the next step only, whether or not that step has a body for it. What is left of
 * them is forgotten when the game ends. Outside a game nothing moves the entity: the component is saved, copied and
 * shown like any other, and its velocities are not saved.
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

	/**
	 * Pushes the body at its centre of mass during the next step of the physics, and only during that step: a force
	 * that lasts is given in every frame. Forces given before one step add up. Only a dynamic body is moved by it.
	 *
	 * @param Force The force along the world's axes, in newtons. One that is not finite, or that makes the forces of
	 * the next step add up to what is not finite, is refused with a warning.
	 */
	WFUNCTION(BlueprintCallable, Category = "Physics")
	void AddForce(const FVector3f& Force);

	/**
	 * Gives the body a blow at its centre of mass in the next step of the physics, which changes its velocity by the
	 * impulse divided by its mass. Impulses given before one step add up. Only a dynamic body is moved by it.
	 *
	 * @param Impulse The impulse along the world's axes, in newton seconds. One that is not finite, or that makes the
	 * impulses of the next step add up to what is not finite, is refused with a warning.
	 */
	WFUNCTION(BlueprintCallable, Category = "Physics")
	void AddImpulse(const FVector3f& Impulse);

	/**
	 * Sets how fast the centre of mass of the body moves, from the next step of the physics on, in place of the
	 * velocity that it has and of the impulses given since the last step. Impulses given after it are added to it.
	 * Only a dynamic body is moved by it.
	 *
	 * @param Velocity The velocity along the world's axes, in metres per second. One that is not finite is refused with
	 * a warning.
	 */
	WFUNCTION(BlueprintCallable, Category = "Physics")
	void SetLinearVelocity(const FVector3f& Velocity);

	/**
	 * Returns how fast the centre of mass of the body moves, along the world's axes, in metres per second: what was
	 * set last with SetLinearVelocity, until the next step of the physics, and after a step what the physics says. So
	 * it is what was set, or zero, where the game has no body for the component, and an impulse shows in it only after
	 * the step that it reached.
	 */
	WFUNCTION(BlueprintPure, Category = "Physics")
	FVector3f GetLinearVelocity() const;

	/**
	 * Sets how fast the body turns about its centre of mass, from the next step of the physics on, in radians per
	 * second (FPhysicsBodyState). Only a dynamic body is turned by it.
	 *
	 * @param Velocity The angular velocity along the world's axes. One that is not finite is refused with a warning.
	 */
	WFUNCTION(BlueprintCallable, Category = "Physics")
	void SetAngularVelocity(const FVector3f& Velocity);

	/**
	 * Returns how fast the body turns about its centre of mass, along the world's axes, in radians per second, as
	 * GetLinearVelocity returns how fast it moves: what was set last until the next step, and after it what the physics
	 * says.
	 */
	WFUNCTION(BlueprintPure, Category = "Physics")
	FVector3f GetAngularVelocity() const;

protected:
	/** Takes the body out of the physics of the game, and forgets what the component was given for it. */
	void EndPlay(EEndPlayReason Reason) override;

private:
	friend class FPhysicsWorld;

	/**
	 * Returns true if a vector given to one of the functions is finite, and warns that the function does nothing with
	 * it otherwise.
	 *
	 * @param FunctionName The function, for the warning.
	 */
	bool IsUsable(const char* FunctionName, const FVector3f& Vector) const;

	/**
	 * Adds a force or an impulse to the sum of those given before the next step, if it is finite and the sum stays
	 * finite, and warns that the function does nothing with it otherwise: a physics plugin takes what is not finite
	 * for a mistake of the code that gave it.
	 *
	 * @param FunctionName The function, for the warning.
	 * @param What What the sum is, as the warning names it: "force" or "impulse".
	 * @param Push What the function was given.
	 * @param InOutSum The sum that it is added to.
	 */
	void AddPush(const char* FunctionName, const char* What, const FVector3f& Push, FVector3f& InOutSum);

	/** The forces given since the last step of the physics, added up. */
	FVector3f PendingForce = FVector3f(0.0f);

	/** The impulses given since the last step of the physics, or since the linear velocity was set, added up. */
	FVector3f PendingImpulse = FVector3f(0.0f);

	/** The linear velocity that was set and that no body has been given yet. */
	std::optional<FVector3f> PendingLinearVelocity;

	/** The angular velocity that was set and that no body has been given yet. */
	std::optional<FVector3f> PendingAngularVelocity;

	/** What GetLinearVelocity returns. */
	FVector3f LinearVelocity = FVector3f(0.0f);

	/** What GetAngularVelocity returns. */
	FVector3f AngularVelocity = FVector3f(0.0f);
};
