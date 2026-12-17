#pragma once

#include "CoreMinimal.h"

#include "Math/Quat.h"
#include "Math/Vector.h"

#include <chrono/core/ChMatrix33.h>
#include <chrono/core/ChQuaternion.h>
#include <chrono/core/ChVector3.h>

struct FPhysicsMassProperties;

/**
 * Converts the engine's plain data to Chrono's types and back, at the boundary of the ChronoPhysics plugin, so that no
 * type of Chrono crosses it (D-122, D-125).
 *
 * Both work along the same axes, +Y up, in metres, seconds and kilograms, so a vector keeps its components. Chrono
 * works in double precision: a location goes over and back exactly, a direction of the engine, which is single
 * precision, goes over exactly and comes back rounded to the nearest float, and a rotation is made of unit length in
 * double precision on its way over.
 */
class FChronoConversions
{
public:
	/** Returns a location of the engine as Chrono's vector. */
	static chrono::ChVector3d ToChronoVector(const FVector& Location);

	/** Returns a direction or a velocity of the engine as Chrono's vector. */
	static chrono::ChVector3d ToChronoVector(const FVector3f& Vector);

	/**
	 * Returns a rotation of the engine as Chrono's quaternion, whose e0 is the engine's w, made of unit length in
	 * double precision: Chrono takes a quaternion to be of unit length, and one that rounding has made a little longer
	 * or shorter would stretch the body.
	 */
	static chrono::ChQuaterniond ToChronoQuaternion(const FQuat& Rotation);

	/**
	 * Returns the inertia tensor of a body as Chrono's matrix, about the centre of mass and along the body's axes.
	 *
	 * The engine's elements off the diagonal are the products of inertia with their sign turned, which is what Chrono's
	 * matrix holds there (ChBody::SetInertia), so they go over as they are.
	 */
	static chrono::ChMatrix33d ToChronoInertia(const FPhysicsMassProperties& MassProperties);

	/** Returns a location of Chrono as the engine's, in double precision. */
	static FVector ToLocation(const chrono::ChVector3d& Location);

	/** Returns a direction or a velocity of Chrono as the engine's, rounded to single precision. */
	static FVector3f ToVector3f(const chrono::ChVector3d& Vector);

	/** Returns a rotation of Chrono as the engine's, rounded to single precision. */
	static FQuat ToQuat(const chrono::ChQuaterniond& Rotation);
};
