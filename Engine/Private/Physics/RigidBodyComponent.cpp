#include "Physics/RigidBodyComponent.h"

#include "Physics/PhysicsBackend.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/Scene.h"

#include <cmath>

namespace
{
	/** Returns true if every component of a vector is a finite number. */
	bool IsFinite(const FVector3f& Vector)
	{
		return std::isfinite(Vector.x) && std::isfinite(Vector.y) && std::isfinite(Vector.z);
	}
}

void WRigidBodyComponent::AddForce(const FVector3f& Force)
{
	AddPush("AddForce", "force", Force, PendingForce);
}

void WRigidBodyComponent::AddImpulse(const FVector3f& Impulse)
{
	AddPush("AddImpulse", "impulse", Impulse, PendingImpulse);
}

void WRigidBodyComponent::SetLinearVelocity(const FVector3f& Velocity)
{
	if (IsUsable("SetLinearVelocity", Velocity))
	{
		// An impulse at the centre of mass changes only how fast the body moves, which this sets anew.
		PendingImpulse = FVector3f(0.0f);
		PendingLinearVelocity = Velocity;
		LinearVelocity = Velocity;
	}
}

FVector3f WRigidBodyComponent::GetLinearVelocity() const
{
	return LinearVelocity;
}

void WRigidBodyComponent::SetAngularVelocity(const FVector3f& Velocity)
{
	if (IsUsable("SetAngularVelocity", Velocity))
	{
		PendingAngularVelocity = Velocity;
		AngularVelocity = Velocity;
	}
}

FVector3f WRigidBodyComponent::GetAngularVelocity() const
{
	return AngularVelocity;
}

void WRigidBodyComponent::EndPlay(EEndPlayReason Reason)
{
	if (WScene* const OwningScene = GetScene())
	{
		OwningScene->RemovePhysicsBody(*this);
	}
	// A game that the scene plays later begins with a body at rest, which nothing has pushed yet.
	PendingForce = FVector3f(0.0f);
	PendingImpulse = FVector3f(0.0f);
	PendingLinearVelocity.reset();
	PendingAngularVelocity.reset();
	LinearVelocity = FVector3f(0.0f);
	AngularVelocity = FVector3f(0.0f);

	Super::EndPlay(Reason);
}

void WRigidBodyComponent::AddPush(
	const char* FunctionName, const char* What, const FVector3f& Push, FVector3f& InOutSum)
{
	if (!IsUsable(FunctionName, Push))
	{
		return;
	}
	const FVector3f Sum = InOutSum + Push;
	if (IsFinite(Sum))
	{
		InOutSum = Sum;
		return;
	}
	WW_LOG(LogPhysics,
		Warning,
		"{}: {} was given ({}, {}, {}), which makes the {} of the next step ({}, {}, {}), which is not "
		"finite, and does nothing.",
		FPhysicsWorld::DescribeComponent(*this),
		FunctionName,
		Push.x,
		Push.y,
		Push.z,
		What,
		Sum.x,
		Sum.y,
		Sum.z);
}

bool WRigidBodyComponent::IsUsable(const char* FunctionName, const FVector3f& Vector) const
{
	if (IsFinite(Vector))
	{
		return true;
	}
	WW_LOG(LogPhysics,
		Warning,
		"{}: {} was given ({}, {}, {}), which is not finite, and does nothing.",
		FPhysicsWorld::DescribeComponent(*this),
		FunctionName,
		Vector.x,
		Vector.y,
		Vector.z);
	return false;
}
