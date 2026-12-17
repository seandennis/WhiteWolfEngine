#include "Physics/TestPhysics.h"

#include "Physics/PhysicsBodyDescription.h"
#include "Physics/PhysicsContact.h"
#include "Physics/PhysicsRayHit.h"

#include <cmath>
#include <utility>

int64 FTestPhysicsScene::AddBody(const FPhysicsBodyDescription& Description)
{
	++LastBody;
	FBody& Body = Bodies[LastBody];
	Body.Motion = Description.Motion;
	Body.State.Location = Description.Location;
	Body.State.Rotation = Description.Rotation;
	return LastBody;
}

void FTestPhysicsScene::RemoveBody(int64 Body)
{
	FindBody(Body);
	Bodies.erase(Body);
}

void FTestPhysicsScene::MoveBody(int64 Body, const FVector& Location, const FQuat& Rotation)
{
	FBody& Moved = FindBody(Body);
	Moved.State.Location = Location;
	Moved.State.Rotation = Rotation;
}

void FTestPhysicsScene::SetKinematicTarget(int64 Body, const FVector& Location, const FQuat& Rotation)
{
	FBody& Moved = FindBody(Body);
	if (Moved.Motion == EBodyMotion::Kinematic)
	{
		Moved.Target = FTransform{Location, Rotation, FVector3f(1.0f)};
	}
}

void FTestPhysicsScene::AddForce(int64 Body, [[maybe_unused]] const FVector3f& Force)
{
	// A force moves nothing in this scene; the body only has to be one of it.
	FindBody(Body);
}

void FTestPhysicsScene::AddImpulse(int64 Body, [[maybe_unused]] const FVector3f& Impulse)
{
	// An impulse moves nothing in this scene; the body only has to be one of it.
	FindBody(Body);
}

void FTestPhysicsScene::SetLinearVelocity(int64 Body, const FVector3f& Velocity)
{
	FBody& Moved = FindBody(Body);
	if (Moved.Motion == EBodyMotion::Dynamic)
	{
		Moved.State.LinearVelocity = Velocity;
	}
}

void FTestPhysicsScene::SetAngularVelocity(int64 Body, const FVector3f& Velocity)
{
	FBody& Moved = FindBody(Body);
	if (Moved.Motion == EBodyMotion::Dynamic)
	{
		Moved.State.AngularVelocity = Velocity;
	}
}

FPhysicsBodyState FTestPhysicsScene::GetBodyState(int64 Body) const
{
	return FindBody(Body).State;
}

void FTestPhysicsScene::Step(double Seconds, std::vector<FPhysicsContact>& OutContacts)
{
	WW_CHECKF(std::isfinite(Seconds) && Seconds > 0.0,
		"A physics step has to last a finite time above zero, not {}",
		Seconds);
	for (std::pair<const int64, FBody>& Entry : Bodies)
	{
		FBody& Body = Entry.second;
		if (Body.Target.has_value())
		{
			Body.State.Location = Body.Target->Location;
			Body.State.Rotation = Body.Target->Rotation;
			Body.Target.reset();
		}
	}
	OutContacts.clear();
}

std::optional<FPhysicsRayHit> FTestPhysicsScene::RayCast([[maybe_unused]] const FVector& Start,
	[[maybe_unused]] const FVector3f& Direction,
	[[maybe_unused]] double MaxDistance) const
{
	// A ray meets nothing in this scene.
	return std::nullopt;
}

FTestPhysicsScene::FBody& FTestPhysicsScene::FindBody(int64 Body)
{
	const auto Found = Bodies.find(Body);
	WW_CHECKF(Found != Bodies.end(), "The test's physics scene has no body {}", Body);
	return Found->second;
}

const FTestPhysicsScene::FBody& FTestPhysicsScene::FindBody(int64 Body) const
{
	const auto Found = Bodies.find(Body);
	WW_CHECKF(Found != Bodies.end(), "The test's physics scene has no body {}", Body);
	return Found->second;
}

std::unique_ptr<IPhysicsScene> WTestPhysicsBackend::CreateScene() const
{
	return std::make_unique<FTestPhysicsScene>();
}
