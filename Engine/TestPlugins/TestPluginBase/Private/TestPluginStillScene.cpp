#include "TestPluginStillScene.h"

#include "Physics/PhysicsBodyDescription.h"
#include "Physics/PhysicsBodyState.h"
#include "Physics/PhysicsContact.h"
#include "Physics/PhysicsRayHit.h"

#include <cmath>
#include <utility>

int64 FTestPluginStillScene::AddBody(const FPhysicsBodyDescription& Description)
{
	++LastBody;
	FBody& Body = Bodies[LastBody];
	Body.Motion = Description.Motion;
	Body.State.Location = Description.Location;
	Body.State.Rotation = Description.Rotation;
	return LastBody;
}

void FTestPluginStillScene::RemoveBody(int64 Body)
{
	FindBody(Body);
	Bodies.erase(Body);
}

void FTestPluginStillScene::MoveBody(int64 Body, const FVector& Location, const FQuat& Rotation)
{
	FBody& Moved = FindBody(Body);
	Moved.State.Location = Location;
	Moved.State.Rotation = Rotation;
}

void FTestPluginStillScene::SetKinematicTarget(int64 Body, const FVector& Location, const FQuat& Rotation)
{
	FBody& Moved = FindBody(Body);
	if (Moved.Motion == EBodyMotion::Kinematic)
	{
		Moved.Target = FTransform{Location, Rotation, FVector3f(1.0f)};
	}
}

void FTestPluginStillScene::AddForce(int64 Body, [[maybe_unused]] const FVector3f& Force)
{
	// A force moves nothing in this scene; the body only has to be one of it.
	FindBody(Body);
}

void FTestPluginStillScene::AddImpulse(int64 Body, [[maybe_unused]] const FVector3f& Impulse)
{
	// An impulse moves nothing in this scene; the body only has to be one of it.
	FindBody(Body);
}

void FTestPluginStillScene::SetLinearVelocity(int64 Body, const FVector3f& Velocity)
{
	FBody& Moved = FindBody(Body);
	if (Moved.Motion == EBodyMotion::Dynamic)
	{
		Moved.State.LinearVelocity = Velocity;
	}
}

void FTestPluginStillScene::SetAngularVelocity(int64 Body, const FVector3f& Velocity)
{
	FBody& Moved = FindBody(Body);
	if (Moved.Motion == EBodyMotion::Dynamic)
	{
		Moved.State.AngularVelocity = Velocity;
	}
}

FPhysicsBodyState FTestPluginStillScene::GetBodyState(int64 Body) const
{
	return FindBody(Body).State;
}

void FTestPluginStillScene::Step(double Seconds, std::vector<FPhysicsContact>& OutContacts)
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

std::optional<FPhysicsRayHit> FTestPluginStillScene::RayCast([[maybe_unused]] const FVector& Start,
	[[maybe_unused]] const FVector3f& Direction,
	[[maybe_unused]] double MaxDistance) const
{
	// A ray meets nothing in this scene.
	return std::nullopt;
}

FTestPluginStillScene::FBody& FTestPluginStillScene::FindBody(int64 Body)
{
	const auto Found = Bodies.find(Body);
	WW_CHECKF(Found != Bodies.end(), "The physics scene has no body {}", Body);
	return Found->second;
}

const FTestPluginStillScene::FBody& FTestPluginStillScene::FindBody(int64 Body) const
{
	const auto Found = Bodies.find(Body);
	WW_CHECKF(Found != Bodies.end(), "The physics scene has no body {}", Body);
	return Found->second;
}
