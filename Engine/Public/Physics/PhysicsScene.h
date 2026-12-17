#pragma once

#include "CoreMinimal.h"

#include "Math/Quat.h"
#include "Math/Vector.h"
#include "Physics/PhysicsBodyDescription.h"
#include "Physics/PhysicsBodyState.h"
#include "Physics/PhysicsContact.h"
#include "Physics/PhysicsRayHit.h"

#include <optional>
#include <vector>

/**
 * The rigid bodies of one game and how they move, as a physics plugin simulates them (D-122): what a plugin
 * implements, and the only way in which the engine speaks to it. A scene is made by the plugin's backend
 * (WPhysicsBackend::CreateScene) and used on the main thread only.
 *
 * Everything that crosses it is plain data of the engine, which the plugin converts to and from the types of its
 * library. Locations are measured from the physics origin, a place near the bodies that the engine chooses, so that
 * the numbers a library works with stay small wherever in the world a game is: the engine subtracts the origin in
 * double precision before it gives a location and adds it back to what it reads. Rotations are of unit length, and
 * every other vector is along the world's axes, in metres, seconds and kilograms. The world is +Y up, and gravity
 * pulls every dynamic body down along -Y at 9.81 metres per second squared.
 *
 * A body is named by the number that AddBody returns, above zero, which the scene never gives another body, also
 * after the body is removed. Naming a body that the scene did not make, or has removed, is a fatal error: the engine
 * names only the bodies that it has made.
 */
class ENGINE_API IPhysicsScene
{
public:
	virtual ~IPhysicsScene();

	/**
	 * Makes a rigid body, at rest.
	 *
	 * @param Description What the body is and where, which is valid: its shapes have sizes that are finite and above
	 * zero, its mass properties are finite, and it is dynamic only if none of its shapes is a mesh.
	 * @return The number that names the body.
	 */
	virtual int64 AddBody(const FPhysicsBodyDescription& Description) = 0;

	/** Takes a body out of the scene: nothing collides with it, and it is reported in no contact, from now on. */
	virtual void RemoveBody(int64 Body) = 0;

	/**
	 * Puts a body somewhere else at once, without passing through what lies between, as when something other than the
	 * physics moves its entity. A dynamic body goes on moving as it moved. A kinematic body goes from there to a target
	 * that it was given for the next step, before or after the move.
	 *
	 * @param Location Where the origin of the body is to be, measured from the physics origin.
	 * @param Rotation How it is to be turned. Of unit length.
	 */
	virtual void MoveBody(int64 Body, const FVector& Location, const FQuat& Rotation) = 0;

	/**
	 * Gives a kinematic body the place that it is to reach at the end of the next step, which it moves to evenly
	 * during that step, pushing dynamic bodies out of its way. It stays there until it is given another. Does nothing
	 * to a body that is not kinematic.
	 *
	 * @param Location Where the origin of the body is to be, measured from the physics origin.
	 * @param Rotation How it is to be turned. Of unit length.
	 */
	virtual void SetKinematicTarget(int64 Body, const FVector& Location, const FQuat& Rotation) = 0;

	/**
	 * Pushes a dynamic body at its centre of mass during the next step, and only that step. Forces given before one
	 * step add up. Does nothing to a body that is not dynamic.
	 *
	 * @param Force The force, in newtons.
	 */
	virtual void AddForce(int64 Body, const FVector3f& Force) = 0;

	/**
	 * Changes how a dynamic body moves at once, as a blow at its centre of mass does: its velocity changes by the
	 * impulse divided by its mass. Does nothing to a body that is not dynamic.
	 *
	 * @param Impulse The impulse, in newton seconds.
	 */
	virtual void AddImpulse(int64 Body, const FVector3f& Impulse) = 0;

	/**
	 * Sets how fast the centre of mass of a dynamic body moves, in metres per second (FPhysicsBodyState). Does
	 * nothing to a body that is not dynamic.
	 */
	virtual void SetLinearVelocity(int64 Body, const FVector3f& Velocity) = 0;

	/**
	 * Sets how fast a dynamic body turns about its centre of mass, in radians per second (FPhysicsBodyState). Does
	 * nothing to a body that is not dynamic.
	 */
	virtual void SetAngularVelocity(int64 Body, const FVector3f& Velocity) = 0;

	/** Returns where a body is and how it moves now. */
	virtual FPhysicsBodyState GetBodyState(int64 Body) const = 0;

	/**
	 * Lets time pass: dynamic bodies fall, collide and are pushed, and kinematic bodies reach their targets.
	 *
	 * @param Seconds How long the step is, above zero and finite.
	 * @param OutContacts Receives the points where two bodies touched during the step, in place of what it held:
	 * every pair of bodies that touches at its end, and also a pair that touched only within it, where the plugin
	 * steps in parts and sees that. A plugin that finds touches as each part of a step begins, from where the bodies
	 * are then, takes the pairs that touch as the last part begins for those that touch at the end: a touch that
	 * begins or ends within the last part is then reported a step late.
	 */
	virtual void Step(double Seconds, std::vector<FPhysicsContact>& OutContacts) = 0;

	/**
	 * Returns where a ray first meets a shape of a body, a trigger as well as any other, or nothing if it meets none
	 * within a distance.
	 *
	 * @param Start Where the ray begins, measured from the physics origin.
	 * @param Direction Which way the ray goes. Of unit length.
	 * @param MaxDistance How far along the ray to look, in metres. Above zero and finite.
	 */
	virtual std::optional<FPhysicsRayHit> RayCast(
		const FVector& Start, const FVector3f& Direction, double MaxDistance) const = 0;

protected:
	/** Made only as a part of a plugin's scene. */
	IPhysicsScene();
};
