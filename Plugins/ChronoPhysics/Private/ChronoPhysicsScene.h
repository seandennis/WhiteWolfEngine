#pragma once

#include "CoreMinimal.h"

#include "ChronoSystem.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Physics/BodyMotion.h"
#include "Physics/PhysicsScene.h"

#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace chrono
{
	class ChBodyAuxRef;
}

struct FPhysicsShape;

/**
 * The physics of one game on Project Chrono (D-125): the bodies of the game in a Chrono system of their own
 * (FChronoSystem), which WChronoPhysicsBackend makes for each game.
 *
 * A static body never moves, and a dynamic body falls, collides and comes to rest, pushed by forces, impulses and
 * velocities, with the mass, centre of mass and inertia tensor that the engine works out for it. Every body is a
 * ChBodyAuxRef whose reference frame is the body's origin and whose centre of mass is where the engine says, so that a
 * body turns about its centre of mass and is read back at its origin. Its boxes and balls collide, each with the
 * friction and restitution of its collider, and two that meet take the smaller of each.
 *
 * What this scene does not do yet, which D-126 adds: a kinematic body is a static one that is put at its target at
 * the start of the next step, and so pushes what it meets only as far as Chrono pushes apart bodies that have sunk
 * into each other; a capsule or a mesh collides with nothing, which the scene warns of once for each kind in a game; a
 * trigger is left out; a step reports no contact; and a ray meets nothing.
 *
 * Chrono checks nothing that it is given, so the scene checks every value before it gives it to Chrono: a value that
 * is not as IPhysicsScene asks, as a place that is not finite, a rotation that is not of unit length or a dynamic body
 * without a mass above zero, is a fatal error, as naming a body that the scene did not make is.
 *
 * Create, use and destroy it on one thread.
 */
class FChronoPhysicsScene : public IPhysicsScene
{
public:
	int64 AddBody(const FPhysicsBodyDescription& Description) override;
	void RemoveBody(int64 Body) override;
	void MoveBody(int64 Body, const FVector& Location, const FQuat& Rotation) override;
	void SetKinematicTarget(int64 Body, const FVector& Location, const FQuat& Rotation) override;
	void AddForce(int64 Body, const FVector3f& Force) override;
	void AddImpulse(int64 Body, const FVector3f& Impulse) override;
	void SetLinearVelocity(int64 Body, const FVector3f& Velocity) override;
	void SetAngularVelocity(int64 Body, const FVector3f& Velocity) override;
	FPhysicsBodyState GetBodyState(int64 Body) const override;
	void Step(double Seconds, std::vector<FPhysicsContact>& OutContacts) override;
	std::optional<FPhysicsRayHit> RayCast(
		const FVector& Start, const FVector3f& Direction, double MaxDistance) const override;

private:
	/** A body of the scene. */
	struct FBody
	{
		/** Whether it never moves, is moved by the physics or follows a target. */
		EBodyMotion Motion = EBodyMotion::Dynamic;

		/** The body in Chrono's system. */
		std::shared_ptr<chrono::ChBodyAuxRef> ChronoBody;

		/**
		 * The accumulator of Chrono's body that holds the forces of the next step, which is emptied after each step.
		 * Only a dynamic body has one.
		 */
		uint32 ForceAccumulator = 0;

		/** Where a kinematic body is to be from the next step on, if it was given a target since the last. */
		std::optional<FTransform> Target;
	};

	/** Returns a body of the scene, which it is a fatal error not to be. */
	FBody& FindBody(int64 Body);

	/** Returns a body of the scene, which it is a fatal error not to be. */
	const FBody& FindBody(int64 Body) const;

	/**
	 * Returns whether the scene collides a shape, a box or a ball that is no trigger, and warns once in the scene of
	 * each kind of shape that collides with nothing.
	 */
	bool CanCollide(const FPhysicsShape& Shape);

	/** The scene's Chrono system, which holds the Chrono bodies of all its bodies, and is destroyed after them. */
	FChronoSystem System;

	/** The bodies of the scene, by the numbers that name them, in the order in which they were made. */
	std::map<int64, FBody> Bodies;

	/** The number that named the body made last, or 0 before the first. */
	int64 LastBody = 0;

	/** Whether the scene has warned that its capsules collide with nothing. */
	bool bHasWarnedOfCapsules = false;

	/** Whether the scene has warned that its meshes collide with nothing. */
	bool bHasWarnedOfMeshes = false;
};
