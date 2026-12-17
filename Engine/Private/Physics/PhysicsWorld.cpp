#include "Physics/PhysicsWorld.h"

#include "Object/Class.h"
#include "Object/ObjectGlobals.h"
#include "Object/ObjectPtr.h"
#include "Physics/ColliderComponent.h"
#include "Physics/MeshColliderComponent.h"
#include "Physics/PhysicsBackend.h"
#include "Physics/PhysicsBodyDescription.h"
#include "Physics/PhysicsBodyState.h"
#include "Physics/PhysicsContact.h"
#include "Physics/PhysicsMassProperties.h"
#include "Physics/PhysicsScene.h"
#include "Physics/PhysicsShapeKind.h"
#include "Physics/RigidBodyComponent.h"
#include "Rendering/StaticMesh.h"
#include "Scene/Component.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"

#include <bit>
#include <cmath>
#include <cstddef>
#include <format>
#include <utility>

namespace
{
	/** Returns true if every component of a place is a finite number. */
	bool IsFinite(const FVector& Vector)
	{
		return std::isfinite(Vector.x) && std::isfinite(Vector.y) && std::isfinite(Vector.z);
	}

	/** Returns true if every component of a rotation is a finite number. */
	bool IsFinite(const FQuat& Rotation)
	{
		return std::isfinite(Rotation.w) && std::isfinite(Rotation.x) && std::isfinite(Rotation.y) &&
			std::isfinite(Rotation.z);
	}

	/** Returns true if two vectors are the same to the bit, also where they are not numbers. */
	bool HasSameBits(const FVector3f& First, const FVector3f& Second)
	{
		return std::bit_cast<uint32>(First.x) == std::bit_cast<uint32>(Second.x) &&
			std::bit_cast<uint32>(First.y) == std::bit_cast<uint32>(Second.y) &&
			std::bit_cast<uint32>(First.z) == std::bit_cast<uint32>(Second.z);
	}

	/** Returns "a", "a and b" or "a, b and c". */
	std::string JoinWithAnd(const std::vector<std::string_view>& Parts)
	{
		std::string Joined;
		for (std::size_t Index = 0; Index < Parts.size(); ++Index)
		{
			if (Index > 0)
			{
				Joined += Index + 1 == Parts.size() ? " and " : ", ";
			}
			Joined += Parts[Index];
		}
		return Joined;
	}
}

FPhysicsWorld::FPhysicsWorld(std::unique_ptr<IPhysicsScene> InPhysicsScene)
	: PhysicsScene(std::move(InPhysicsScene))
{
}

FPhysicsWorld::~FPhysicsWorld() = default;

void FPhysicsWorld::Step(const WScene& Scene, double Seconds)
{
	const std::vector<WRigidBodyComponent*> RigidBodies = GatherRigidBodies(Scene);
	if (PhysicsScene == nullptr)
	{
		if (!RigidBodies.empty() && !bHasWarnedOfNoBackend)
		{
			bHasWarnedOfNoBackend = true;
			WW_LOG(LogPhysics,
				Warning,
				"The game of scene '{}' has rigid bodies, but no physics plugin is enabled: rigid bodies do not move; "
				"enable ChronoPhysics with Edit > Plugins... or with the command Plugin.Enable.",
				Scene.GetName());
		}
		// Nothing takes what the rigid bodies were pushed with, and a push lasts one step.
		for (WRigidBodyComponent* const RigidBody : RigidBodies)
		{
			RigidBody->PendingForce = FVector3f(0.0f);
			RigidBody->PendingImpulse = FVector3f(0.0f);
		}
		return;
	}

	MakeBodies(RigidBodies);
	MoveMovedBodies(RigidBodies);
	SetKinematicTargets(RigidBodies);
	GiveInputs(RigidBodies);

	std::vector<FPhysicsContact> Contacts;
	PhysicsScene->Step(Seconds, Contacts);

	WriteBodies(RigidBodies);
}

void FPhysicsWorld::RemoveBody(const WRigidBodyComponent& RigidBody)
{
	const auto Found = Bodies.find(RigidBody.GetId());
	if (Found == Bodies.end())
	{
		return;
	}
	PhysicsScene->RemoveBody(Found->second.Number);
	Bodies.erase(Found);
}

std::string FPhysicsWorld::DescribeComponent(const WComponent& Component)
{
	const std::string& ClassName = Component.GetClass()->GetName();
	const WEntity* const Owner = Component.GetOwner();
	if (Owner == nullptr)
	{
		return std::format("{} {}, which belongs to no entity", ClassName, Component.GetId());
	}
	return std::format("Entity '{}', {} {}", Owner->GetName(), ClassName, Component.GetId());
}

std::vector<WRigidBodyComponent*> FPhysicsWorld::GatherRigidBodies(const WScene& Scene)
{
	std::vector<WRigidBodyComponent*> RigidBodies;
	for (const WEntity* const Entity : Scene.GetAllEntities())
	{
		bool bHasRigidBody = false;
		for (const TObjectPtr<WComponent>& Component : Entity->GetComponents())
		{
			WRigidBodyComponent* const RigidBody = Cast<WRigidBodyComponent>(Component.Get());
			if (RigidBody == nullptr)
			{
				continue;
			}
			if (!bHasRigidBody)
			{
				bHasRigidBody = true;
				if (RigidBody->HasBegunPlay())
				{
					RigidBodies.push_back(RigidBody);
				}
				continue;
			}

			RigidBody->PendingForce = FVector3f(0.0f);
			RigidBody->PendingImpulse = FVector3f(0.0f);
			const bool bIsNewlyFound = RigidBody->HasBegunPlay() && ExtraRigidBodies.insert(RigidBody->GetId()).second;
			if (PhysicsScene != nullptr && bIsNewlyFound)
			{
				Warn(*RigidBody, "the rigid body does nothing, because its entity has a rigid body before it");
			}
		}

		if (bHasRigidBody || PhysicsScene == nullptr)
		{
			continue;
		}
		for (const TObjectPtr<WComponent>& Component : Entity->GetComponents())
		{
			const WColliderComponent* const Collider = Cast<WColliderComponent>(Component.Get());
			if (Collider != nullptr && Collider->HasBegunPlay() && LoneColliders.insert(Collider->GetId()).second)
			{
				Warn(*Collider, "the collider does nothing, because its entity has no rigid body");
			}
		}
	}
	return RigidBodies;
}

void FPhysicsWorld::MakeBodies(const std::vector<WRigidBodyComponent*>& RigidBodies)
{
	for (const WRigidBodyComponent* const RigidBody : RigidBodies)
	{
		FBody* const Body = FindBody(*RigidBody);
		if (Body != nullptr)
		{
			WarnOfChange(*RigidBody, *Body);
		}
		else
		{
			MakeBody(*RigidBody);
		}
	}
}

void FPhysicsWorld::MakeBody(const WRigidBodyComponent& RigidBody)
{
	const WEntity* const Entity = RigidBody.GetOwner();
	const FTransform World = Entity->GetWorldTransform();
	if (!IsPlaced(RigidBody, World))
	{
		return;
	}
	if (!Origin.has_value())
	{
		// Whole metres, so that the origin is a number that a person reads at a glance and that every location measured
		// from it keeps the bits that it had.
		Origin = FVector(std::round(World.Location.x), std::round(World.Location.y), std::round(World.Location.z));
	}

	float Mass = RigidBody.Mass;
	if (!(std::isfinite(Mass) && Mass > 0.0f))
	{
		Warn(RigidBody,
			std::format(
				"its mass is {} kilograms, and has to be finite and above zero: the body weighs a kilogram", Mass));
		Mass = 1.0f;
	}

	std::vector<FPhysicsShape> Shapes;
	for (const TObjectPtr<WComponent>& Component : Entity->GetComponents())
	{
		const WColliderComponent* const Collider = Cast<WColliderComponent>(Component.Get());
		if (Collider == nullptr)
		{
			continue;
		}
		std::string Problem;
		std::optional<FPhysicsShape> Shape = Collider->MakeShape(World.Scale, Problem);
		if (!Shape.has_value())
		{
			Warn(*Collider, std::format("the collider is left out: {}", Problem));
			continue;
		}
		if (Shape->Kind == EPhysicsShapeKind::Mesh && RigidBody.Motion == EBodyMotion::Dynamic)
		{
			Warn(*Collider,
				"the collider is left out: a mesh has no inside, and shapes only a body that is static or kinematic");
			continue;
		}
		Shapes.push_back(std::move(*Shape));
	}

	FPhysicsBodyDescription Description;
	Description.Motion = RigidBody.Motion;
	Description.Location = World.Location - *Origin;
	Description.Rotation = World.Rotation;
	Description.MassProperties = FPhysicsMassProperties::Compute(Mass, Shapes);
	Description.Shapes = std::move(Shapes);

	FBody Body;
	Body.Number = PhysicsScene->AddBody(Description);
	Body.Inputs = ReadInputs(RigidBody, World.Scale);
	Body.Scale = World.Scale;
	Body.ReadBack = World;
	Bodies.emplace(RigidBody.GetId(), std::move(Body));
}

void FPhysicsWorld::WarnOfChange(const WRigidBodyComponent& RigidBody, FBody& Body)
{
	if (Body.bHasWarnedOfChange)
	{
		return;
	}

	// The colliders are read at the scale that the body was made at, so that a new scale is named once, as itself.
	const FBodyInputs Inputs = ReadInputs(RigidBody, Body.Scale);
	const FVector3f Scale = RigidBody.GetOwner()->GetWorldTransform().Scale;
	std::vector<std::string_view> Changes;
	if (Inputs.Motion != Body.Inputs.Motion)
	{
		Changes.push_back("its motion");
	}
	if (Inputs.MassBits != Body.Inputs.MassBits)
	{
		Changes.push_back("its mass");
	}
	if (Inputs.Colliders != Body.Inputs.Colliders)
	{
		Changes.push_back("its colliders");
	}
	if (!HasSameBits(Scale, Body.Scale))
	{
		Changes.push_back("the scale of its entity");
	}
	if (Changes.empty())
	{
		return;
	}

	Body.bHasWarnedOfChange = true;
	Warn(RigidBody,
		std::format("{} changed after its body was made, and the body stays as it was made for the rest of the game",
			JoinWithAnd(Changes)));
}

void FPhysicsWorld::MoveMovedBodies(const std::vector<WRigidBodyComponent*>& RigidBodies)
{
	for (const WRigidBodyComponent* const RigidBody : RigidBodies)
	{
		FBody* const Body = FindBody(*RigidBody);
		if (Body == nullptr || Body->Inputs.Motion != EBodyMotion::Dynamic)
		{
			continue;
		}

		// Compared with what was read back after the last write, not with what was written: below a parent, the entity
		// holds the place a little apart from the value written, and that is no move. The write of this step reads the
		// entity back again after a move.
		const FTransform World = RigidBody->GetOwner()->GetWorldTransform();
		const bool bWasMoved = World.Location != Body->ReadBack.Location || World.Rotation != Body->ReadBack.Rotation;
		if (bWasMoved && IsPlaced(*RigidBody, World))
		{
			PhysicsScene->MoveBody(Body->Number, World.Location - *Origin, World.Rotation);
		}
	}
}

void FPhysicsWorld::SetKinematicTargets(const std::vector<WRigidBodyComponent*>& RigidBodies)
{
	for (const WRigidBodyComponent* const RigidBody : RigidBodies)
	{
		const FBody* const Body = FindBody(*RigidBody);
		if (Body == nullptr || Body->Inputs.Motion != EBodyMotion::Kinematic)
		{
			continue;
		}
		const FTransform World = RigidBody->GetOwner()->GetWorldTransform();
		if (IsPlaced(*RigidBody, World))
		{
			PhysicsScene->SetKinematicTarget(Body->Number, World.Location - *Origin, World.Rotation);
		}
	}
}

void FPhysicsWorld::GiveInputs(const std::vector<WRigidBodyComponent*>& RigidBodies)
{
	const FVector3f None(0.0f);
	for (WRigidBodyComponent* const RigidBody : RigidBodies)
	{
		const FBody* const Body = FindBody(*RigidBody);
		if (Body != nullptr && Body->Inputs.Motion == EBodyMotion::Dynamic)
		{
			// The velocities first, because an impulse given after a velocity was set adds to it.
			if (RigidBody->PendingLinearVelocity.has_value())
			{
				PhysicsScene->SetLinearVelocity(Body->Number, *RigidBody->PendingLinearVelocity);
			}
			if (RigidBody->PendingAngularVelocity.has_value())
			{
				PhysicsScene->SetAngularVelocity(Body->Number, *RigidBody->PendingAngularVelocity);
			}
			if (RigidBody->PendingImpulse != None)
			{
				PhysicsScene->AddImpulse(Body->Number, RigidBody->PendingImpulse);
			}
			if (RigidBody->PendingForce != None)
			{
				PhysicsScene->AddForce(Body->Number, RigidBody->PendingForce);
			}
		}
		if (Body != nullptr)
		{
			RigidBody->PendingLinearVelocity.reset();
			RigidBody->PendingAngularVelocity.reset();
			RigidBody->PendingImpulse = None;
		}
		RigidBody->PendingForce = None;
	}
}

void FPhysicsWorld::WriteBodies(const std::vector<WRigidBodyComponent*>& RigidBodies)
{
	for (WRigidBodyComponent* const RigidBody : RigidBodies)
	{
		FBody* const Body = FindBody(*RigidBody);
		if (Body == nullptr)
		{
			continue;
		}
		const FPhysicsBodyState State = PhysicsScene->GetBodyState(Body->Number);
		RigidBody->LinearVelocity = State.LinearVelocity;
		RigidBody->AngularVelocity = State.AngularVelocity;
		if (Body->Inputs.Motion != EBodyMotion::Dynamic)
		{
			continue;
		}

		// The physics places the body and the entity keeps its scale, which only the game changes.
		WEntity* const Entity = RigidBody->GetOwner();
		FTransform World = Entity->GetWorldTransform();
		World.Location = State.Location + *Origin;
		World.Rotation = State.Rotation;
		FTransform Relative = Entity->GetRelativeTransform();
		const WEntity* const Parent = Entity->GetParent();
		if (Parent != nullptr)
		{
			const FTransform Placed = World.GetRelativeTransform(Parent->GetWorldTransform());
			Relative.Location = Placed.Location;
			Relative.Rotation = Placed.Rotation;
		}
		else
		{
			Relative.Location = World.Location;
			Relative.Rotation = World.Rotation;
		}
		Entity->SetRelativeTransform(Relative);
		Body->ReadBack = Entity->GetWorldTransform();
	}
}

FPhysicsWorld::FBody* FPhysicsWorld::FindBody(const WRigidBodyComponent& RigidBody)
{
	const auto Found = Bodies.find(RigidBody.GetId());
	return Found != Bodies.end() ? &Found->second : nullptr;
}

FPhysicsWorld::FBodyInputs FPhysicsWorld::ReadInputs(const WRigidBodyComponent& RigidBody, const FVector3f& Scale)
{
	FBodyInputs Inputs;
	Inputs.Motion = RigidBody.Motion;
	Inputs.MassBits = std::bit_cast<uint32>(RigidBody.Mass);
	for (const TObjectPtr<WComponent>& Component : RigidBody.GetOwner()->GetComponents())
	{
		const WColliderComponent* const Collider = Cast<WColliderComponent>(Component.Get());
		if (Collider == nullptr)
		{
			continue;
		}
		FColliderInputs& ColliderInputs = Inputs.Colliders.emplace_back();
		ColliderInputs.Id = Collider->GetId();
		const WMeshColliderComponent* const MeshCollider = Cast<WMeshColliderComponent>(Collider);
		if (MeshCollider == nullptr)
		{
			ColliderInputs.Shape = Collider->MakeShape(Scale, ColliderInputs.Problem);
			continue;
		}
		const WStaticMesh* const Mesh = MeshCollider->Mesh.Get();
		ColliderInputs.Mesh = FWeakObjectPtr(Mesh);
		ColliderInputs.MeshGeometryVersion = Mesh != nullptr ? Mesh->GetGeometryVersion() : 0;
		ColliderInputs.MeshValueBits = {std::bit_cast<uint32>(MeshCollider->Offset.x),
			std::bit_cast<uint32>(MeshCollider->Offset.y),
			std::bit_cast<uint32>(MeshCollider->Offset.z),
			std::bit_cast<uint32>(MeshCollider->Friction),
			std::bit_cast<uint32>(MeshCollider->Restitution)};
		ColliderInputs.bIsMeshTrigger = MeshCollider->bIsTrigger;
	}
	return Inputs;
}

bool FPhysicsWorld::IsPlaced(const WRigidBodyComponent& RigidBody, const FTransform& World)
{
	if (IsFinite(World.Location) && IsFinite(World.Rotation))
	{
		return true;
	}
	if (UnplacedRigidBodies.insert(RigidBody.GetId()).second)
	{
		Warn(RigidBody,
			"its entity is not at a finite place in the world, and no body is made, moved or steered for it until it "
			"is");
	}
	return false;
}

void FPhysicsWorld::Warn(const WComponent& Component, std::string_view Text)
{
	WW_LOG(LogPhysics, Warning, "{}: {}.", DescribeComponent(Component), Text);
}
