#include "ChronoPhysicsScene.h"

#include "ChronoConversions.h"
#include "Physics/PhysicsBackend.h"
#include "Physics/PhysicsBodyDescription.h"
#include "Physics/PhysicsBodyState.h"
#include "Physics/PhysicsContact.h"
#include "Physics/PhysicsMassProperties.h"
#include "Physics/PhysicsRayHit.h"
#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsShapeKind.h"

#include <chrono/collision/ChCollisionModel.h>
#include <chrono/collision/ChCollisionShape.h>
#include <chrono/collision/ChCollisionShapeBox.h>
#include <chrono/collision/ChCollisionShapeSphere.h>
#include <chrono/collision/ChCollisionSystem.h>
#include <chrono/core/ChFrame.h>
#include <chrono/core/ChFrameMoving.h>
#include <chrono/core/ChTypes.h>
#include <chrono/core/ChVector3.h>
#include <chrono/physics/ChBodyAuxRef.h>
#include <chrono/physics/ChContactMaterialNSC.h>
#include <chrono/physics/ChSystemNSC.h>
#include <glm/gtc/quaternion.hpp>

#include <cmath>
#include <memory>
#include <utility>

namespace
{
	/**
	 * How far outside its shapes a body's collision model finds contacts, in metres: the envelope that Chrono suggests,
	 * which ChSystemNSC's constructor sets as the default of every model of the process.
	 */
	constexpr float CollisionEnvelope = 0.03f;

	/**
	 * How far inside its shapes a body's collision model keeps its margin, in metres: the safe margin that Chrono
	 * suggests, which rounds a box's edges and corners by as much.
	 */
	constexpr float CollisionSafeMargin = 0.01f;

	/** Tells ChBody::AccumulateForce that a force and the point that it acts at are along the world's axes. */
	constexpr bool bIsAlongBodyAxes = false;

	/** How far the length of a rotation may be from 1, which is further than rounding takes one of unit length. */
	constexpr float RotationLengthTolerance = 1.0e-4f;

	/** Returns whether every element of a vector is finite. */
	bool IsFinite(const FVector& Vector)
	{
		return std::isfinite(Vector.x) && std::isfinite(Vector.y) && std::isfinite(Vector.z);
	}

	/** Returns whether every element of a vector is finite. */
	bool IsFinite(const FVector3f& Vector)
	{
		return std::isfinite(Vector.x) && std::isfinite(Vector.y) && std::isfinite(Vector.z);
	}

	/** Returns whether a rotation is finite and of unit length. */
	bool IsRotation(const FQuat& Rotation)
	{
		const bool bIsFinite = std::isfinite(Rotation.w) && std::isfinite(Rotation.x) && std::isfinite(Rotation.y) &&
			std::isfinite(Rotation.z);
		return bIsFinite && std::abs(glm::length(Rotation) - 1.0f) <= RotationLengthTolerance;
	}

	/** Returns whether a number is finite and above zero. */
	bool IsAboveZero(double Value)
	{
		return std::isfinite(Value) && Value > 0.0;
	}

	/**
	 * Checks a place and a rotation that the scene is given, which is a fatal error where the place is not finite or
	 * the rotation not finite and of unit length: Chrono checks nothing that it is given.
	 */
	void CheckPlacement(const FVector& Location, const FQuat& Rotation)
	{
		WW_CHECKF(IsFinite(Location) && IsRotation(Rotation),
			"A physics body cannot be put at ({}, {}, {}), turned by ({}, {}, {}, {}): a place has to be finite and a "
			"rotation finite and of unit length",
			Location.x,
			Location.y,
			Location.z,
			Rotation.w,
			Rotation.x,
			Rotation.y,
			Rotation.z);
	}

	/** Checks a force, an impulse or a velocity that the scene is given, which is a fatal error if it is not finite. */
	void CheckVector(const FVector3f& Vector)
	{
		WW_CHECKF(IsFinite(Vector),
			"A physics body cannot be pushed, or set moving, by ({}, {}, {}): the vector has to be finite",
			Vector.x,
			Vector.y,
			Vector.z);
	}

	/**
	 * Checks the description of a body as the interface promises it (IPhysicsScene::AddBody), which is a fatal error
	 * where it breaks the promise: Chrono would take a mass of 0 for an inverse mass of 1e32, and a size or a value
	 * that is not finite for a number.
	 */
	void CheckDescription(const FPhysicsBodyDescription& Description)
	{
		CheckPlacement(Description.Location, Description.Rotation);
		const bool bIsDynamic = Description.Motion == EBodyMotion::Dynamic;
		if (bIsDynamic)
		{
			const FPhysicsMassProperties& MassProperties = Description.MassProperties;
			const FVector& Diagonal = MassProperties.InertiaDiagonal;
			const bool bHasMass = IsAboveZero(MassProperties.Mass) && IsFinite(MassProperties.CenterOfMass) &&
				IsAboveZero(Diagonal.x) && IsAboveZero(Diagonal.y) && IsAboveZero(Diagonal.z) &&
				IsFinite(MassProperties.InertiaOffDiagonal);
			WW_CHECKF(bHasMass,
				"A dynamic physics body needs a mass, a centre of mass and an inertia that are finite, with a mass and "
				"moments of inertia above zero: its mass is {}",
				MassProperties.Mass);
		}
		for (const FPhysicsShape& Shape : Description.Shapes)
		{
			WW_CHECKF(
				!bIsDynamic || Shape.Kind != EPhysicsShapeKind::Mesh, "A dynamic physics body cannot have a mesh");
			// Only boxes and balls are given to Chrono (CanCollide), so only their sizes are looked at.
			const bool bIsBox = Shape.Kind == EPhysicsShapeKind::Box;
			const bool bIsBall = Shape.Kind == EPhysicsShapeKind::Sphere;
			const FVector3f& HalfExtents = Shape.HalfExtents;
			const bool bHasBoxSize =
				IsAboveZero(HalfExtents.x) && IsAboveZero(HalfExtents.y) && IsAboveZero(HalfExtents.z);
			const bool bHasSize = (!bIsBox || bHasBoxSize) && (!bIsBall || IsAboveZero(Shape.Radius));
			const bool bHasSurface = std::isfinite(Shape.Friction) && Shape.Friction >= 0.0f &&
				Shape.Restitution >= 0.0f && Shape.Restitution <= 1.0f;
			WW_CHECKF(bHasSize && IsFinite(Shape.Offset) && bHasSurface,
				"A physics shape needs sizes that are finite and above zero, an offset that is finite, a friction that "
				"is finite and not below zero, and a restitution from 0 to 1");
		}
	}

	/** Returns Chrono's frame of a place and a rotation of the engine. */
	chrono::ChFramed MakeFrame(const FVector& Location, const FQuat& Rotation)
	{
		return chrono::ChFramed(
			FChronoConversions::ToChronoVector(Location), FChronoConversions::ToChronoQuaternion(Rotation));
	}

	/** Makes the material of a shape, with its friction and restitution. */
	std::shared_ptr<chrono::ChContactMaterialNSC> MakeMaterial(const FPhysicsShape& Shape)
	{
		const std::shared_ptr<chrono::ChContactMaterialNSC> Material =
			chrono_types::make_shared<chrono::ChContactMaterialNSC>();
		// Both the static and the sliding friction; a contact with non-smooth contacts uses the static one.
		Material->SetFriction(Shape.Friction);
		Material->SetRestitution(Shape.Restitution);
		return Material;
	}

	/** Makes Chrono's shape of a box or a ball, with a material of its own. */
	std::shared_ptr<chrono::ChCollisionShape> MakeCollisionShape(const FPhysicsShape& Shape)
	{
		switch (Shape.Kind)
		{
			case EPhysicsShapeKind::Box:
			{
				// Whole lengths along X, Y and Z, in that order. Never a ChBox made of three lengths, whose constructor
				// takes the third for X.
				const FVector3f Lengths = Shape.HalfExtents * 2.0f;
				return chrono_types::make_shared<chrono::ChCollisionShapeBox>(
					MakeMaterial(Shape), Lengths.x, Lengths.y, Lengths.z);
			}
			case EPhysicsShapeKind::Sphere:
				return chrono_types::make_shared<chrono::ChCollisionShapeSphere>(MakeMaterial(Shape), Shape.Radius);
			case EPhysicsShapeKind::Capsule:
			case EPhysicsShapeKind::Mesh:
			default:
				WW_CHECKF(false, "ChronoPhysics makes no shape of the kind {}", static_cast<int32>(Shape.Kind));
				return nullptr;
		}
	}
}

int64 FChronoPhysicsScene::AddBody(const FPhysicsBodyDescription& Description)
{
	CheckDescription(Description);
	const std::shared_ptr<chrono::ChBodyAuxRef> ChronoBody = chrono_types::make_shared<chrono::ChBodyAuxRef>();
	FBody Body;
	Body.Motion = Description.Motion;
	Body.ChronoBody = ChronoBody;

	if (Description.Motion == EBodyMotion::Dynamic)
	{
		const FPhysicsMassProperties& MassProperties = Description.MassProperties;
		ChronoBody->SetMass(MassProperties.Mass);
		ChronoBody->SetInertia(FChronoConversions::ToChronoInertia(MassProperties));
		// The centre of mass is placed against the reference frame, the body's origin, before the reference frame is
		// placed in the world, which then carries the centre of mass along.
		ChronoBody->SetFrameCOMToRef(chrono::ChFramed(FChronoConversions::ToChronoVector(MassProperties.CenterOfMass)));
		Body.ForceAccumulator = ChronoBody->AddAccumulator();
	}
	else
	{
		// Chrono's solver leaves a fixed body where it is. A kinematic body is put at its targets (Step).
		ChronoBody->SetFixed(true);
	}
	ChronoBody->SetFrameRefToAbs(MakeFrame(Description.Location, Description.Rotation));

	// A model takes its envelope and margin from statics of the process, which every system's constructor sets, so
	// each model is given its own, before its shapes.
	const std::shared_ptr<chrono::ChCollisionModel> Model = chrono_types::make_shared<chrono::ChCollisionModel>();
	Model->SetEnvelope(CollisionEnvelope);
	Model->SetSafeMargin(CollisionSafeMargin);
	for (const FPhysicsShape& Shape : Description.Shapes)
	{
		if (CanCollide(Shape))
		{
			Model->AddShape(
				MakeCollisionShape(Shape), chrono::ChFramed(FChronoConversions::ToChronoVector(Shape.Offset)));
		}
	}
	// A body collides only once it is told to. A model without shapes, as of a body whose colliders all collide with
	// nothing, is kept out of the world of Bullet by Chrono (ChCollisionSystemBullet::Add), and meets nothing.
	ChronoBody->AddCollisionModel(Model);
	ChronoBody->EnableCollision(true);

	chrono::ChSystemNSC& ChronoSystem = System.GetSystem();
	ChronoSystem.AddBody(ChronoBody);
	// A system gives its collision system its bodies at its first step only, so a body that is made later is given to
	// it here. The first step binds every body again, which does nothing to one that is bound.
	ChronoSystem.GetCollisionSystem()->BindItem(ChronoBody);

	++LastBody;
	Bodies.emplace(LastBody, std::move(Body));
	return LastBody;
}

void FChronoPhysicsScene::RemoveBody(int64 Body)
{
	// Chrono removes only a body that its system has, and checks that in Debug alone, so only a body of this scene is
	// removed.
	System.GetSystem().RemoveBody(FindBody(Body).ChronoBody);
	Bodies.erase(Body);
}

void FChronoPhysicsScene::MoveBody(int64 Body, const FVector& Location, const FQuat& Rotation)
{
	chrono::ChBodyAuxRef& ChronoBody = *FindBody(Body).ChronoBody;
	CheckPlacement(Location, Rotation);
	// Chrono keeps how a body turns as the rate at which its rotation changes, which a new rotation would turn too.
	const chrono::ChVector3d AngularVelocity = ChronoBody.GetAngVelParent();
	ChronoBody.SetFrameRefToAbs(MakeFrame(Location, Rotation));
	ChronoBody.SetAngVelParent(AngularVelocity);
}

void FChronoPhysicsScene::SetKinematicTarget(int64 Body, const FVector& Location, const FQuat& Rotation)
{
	FBody& Moved = FindBody(Body);
	CheckPlacement(Location, Rotation);
	if (Moved.Motion == EBodyMotion::Kinematic)
	{
		Moved.Target = FTransform{Location, Rotation, FVector3f(1.0f)};
	}
}

void FChronoPhysicsScene::AddForce(int64 Body, const FVector3f& Force)
{
	FBody& Pushed = FindBody(Body);
	CheckVector(Force);
	if (Pushed.Motion == EBodyMotion::Dynamic)
	{
		chrono::ChBodyAuxRef& ChronoBody = *Pushed.ChronoBody;
		// At the centre of mass, where a force turns nothing. Chrono adds what the accumulator holds to every sub-step
		// of the next step, until Step empties it.
		ChronoBody.AccumulateForce(
			Pushed.ForceAccumulator, FChronoConversions::ToChronoVector(Force), ChronoBody.GetPos(), bIsAlongBodyAxes);
	}
}

void FChronoPhysicsScene::AddImpulse(int64 Body, const FVector3f& Impulse)
{
	FBody& Pushed = FindBody(Body);
	CheckVector(Impulse);
	if (Pushed.Motion == EBodyMotion::Dynamic)
	{
		// Chrono has no impulses: a blow at the centre of mass changes its velocity by the impulse over the mass.
		chrono::ChBodyAuxRef& ChronoBody = *Pushed.ChronoBody;
		ChronoBody.SetPosDt(ChronoBody.GetPosDt() + FChronoConversions::ToChronoVector(Impulse) / ChronoBody.GetMass());
	}
}

void FChronoPhysicsScene::SetLinearVelocity(int64 Body, const FVector3f& Velocity)
{
	FBody& Moved = FindBody(Body);
	CheckVector(Velocity);
	if (Moved.Motion == EBodyMotion::Dynamic)
	{
		// The velocity of the centre of mass, which is what Chrono's body is.
		Moved.ChronoBody->SetPosDt(FChronoConversions::ToChronoVector(Velocity));
	}
}

void FChronoPhysicsScene::SetAngularVelocity(int64 Body, const FVector3f& Velocity)
{
	FBody& Moved = FindBody(Body);
	CheckVector(Velocity);
	if (Moved.Motion == EBodyMotion::Dynamic)
	{
		Moved.ChronoBody->SetAngVelParent(FChronoConversions::ToChronoVector(Velocity));
	}
}

FPhysicsBodyState FChronoPhysicsScene::GetBodyState(int64 Body) const
{
	const chrono::ChBodyAuxRef& ChronoBody = *FindBody(Body).ChronoBody;
	// The reference frame is the body's origin; Chrono's body itself is its centre of mass.
	const chrono::ChFrameMoving<double>& Origin = ChronoBody.GetFrameRefToAbs();
	FPhysicsBodyState State;
	State.Location = FChronoConversions::ToLocation(Origin.GetPos());
	State.Rotation = FChronoConversions::ToQuat(Origin.GetRot());
	State.LinearVelocity = FChronoConversions::ToVector3f(ChronoBody.GetPosDt());
	State.AngularVelocity = FChronoConversions::ToVector3f(ChronoBody.GetAngVelParent());
	return State;
}

void FChronoPhysicsScene::Step(double Seconds, std::vector<FPhysicsContact>& OutContacts)
{
	WW_CHECKF(std::isfinite(Seconds) && Seconds > 0.0,
		"A physics step has to last a finite time above zero, not {}",
		Seconds);

	for (std::pair<const int64, FBody>& Entry : Bodies)
	{
		FBody& Body = Entry.second;
		if (Body.Target.has_value())
		{
			Body.ChronoBody->SetFrameRefToAbs(MakeFrame(Body.Target->Location, Body.Target->Rotation));
			Body.Target.reset();
		}
	}

	// Chrono works out the forces on a body again only in a sub-step that has contacts, or after it is told that
	// something changed. Forces, places and velocities may have changed since the last step, and a body that falls
	// through the air would otherwise be pushed by the forces of the step before.
	chrono::ChSystemNSC& ChronoSystem = System.GetSystem();
	ChronoSystem.ForceUpdate();
	System.Step(Seconds);

	// A force lasts one step, and Chrono never empties an accumulator by itself.
	for (std::pair<const int64, FBody>& Entry : Bodies)
	{
		FBody& Body = Entry.second;
		if (Body.Motion == EBodyMotion::Dynamic)
		{
			Body.ChronoBody->EmptyAccumulator(Body.ForceAccumulator);
		}
	}

	OutContacts.clear();
}

std::optional<FPhysicsRayHit> FChronoPhysicsScene::RayCast([[maybe_unused]] const FVector& Start,
	[[maybe_unused]] const FVector3f& Direction,
	[[maybe_unused]] double MaxDistance) const
{
	// Rays are cast from D-126 on; until then a ray meets nothing.
	return std::nullopt;
}

FChronoPhysicsScene::FBody& FChronoPhysicsScene::FindBody(int64 Body)
{
	const auto Found = Bodies.find(Body);
	WW_CHECKF(Found != Bodies.end(), "The physics scene has no body {}", Body);
	return Found->second;
}

const FChronoPhysicsScene::FBody& FChronoPhysicsScene::FindBody(int64 Body) const
{
	const auto Found = Bodies.find(Body);
	WW_CHECKF(Found != Bodies.end(), "The physics scene has no body {}", Body);
	return Found->second;
}

bool FChronoPhysicsScene::CanCollide(const FPhysicsShape& Shape)
{
	// A trigger only says what touches it, which a step does not report yet, so it is left out and touches nothing.
	if (Shape.bIsTrigger)
	{
		return false;
	}
	switch (Shape.Kind)
	{
		case EPhysicsShapeKind::Box:
		case EPhysicsShapeKind::Sphere:
			return true;
		case EPhysicsShapeKind::Capsule:
			if (!bHasWarnedOfCapsules)
			{
				bHasWarnedOfCapsules = true;
				WW_LOG(LogPhysics,
					Warning,
					"ChronoPhysics collides boxes and spheres, and not yet capsules: the capsule colliders "
					"of this game collide with nothing");
			}
			return false;
		case EPhysicsShapeKind::Mesh:
			if (!bHasWarnedOfMeshes)
			{
				bHasWarnedOfMeshes = true;
				WW_LOG(LogPhysics,
					Warning,
					"ChronoPhysics collides boxes and spheres, and not yet meshes: the mesh colliders of this game "
					"collide with nothing");
			}
			return false;
		default:
			WW_CHECKF(false, "ChronoPhysics does not know the kind of shape {}", static_cast<int32>(Shape.Kind));
			return false;
	}
}
