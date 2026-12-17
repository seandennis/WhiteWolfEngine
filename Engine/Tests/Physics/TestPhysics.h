#pragma once

#include "CoreMinimal.h"

#include "Math/Quat.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Object/ObjectMacros.h"
#include "Physics/BodyMotion.h"
#include "Physics/PhysicsBackend.h"
#include "Physics/PhysicsBodyState.h"
#include "Physics/PhysicsScene.h"

#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

/**
 * The physics scene of the tests' own backend (WTestPhysicsBackend), in which nothing moves by itself, as in the scene
 * of the plugin TestPluginBase: a body stays where it was made or last put, a kinematic body is at its target after
 * the next step, no body touches another, and a ray meets nothing. Forces, impulses and gravity move nothing, and the
 * velocities that a dynamic body is given are kept and said back, and move nothing either. Naming a body that it did
 * not make, or stepping for a time that is not finite and above zero, is a fatal error, as IPhysicsScene says.
 */
class FTestPhysicsScene : public IPhysicsScene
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

		/** Where it is and the velocities that it was given. */
		FPhysicsBodyState State;

		/** Where a kinematic body is to be after the next step, if it was given a target since the last. */
		std::optional<FTransform> Target;
	};

	/** Returns a body of the scene, which it is a fatal error not to be. */
	FBody& FindBody(int64 Body);

	/** Returns a body of the scene, which it is a fatal error not to be. */
	const FBody& FindBody(int64 Body) const;

	/** The bodies of the scene, by the numbers that name them. */
	std::unordered_map<int64, FBody> Bodies;

	/** The number that named the body made last, or 0 before the first. */
	int64 LastBody = 0;
};

/**
 * A physics backend of the test executable, which belongs to no plugin, so that FPhysicsBackends::FindActive is seen
 * to pass it over, though its name comes before those of the test plugins' backends. Its scenes are
 * FTestPhysicsScene.
 */
WCLASS()
class WTestPhysicsBackend : public WPhysicsBackend
{
	WW_DECLARE_CLASS(WTestPhysicsBackend, WPhysicsBackend)

public:
	std::unique_ptr<IPhysicsScene> CreateScene() const override;
};
