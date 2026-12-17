#pragma once

#include "CoreMinimal.h"

#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Object/WeakObjectPtr.h"
#include "Physics/BodyMotion.h"
#include "Physics/PhysicsShape.h"

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class IPhysicsScene;
class WComponent;
class WRigidBodyComponent;
class WScene;

/**
 * The physics of one game (D-122): what a scene that plays keeps from its BeginPlay to its EndPlay, between its rigid
 * bodies (WRigidBodyComponent) and the physics scene of its backend (IPhysicsScene), which nothing else speaks to.
 *
 * Its step comes after the ticks of every frame (WScene::StepFrame), and does six things in order:
 *  1. makes the bodies of the rigid bodies that have begun play and have none, in the order of the scene, from their
 *     motion, mass and colliders and the world scale of their entities as they are then, and warns once about a body
 *     whose rigid body, colliders or scale changed after it was made, which it does not change;
 *  2. moves the dynamic bodies whose entities something other than the physics moved since the last step, keeping
 *     their velocities;
 *  3. gives the kinematic bodies their entities' places as targets;
 *  4. gives the dynamic bodies the velocities, impulses and forces that their rigid bodies were given;
 *  5. lets the physics scene step;
 *  6. writes the place of every dynamic body to its entity, in the order of the scene, so that a parent is written
 *     before its child, and gives every rigid body its body's velocities.
 *
 * The physics origin, from which every location that the physics scene is given is measured, is the place of the
 * first body that the game makes, rounded to whole metres. A game without a backend makes no body, and warns once,
 * when its first rigid body takes part, that nothing moves.
 *
 * The rules, each warned about once in a game and never fatal: an entity's first rigid body is its body, and another
 * does nothing; a collider on an entity without a rigid body does nothing; a collider that makes no shape
 * (WColliderComponent::MakeShape), or that makes a mesh for a dynamic body, is left out of the body; a mass that is
 * not finite and above zero is taken as a kilogram; and no body is made, moved or steered for an entity that is not
 * at a finite place.
 */
class FPhysicsWorld
{
public:
	/**
	 * @param InPhysicsScene The physics scene that the game's backend made, or null for a game without a backend.
	 */
	explicit FPhysicsWorld(std::unique_ptr<IPhysicsScene> InPhysicsScene);

	/**
	 * Destroys the physics scene, with every body that is still in it. It touches no object, so that a scene that is
	 * collected while it plays can destroy its physics world in its BeginDestroy.
	 */
	~FPhysicsWorld();

	FPhysicsWorld(const FPhysicsWorld&) = delete;
	FPhysicsWorld& operator=(const FPhysicsWorld&) = delete;

	/**
	 * Plays the physics of one frame of a scene: the six things that the class comment names.
	 *
	 * @param Scene The scene whose game this is, after its components ticked in the frame.
	 * @param Seconds How long the frame is, finite and above zero.
	 */
	void Step(const WScene& Scene, double Seconds);

	/** Takes the body of a rigid body out of the physics scene, if it has one. */
	void RemoveBody(const WRigidBodyComponent& RigidBody);

	/**
	 * Returns how a warning of the physics names a component: "Entity 'Crate', WBoxColliderComponent 7", or
	 * "WRigidBodyComponent 6, which belongs to no entity".
	 */
	static std::string DescribeComponent(const WComponent& Component);

private:
	/**
	 * What a collider gives a body, as it is compared from one step to the next. Numbers that a shape is not made of
	 * yet are compared as their bits, so that a value that is not a number is the same as itself.
	 */
	struct FColliderInputs
	{
		/** The identifier of the collider. */
		int64 Id = 0;

		/** For a collider of any kind but a mesh: the shape that it makes, which costs little to make. */
		std::optional<FPhysicsShape> Shape;

		/** For a collider of any kind but a mesh that makes no shape: why. */
		std::string Problem;

		/**
		 * For a mesh collider, whose shape is a copy of its mesh and costs too much to make in every step: the mesh,
		 * the version of its geometry, and the bits of its offset, friction and restitution, and whether it is a
		 * trigger.
		 */
		FWeakObjectPtr Mesh;
		uint64 MeshGeometryVersion = 0;
		std::array<uint32, 5> MeshValueBits{};
		bool bIsMeshTrigger = false;

		bool operator==(const FColliderInputs& Other) const = default;
	};

	/** What a body is made from, besides the scale of its entity. */
	struct FBodyInputs
	{
		/** The motion of the rigid body. */
		EBodyMotion Motion = EBodyMotion::Dynamic;

		/** The bits of the mass of the rigid body. */
		uint32 MassBits = 0;

		/** The colliders of the entity, in the order of its components, at the scale that the body was made at. */
		std::vector<FColliderInputs> Colliders;

		bool operator==(const FBodyInputs& Other) const = default;
	};

	/** The body of a rigid body. */
	struct FBody
	{
		/** The number by which the physics scene names the body. */
		int64 Number = 0;

		/** What the body was made from. */
		FBodyInputs Inputs;

		/** The world scale of the entity when the body was made. */
		FVector3f Scale = FVector3f(1.0f);

		/**
		 * The world transform of the entity as it was read when the body was made, and, for a dynamic body, as it was
		 * read back right after the body's place was last written to the entity: never the value written, which the
		 * entity may hold a little apart from below a parent. Only a dynamic body's is compared (step 2).
		 */
		FTransform ReadBack;

		/** True once the game has warned that what the body was made from changed. */
		bool bHasWarnedOfChange = false;
	};

	/**
	 * Returns the rigid bodies of a scene that have begun play and are the first of their entities, in the order of
	 * the scene. Drops the forces and impulses that every other rigid body was given, and, with a backend, warns once
	 * about each such rigid body and each collider that has begun play on an entity without a rigid body.
	 */
	std::vector<WRigidBodyComponent*> GatherRigidBodies(const WScene& Scene);

	/** Step 1: makes the bodies that are missing, and warns once about each body whose inputs changed. */
	void MakeBodies(const std::vector<WRigidBodyComponent*>& RigidBodies);

	/** Makes the body of a rigid body, unless its entity is not at a finite place. */
	void MakeBody(const WRigidBodyComponent& RigidBody);

	/** Warns once if what a body would be made from now is not what it was made from. */
	static void WarnOfChange(const WRigidBodyComponent& RigidBody, FBody& Body);

	/** Step 2: moves the dynamic bodies whose entities were moved by something other than the physics. */
	void MoveMovedBodies(const std::vector<WRigidBodyComponent*>& RigidBodies);

	/** Step 3: gives every kinematic body its entity's place as a target. */
	void SetKinematicTargets(const std::vector<WRigidBodyComponent*>& RigidBodies);

	/**
	 * Step 4: gives every dynamic body what its rigid body was given. What a static or kinematic body's rigid body
	 * was given is dropped, and so is every force that no body takes; the impulses and velocities of a rigid body
	 * without a body are kept for it.
	 */
	void GiveInputs(const std::vector<WRigidBodyComponent*>& RigidBodies);

	/** Step 6: writes where the dynamic bodies are to their entities, and every body's velocities to its rigid body. */
	void WriteBodies(const std::vector<WRigidBodyComponent*>& RigidBodies);

	/** Returns the body of a rigid body, or null if it has none. */
	FBody* FindBody(const WRigidBodyComponent& RigidBody);

	/**
	 * Returns what a body of a rigid body would be made from now, with the colliders at a scale.
	 *
	 * @param Scale The world scale of the entity that the colliders are read at.
	 */
	static FBodyInputs ReadInputs(const WRigidBodyComponent& RigidBody, const FVector3f& Scale);

	/**
	 * Returns true if a world transform of the entity of a rigid body is at a finite place, and warns once in a game
	 * for the rigid body otherwise.
	 */
	bool IsPlaced(const WRigidBodyComponent& RigidBody, const FTransform& World);

	/** Logs a warning about a component to LogPhysics, after DescribeComponent's words for it. */
	static void Warn(const WComponent& Component, std::string_view Text);

	/** The physics scene of the backend, or null for a game without one. */
	std::unique_ptr<IPhysicsScene> PhysicsScene;

	/** The place from which the physics scene measures locations: chosen when the first body is made. */
	std::optional<FVector> Origin;

	/** The bodies of the game, by the identifiers of their rigid bodies. */
	std::unordered_map<int64, FBody> Bodies;

	/** The rigid bodies that were warned about as not the first of their entities. */
	std::unordered_set<int64> ExtraRigidBodies;

	/** The colliders that were warned about as on an entity without a rigid body. */
	std::unordered_set<int64> LoneColliders;

	/** The rigid bodies that were warned about as on an entity that is not at a finite place. */
	std::unordered_set<int64> UnplacedRigidBodies;

	/** True once a game without a backend has warned that its rigid bodies do not move. */
	bool bHasWarnedOfNoBackend = false;
};
