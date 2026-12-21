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
#include "Physics/PhysicsRayHit.h"
#include "Physics/PhysicsScene.h"
#include "Physics/PhysicsShapeKind.h"
#include "Physics/RigidBodyComponent.h"
#include "Rendering/StaticMesh.h"
#include "Scene/Component.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <format>
#include <optional>
#include <tuple>
#include <utility>

namespace
{
	/** Returns true if every component of a place is a finite number. */
	bool IsFinite(const FVector& Vector)
	{
		return std::isfinite(Vector.x) && std::isfinite(Vector.y) && std::isfinite(Vector.z);
	}

	/**
	 * Returns the whole metres nearest to a place: the physics origin that a body there puts, a number that a person
	 * reads at a glance and from which every location measured keeps the bits that it had.
	 */
	FVector RoundToMetres(const FVector& Place)
	{
		return FVector(std::round(Place.x), std::round(Place.y), std::round(Place.z));
	}

	/**
	 * How far the length of a rotation may be from 1 for it to be given to a physics scene exactly as it is: further
	 * than rounding takes a rotation of unit length in single precision, some 1e-7, so that a rotation that the engine
	 * made of unit length reaches the scene to the bit, and far nearer than a plugin may take for a mistake (D-125).
	 */
	constexpr double UnitLengthTolerance = 1.0e-6;

	/**
	 * Returns a rotation of unit length, as a physics scene takes it, or nothing for one that has no length that can
	 * be made one. The length is taken in double precision, in which every rotation of finite components, not all of
	 * them zero, has one, as D-077 takes it: in single precision the squares of large components would add up to more
	 * than a float holds, and those of tiny ones to zero.
	 */
	std::optional<FQuat> MakeUnitRotation(const FQuat& Rotation)
	{
		const glm::dquat InDouble(Rotation);
		const double Length = glm::length(InDouble);
		if (!(std::isfinite(Length) && Length > 0.0))
		{
			return std::nullopt;
		}
		if (std::abs(Length - 1.0) <= UnitLengthTolerance)
		{
			return Rotation;
		}
		return FQuat(InDouble / Length);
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

void FPhysicsWorld::Step(WScene& Scene, double Seconds)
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
	// Last, so that what a component is told of finds every entity where the step put it, and what it does then, as
	// moving or destroying entities, comes after everything that the step did.
	TellTouches(Scene, Contacts);
}

void FPhysicsWorld::NoteUnseenMoves()
{
	for (std::pair<const int64, FBody>& Entry : Bodies)
	{
		FBody& Body = Entry.second;
		const WEntity* const Entity = Body.Entity.Get();
		if (Entity != nullptr && Body.Inputs.Motion == EBodyMotion::Dynamic &&
			IsMovedFromReadBack(Body, Entity->GetWorldTransform()))
		{
			Body.bWasMovedBeforeShift = true;
		}
	}
}

void FPhysicsWorld::ShiftOrigin(const FVector& Added)
{
	// Whole metres added to whole metres, exact while both and the sum are within 2^53 metres. The points of the
	// touches that are kept are not moved: a point is read only by the telling of the step that found the touch, and a
	// touch that is kept has been told of.
	if (Origin.has_value())
	{
		*Origin += Added;
	}

	// Read again, never moved by arithmetic: below a parent the entity's place is a sum of the parent's and the
	// child's, which after the shift can come out a step of double precision apart from the place moved by the shift,
	// and would then be taken for a move. A body noted as moved keeps its mark, which moves it in the next step
	// whatever was read back.
	for (std::pair<const int64, FBody>& Entry : Bodies)
	{
		FBody& Body = Entry.second;
		const WEntity* const Entity = Body.Entity.Get();
		if (Entity != nullptr && Body.Inputs.Motion == EBodyMotion::Dynamic)
		{
			Body.ReadBack = Entity->GetWorldTransform();
		}
	}
}

void FPhysicsWorld::RemoveBody(const WRigidBodyComponent& RigidBody)
{
	const auto Found = Bodies.find(RigidBody.GetId());
	if (Found == Bodies.end())
	{
		return;
	}
	PhysicsScene->RemoveBody(Found->second.Number);
	RigidBodyIdsByNumber.erase(Found->second.Number);
	Bodies.erase(Found);
}

bool FPhysicsWorld::CanMeasure(const FVector& Place) const
{
	return !Origin.has_value() || IsFinite(Place - *Origin);
}

std::optional<FPhysicsWorld::FRayHit> FPhysicsWorld::RayCast(
	const FVector& Start, const FVector3f& Direction, double MaxDistance) const
{
	WW_CHECKF(CanMeasure(Start),
		"A ray cannot be cast from ({}, {}, {}), which cannot be measured from the physics origin",
		Start.x,
		Start.y,
		Start.z);
	// Without an origin the game has made no body, and there is nothing to meet.
	if (PhysicsScene == nullptr || !Origin.has_value())
	{
		return std::nullopt;
	}
	const std::optional<FPhysicsRayHit> Hit = PhysicsScene->RayCast(Start - *Origin, Direction, MaxDistance);
	if (!Hit.has_value())
	{
		return std::nullopt;
	}
	const FBody& Body = GetBodyByNumber(Hit->Body);
	return FRayHit{Body.Entity.Get(), Hit->Point + *Origin, Hit->Normal};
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
	const std::optional<FPlacement> Placement = FindPlacement(RigidBody, World);
	if (!Placement.has_value())
	{
		return;
	}
	if (!Origin.has_value())
	{
		Origin = RoundToMetres(World.Location);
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
	Description.Location = Placement->Location;
	Description.Rotation = Placement->Rotation;
	Description.MassProperties = FPhysicsMassProperties::Compute(Mass, Shapes);
	Description.Shapes = std::move(Shapes);

	FBody Body;
	Body.Number = PhysicsScene->AddBody(Description);
	Body.Entity = RigidBody.GetOwner();
	Body.EntityId = Entity->GetId();
	Body.Inputs = ReadInputs(RigidBody, World.Scale);
	Body.Scale = World.Scale;
	Body.ReadBack = World;
	const bool bIsNewNumber = GivenNumbers.insert(Body.Number).second;
	WW_CHECKF(bIsNewNumber,
		"The physics scene gave a new body the number {}, which it gave a body of the game before",
		Body.Number);
	RigidBodyIdsByNumber.emplace(Body.Number, RigidBody.GetId());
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

bool FPhysicsWorld::IsMovedFromReadBack(const FBody& Body, const FTransform& World)
{
	return World.Location != Body.ReadBack.Location || World.Rotation != Body.ReadBack.Rotation;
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
		// entity back again after a move. A move that the origin's shift came after was noted before the shift, which
		// moved the entity again.
		const FTransform World = RigidBody->GetOwner()->GetWorldTransform();
		const bool bWasMoved = Body->bWasMovedBeforeShift || IsMovedFromReadBack(*Body, World);
		Body->bWasMovedBeforeShift = false;
		if (!bWasMoved)
		{
			continue;
		}
		const std::optional<FPlacement> Placement = FindPlacement(*RigidBody, World);
		if (Placement.has_value())
		{
			PhysicsScene->MoveBody(Body->Number, Placement->Location, Placement->Rotation);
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
		const std::optional<FPlacement> Placement = FindPlacement(*RigidBody, World);
		if (Placement.has_value())
		{
			PhysicsScene->SetKinematicTarget(Body->Number, Placement->Location, Placement->Rotation);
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

void FPhysicsWorld::TellTouches(WScene& Scene, const std::vector<FPhysicsContact>& Contacts)
{
	FTouches NewCollisions;
	FTouches NewTriggers;
	for (const FPhysicsContact& Contact : Contacts)
	{
		AddTouch(Contact.bInvolvesTrigger ? NewTriggers : NewCollisions, Contact);
	}

	std::vector<FTouchEvent> Events;
	CollectChanges(Triggers, NewTriggers, ETouchChange::TriggerLeft, Events);
	CollectChanges(Collisions, NewCollisions, ETouchChange::CollisionEnded, Events);
	CollectChanges(NewTriggers, Triggers, ETouchChange::TriggerEntered, Events);
	CollectChanges(NewCollisions, Collisions, ETouchChange::CollisionBegan, Events);
	// Kept before anything is told: a body that a component takes out of the physics when it is told is in no contact
	// of the next step, which ends its pairs then.
	Triggers = std::move(NewTriggers);
	Collisions = std::move(NewCollisions);

	const auto OrderOf = [](const FTouchEvent& Event)
	{
		const bool bIsBeginning =
			Event.Change == ETouchChange::TriggerEntered || Event.Change == ETouchChange::CollisionBegan;
		return std::tuple(
			bIsBeginning, Event.Touch.Sides[0].EntityId, Event.Touch.Sides[1].EntityId, Event.Numbers, Event.Change);
	};
	std::ranges::sort(Events,
		[&OrderOf](const FTouchEvent& First, const FTouchEvent& Second) { return OrderOf(First) < OrderOf(Second); });

	for (const FTouchEvent& Event : Events)
	{
		const FTouch& Touch = Event.Touch;
		TellSide(Scene, Event.Change, Touch.Sides[0], Touch.Sides[1], Touch.Point, Touch.Normal);
		TellSide(Scene, Event.Change, Touch.Sides[1], Touch.Sides[0], Touch.Point, -Touch.Normal);
	}
}

void FPhysicsWorld::AddTouch(FTouches& Touches, const FPhysicsContact& Contact) const
{
	WW_CHECKF(Contact.FirstBody != Contact.SecondBody,
		"The physics scene reported a contact of body {} with itself",
		Contact.FirstBody);
	const FBody& First = GetBodyByNumber(Contact.FirstBody);
	const FBody& Second = GetBodyByNumber(Contact.SecondBody);
	const std::pair<int64, int64> Numbers(
		std::min(Contact.FirstBody, Contact.SecondBody), std::max(Contact.FirstBody, Contact.SecondBody));
	if (Touches.contains(Numbers))
	{
		return;
	}

	// The normal is the way the second body of the contact pushes the first, and is turned round where the entity of
	// the second body is the one that a pair has first.
	const bool bIsFirstLower = First.EntityId < Second.EntityId;
	const FBody& Lower = bIsFirstLower ? First : Second;
	const FBody& Higher = bIsFirstLower ? Second : First;
	FTouch Touch;
	Touch.Sides[0] = FTouchSide{Lower.Entity, Lower.EntityId};
	Touch.Sides[1] = FTouchSide{Higher.Entity, Higher.EntityId};
	Touch.Point = Contact.Point + *Origin;
	Touch.Normal = bIsFirstLower ? Contact.Normal : -Contact.Normal;
	Touches.emplace(Numbers, std::move(Touch));
}

void FPhysicsWorld::CollectChanges(
	const FTouches& From, const FTouches& Without, ETouchChange Change, std::vector<FTouchEvent>& OutEvents)
{
	for (const auto& [Numbers, Touch] : From)
	{
		if (!Without.contains(Numbers))
		{
			OutEvents.push_back(FTouchEvent{Change, Numbers, Touch});
		}
	}
}

void FPhysicsWorld::TellSide(WScene& Scene,
	ETouchChange Change,
	const FTouchSide& Side,
	const FTouchSide& OtherSide,
	const FVector& Point,
	const FVector3f& Normal)
{
	const WEntity* const Entity = Side.Entity.Get();
	if (Entity == nullptr)
	{
		return;
	}

	// Gathered first and weakly, as what one component does when it is told may add or destroy components.
	std::vector<TWeakObjectPtr<WComponent>> Components;
	for (const TObjectPtr<WComponent>& Component : Entity->GetComponents())
	{
		if (Component != nullptr && Component->HasBegunPlay())
		{
			Components.emplace_back(Component);
		}
	}

	for (const TWeakObjectPtr<WComponent>& WeakComponent : Components)
	{
		// A component that a call before destroyed, alone or with its entity, is passed over. Nothing else ends the
		// play of a component during the telling: the end of the game is a fatal error from inside a callback.
		WComponent* const Component = WeakComponent.Get();
		if (Component == nullptr)
		{
			continue;
		}
		// Asked for every call, as a call before may have destroyed the other entity.
		WEntity* const Other = OtherSide.Entity.Get();
		switch (Change)
		{
			case ETouchChange::TriggerLeft:
				Scene.LeaveComponentTrigger(*Component, Other);
				break;
			case ETouchChange::CollisionEnded:
				Scene.EndComponentCollision(*Component, Other);
				break;
			case ETouchChange::TriggerEntered:
				Scene.EnterComponentTrigger(*Component, Other);
				break;
			case ETouchChange::CollisionBegan:
				Scene.BeginComponentCollision(*Component, Other, Point, Normal);
				break;
			default:
				WW_CHECKF(false, "A change of touch {} is not known", static_cast<int32>(Change));
				break;
		}
	}
}

FPhysicsWorld::FBody* FPhysicsWorld::FindBody(const WRigidBodyComponent& RigidBody)
{
	const auto Found = Bodies.find(RigidBody.GetId());
	return Found != Bodies.end() ? &Found->second : nullptr;
}

const FPhysicsWorld::FBody& FPhysicsWorld::GetBodyByNumber(int64 Number) const
{
	const auto FoundId = RigidBodyIdsByNumber.find(Number);
	WW_CHECKF(
		FoundId != RigidBodyIdsByNumber.end(), "The physics scene named body {}, which the game does not have", Number);
	const auto Found = Bodies.find(FoundId->second);
	WW_CHECKF(Found != Bodies.end(), "The body {} has no rigid body", Number);
	return Found->second;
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

std::optional<FPhysicsWorld::FPlacement> FPhysicsWorld::FindPlacement(
	const WRigidBodyComponent& RigidBody, const FTransform& World)
{
	// A place that is not finite stays so measured from the origin. One that is finite can still be further from the
	// origin than double precision holds, and is then as unplaced.
	const FVector Location = World.Location - (Origin.has_value() ? *Origin : RoundToMetres(World.Location));
	if (IsFinite(Location))
	{
		const std::optional<FQuat> Rotation = MakeUnitRotation(World.Rotation);
		if (Rotation.has_value())
		{
			return FPlacement{Location, *Rotation};
		}
	}
	if (UnplacedRigidBodies.insert(RigidBody.GetId()).second)
	{
		Warn(RigidBody,
			"its entity is not at a place that is finite in the world and measured from the physics origin, or is "
			"turned by a rotation without a length, and no body is made, moved or steered for it until it is placed");
	}
	return std::nullopt;
}

void FPhysicsWorld::Warn(const WComponent& Component, std::string_view Text)
{
	WW_LOG(LogPhysics, Warning, "{}: {}.", DescribeComponent(Component), Text);
}
