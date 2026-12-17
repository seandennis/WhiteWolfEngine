#pragma once

#include "CoreMinimal.h"

/** What form a shape of a rigid body has (FPhysicsShape::Kind), one for each kind of collider. */
enum class EPhysicsShapeKind : uint8
{
	/** A box, with edges along the axes of its body (WBoxColliderComponent). */
	Box,

	/** A ball (WSphereColliderComponent). */
	Sphere,

	/** A cylinder along the Y axis of its body, rounded off at both ends by half a ball (WCapsuleColliderComponent). */
	Capsule,

	/** The surface of a mesh, made of triangles, which has no inside (WMeshColliderComponent). */
	Mesh,
};
