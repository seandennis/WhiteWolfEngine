#include "ChronoPhysicsTestScene.h"

#include "Math/Quat.h"
#include "Math/WorldSector.h"
#include "Physics/BodyMotion.h"
#include "Physics/BoxColliderComponent.h"
#include "Physics/RigidBodyComponent.h"
#include "Rendering/MeshShapes.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "TestChronoPhysics.h"

#include <doctest/doctest.h>

#include <optional>

namespace
{
	/** The half extents of Pusher's and Crate's boxes, in metres. */
	constexpr float SmallBoxHalfExtent = 0.25f;

	/**
	 * How high the middle of Pusher is above the offset: it clears the floor by an eighth of a metre, which a kinematic
	 * body would pass through all the same, and meets Crate with most of its height.
	 */
	constexpr double PusherHeight = 0.375;

	/** Where Pusher is along Z before the first frame, from the offset. */
	constexpr double PusherStartZ = -2.0;

	/** How high the middle of Crate is put above the offset: an eighth of a metre above the floor, onto which it falls.
	 */
	constexpr double CrateHeight = 0.375;

	/** Where Crate is made along Z, from the offset: out of Pusher's way, which ends 2 metres ahead of the middle. */
	constexpr double CrateStartZ = 4.0;

	/** The radius of Capsule, in metres. */
	constexpr float CapsuleRadius = 0.25f;

	/** The length of the straight part of Capsule, in metres. */
	constexpr float CapsuleHeight = 0.5f;
}

FChronoPhysicsTestScene::FChronoPhysicsTestScene(const FChronoGame& InGame, const FVector& InOffset)
	: Game(InGame)
	, StartOffset(InOffset)
	, StartOrigin(InGame.GetScene().GetWorldOrigin())
{
	const FVector Offset = GetOffset();
	const WRigidBodyComponent* const Floor = Game.AddBody(Offset + FVector(0.0, -1.0, 0.0), EBodyMotion::Static);
	FChronoGame::AddBox(*Floor, FVector3f(6.0f, 1.0f, 6.0f));
	AddTouch(*Floor, "Floor");

	const WRigidBodyComponent* const Shelf = Game.AddBody(Offset + FVector(-3.0, 1.0, 0.0), EBodyMotion::Static);
	FChronoGame::AddMesh(*Shelf, FMeshShapes::CreatePlane(2.0f, 2.0f));
	AddTouch(*Shelf, "Shelf");

	const WRigidBodyComponent* const Zone = Game.AddBody(Offset + FVector(3.0, 2.5, 0.0), EBodyMotion::Static);
	FChronoGame::AddBox(*Zone, FVector3f(1.0f))->bIsTrigger = true;
	AddTouch(*Zone, "Zone");

	const WRigidBodyComponent* const Pusher = Game.AddBody(GetPusherLocation(0), EBodyMotion::Kinematic);
	FChronoGame::AddBox(*Pusher, FVector3f(SmallBoxHalfExtent));
	AddTouch(*Pusher, "Pusher");
	PusherId = Pusher->GetOwner()->GetId();

	const WRigidBodyComponent* const Ball = Game.AddBody(Offset + FVector(3.0, 5.0, 0.0), EBodyMotion::Dynamic);
	FChronoGame::AddBall(*Ball, BallRadius);
	AddTouch(*Ball, "Ball");

	// On its side: the straight part, along the entity's Y axis, lies along X.
	const WRigidBodyComponent* const Capsule = Game.AddBody(
		Offset + FVector(-3.0, 2.0, 0.0), EBodyMotion::Dynamic, 1.0f, Turn(90.0f, FVector3f(0.0f, 0.0f, 1.0f)));
	FChronoGame::AddCapsule(*Capsule, CapsuleRadius, CapsuleHeight);
	AddTouch(*Capsule, "Capsule");

	const WRigidBodyComponent* const Crate =
		Game.AddBody(Offset + FVector(0.0, CrateHeight, CrateStartZ), EBodyMotion::Dynamic);
	FChronoGame::AddBox(*Crate, FVector3f(SmallBoxHalfExtent));
	AddTouch(*Crate, "Crate");
	CrateId = Crate->GetOwner()->GetId();
}

void FChronoPhysicsTestScene::PlayFrames(int32 FrameCount)
{
	for (int32 Frame = 0; Frame < FrameCount; ++Frame)
	{
		++PlayedFrameCount;
		PlaceEntity(GetPusher(), GetPusherLocation(PlayedFrameCount));
		if (PlayedFrameCount == CrateMoveFrame)
		{
			// The physics finds that something else moved the entity, and takes the body there with it.
			PlaceEntity(GetCrate(), GetCrateMovedLocation());
		}
		Game.StepFrames(1);
	}
}

FVector FChronoPhysicsTestScene::GetOffset() const
{
	const std::optional<FVector> Shift = FWorldSector::FindShift(StartOrigin, Game.GetScene().GetWorldOrigin());
	REQUIRE(Shift.has_value());
	return StartOffset + *Shift;
}

std::vector<WRigidBodyComponent*> FChronoPhysicsTestScene::GetBodies() const
{
	return Game.GetScene().GetComponents<WRigidBodyComponent>();
}

WRigidBodyComponent& FChronoPhysicsTestScene::GetPusher() const
{
	return FindRigidBody(PusherId);
}

WRigidBodyComponent& FChronoPhysicsTestScene::GetCrate() const
{
	return FindRigidBody(CrateId);
}

FVector FChronoPhysicsTestScene::GetPusherLocation(int32 Frame) const
{
	return GetOffset() + FVector(0.0, PusherHeight, PusherStartZ + PusherStep * Frame);
}

FVector FChronoPhysicsTestScene::GetCrateMovedLocation() const
{
	return GetOffset() + FVector(0.0, CrateHeight, 0.0);
}

WRigidBodyComponent& FChronoPhysicsTestScene::FindRigidBody(int64 EntityId) const
{
	const WEntity* const Entity = Game.GetScene().FindEntityById(EntityId);
	REQUIRE(Entity != nullptr);
	WRigidBodyComponent* const RigidBody = Entity->FindComponent<WRigidBodyComponent>();
	REQUIRE(RigidBody != nullptr);
	return *RigidBody;
}
