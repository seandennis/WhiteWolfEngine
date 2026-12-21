#pragma once

#include "CoreMinimal.h"

#include "Math/Quat.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Object/WeakObjectPtr.h"
#include "Physics/BodyMotion.h"
#include "Physics/PhysicsShape.h"

#include <array>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

class IPhysicsScene;
class WComponent;
class WEntity;
class WRigidBodyComponent;
class WScene;
struct FPhysicsContact;

/**
 * The physics of one game (D-122): what a scene that plays keeps from its BeginPlay to its EndPlay, between its rigid
 * bodies (WRigidBodyComponent) and the physics scene of its backend (IPhysicsScene), which nothing else speaks to.
 *
 * Its step comes after the ticks of every frame (WScene::StepFrame), and does seven things in order:
 *  1. makes the bodies of the rigid bodies that have begun play and have none, in the order of the scene, from their
 *     motion, mass and colliders and the world scale of their entities as they are then, and warns once about a body
 *     whose rigid body, colliders or scale changed after it was made, which it does not change;
 *  2. moves the dynamic bodies whose entities something other than the physics moved since the last step, keeping
 *     their velocities;
 *  3. gives the kinematic bodies their entities' places as targets;
 *  4. gives the dynamic bodies the velocities, impulses and forces that their rigid bodies were given;
 *  5. lets the physics scene step;
 *  6. writes the place of every dynamic body to its entity, in the order of the scene, so that a parent is written
 *     before its child, and gives every rigid body its body's velocities;
 *  7. tells the components of the entities whose bodies began or stopped touching what happened (D-123).
 *
 * What touches is kept as two sets of pairs of bodies, which the contacts of each step make anew: a pair touches
 * through a trigger while a contact that involves a trigger joins its bodies (FPhysicsContact::bInvolvesTrigger), and
 * collides while a contact without one does, so that one pair can do both. A pair that is in a set after a step and
 * was not after the step before begins; one that was and is not, because its bodies parted or one of them was taken
 * out of the physics, ends. The ends come first, then the beginnings, each in the order of the pairs, by the lower
 * identifier of their two entities and then by the higher, and for one pair the trigger before the collision. Of a
 * pair, the entity with the lower identifier is told first, each of its components that has begun play in the order
 * of the entity, and then the other. Every call goes through weak references, so that an entity or component that a
 * call before it destroyed is not called, and the other entity is given as null from then on.
 *
 * The physics origin, from which every location that the physics scene is given is measured, is the place of the
 * first body that the game makes, rounded to whole metres. A game without a backend makes no body, and warns once,
 * when its first rigid body takes part, that nothing moves.
 *
 * The rules, each warned about once in a game and never fatal: an entity's first rigid body is its body, and another
 * does nothing; a collider on an entity without a rigid body does nothing; a collider that makes no shape
 * (WColliderComponent::MakeShape), or that makes a mesh for a dynamic body, is left out of the body; a mass that is
 * not finite and above zero is taken as a kilogram; and no body is made, moved or steered for an entity that is not
 * at a finite place, or at none that is finite measured from the physics origin, or whose rotation has no length.
 *
 * A physics scene is given every rotation of unit length (IPhysicsScene): the world rotation of an entity below a
 * parent is of unit length already, but that of an entity at the root is what it was given, which a script that turns
 * it by multiplying small turns lets drift. One that is further from unit length than rounding takes a rotation is
 * made of unit length in double precision, and one that is not is given as it is, to the bit. What is compared with
 * what was read back is the entity's own rotation.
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

	/** Where a ray through the physics meets a body first, in the world (RayCast). */
	struct FRayHit
	{
		/** The entity whose body the ray meets, or null where it is being destroyed and its body is still there. */
		WEntity* Entity = nullptr;

		/** Where the ray meets the body, in the world. */
		FVector Point = FVector(0.0);

		/** Which way the surface faces there, towards where the ray comes from. */
		FVector3f Normal = FVector3f(0.0f, 1.0f, 0.0f);
	};

	/**
	 * Plays the physics of one frame of a scene: the seven things that the class comment names.
	 *
	 * @param Scene The scene whose game this is, after its components ticked in the frame.
	 * @param Seconds How long the frame is, finite and above zero.
	 */
	void Step(WScene& Scene, double Seconds);

	/**
	 * Notes the dynamic bodies whose entities something other than the physics moved since the last step, by the
	 * comparison of step 2, before the scene moves its origin (WScene::SetWorldOrigin): the shift, which moves every
	 * entity, would hide that, and the next step moves those bodies to their entities as it would have without it.
	 */
	void NoteUnseenMoves();

	/**
	 * Moves the physics with a scene whose origin moved, after its roots were moved (D-130): the physics origin, if the
	 * game has made a body, by the metres added to every place of the scene; and what was read back from the entity of
	 * every dynamic body, read again, as below a parent the entity's place is a sum that comes out in the last bit
	 * apart from one moved by arithmetic. The physics scene is told nothing: of a place that comes out of the move
	 * exact it is given the number that it would have been given, within the limits that D-130 names, as the bodies and
	 * the physics origin move by the same whole metres. The origin is not brought nearer the bodies.
	 *
	 * @param Added What was added to every place of the scene, whole sectors of metres.
	 */
	void ShiftOrigin(const FVector& Added);

	/**
	 * Takes the body of a rigid body out of the physics scene, if it has one. The pairs of bodies that it is one of end
	 * in the next step, as the physics scene reports it in no contact from now on.
	 */
	void RemoveBody(const WRigidBodyComponent& RigidBody);

	/**
	 * Returns true if a place in the world, finite, is finite also measured from the physics origin, as every place
	 * that the physics scene is given has to be, or if the game has made no body yet. Two finite places can be further
	 * apart than double precision holds, as 1e308 metres is from -1e308.
	 */
	bool CanMeasure(const FVector& Place) const;

	/**
	 * Returns where a ray first meets a body, as the physics scene says, or nothing in a game without a backend or
	 * before the game has made a body.
	 *
	 * @param Start Where the ray begins, in the world, finite, and finite measured from the physics origin
	 * (CanMeasure): a fatal error otherwise.
	 * @param Direction Which way the ray goes, of unit length.
	 * @param MaxDistance How far along the ray to look, finite and above zero.
	 */
	std::optional<FRayHit> RayCast(const FVector& Start, const FVector3f& Direction, double MaxDistance) const;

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

		/** The entity of the rigid body, and its identifier, which the contacts and rays of the body are given to. */
		TWeakObjectPtr<WEntity> Entity;
		int64 EntityId = 0;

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

		/**
		 * True where a dynamic body's entity had been moved by something other than the physics when the scene's origin
		 * moved (NoteUnseenMoves), until the next step moves the body to it (step 2).
		 */
		bool bWasMovedBeforeShift = false;

		/** True once the game has warned that what the body was made from changed. */
		bool bHasWarnedOfChange = false;
	};

	/** One of the two entities of a pair of bodies that touch. */
	struct FTouchSide
	{
		/** The entity whose body it is. */
		TWeakObjectPtr<WEntity> Entity;

		/** The identifier of the entity, which orders the pairs also once the entity is destroyed. */
		int64 EntityId = 0;
	};

	/** Two bodies that touch, through a trigger or otherwise, as the step after which they touched reported them. */
	struct FTouch
	{
		/** The two entities, that with the lower identifier first. */
		std::array<FTouchSide, 2> Sides;

		/** Where the bodies touched, in the world: the first point of the pair that the step reported. */
		FVector Point = FVector(0.0);

		/** The direction in which the second side pushes the first there, of unit length. */
		FVector3f Normal = FVector3f(0.0f, 1.0f, 0.0f);
	};

	/** Pairs of bodies that touch, by their numbers, the lower first. */
	using FTouches = std::map<std::pair<int64, int64>, FTouch>;

	/** What step 7 tells the components of a pair, in the order in which it is told of one pair. */
	enum class ETouchChange : uint8
	{
		TriggerLeft,
		CollisionEnded,
		TriggerEntered,
		CollisionBegan,
	};

	/** A change of one pair that step 7 tells the components of its entities. */
	struct FTouchEvent
	{
		ETouchChange Change = ETouchChange::TriggerLeft;
		std::pair<int64, int64> Numbers;
		FTouch Touch;
	};

	/**
	 * Returns the rigid bodies of a scene that have begun play and are the first of their entities, in the order of
	 * the scene. Drops the forces and impulses that every other rigid body was given, and, with a backend, warns once
	 * about each such rigid body and each collider that has begun play on an entity without a rigid body.
	 */
	std::vector<WRigidBodyComponent*> GatherRigidBodies(const WScene& Scene);

	/** Step 1: makes the bodies that are missing, and warns once about each body whose inputs changed. */
	void MakeBodies(const std::vector<WRigidBodyComponent*>& RigidBodies);

	/**
	 * Makes the body of a rigid body, unless its entity is not placed (FindPlacement). A number that the physics
	 * scene gave a body of the game before, also one that has been taken out since, is a fatal error: the scene broke
	 * its contract.
	 */
	void MakeBody(const WRigidBodyComponent& RigidBody);

	/** Warns once if what a body would be made from now is not what it was made from. */
	static void WarnOfChange(const WRigidBodyComponent& RigidBody, FBody& Body);

	/** Returns true if the entity of a dynamic body is elsewhere than what was read back from it (step 2). */
	static bool IsMovedFromReadBack(const FBody& Body, const FTransform& World);

	/**
	 * Step 2: moves the dynamic bodies whose entities were moved by something other than the physics, also those that
	 * were noted as moved when the scene's origin moved.
	 */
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

	/**
	 * Step 7: makes the two sets of pairs anew from the contacts of the step, and tells the components of the pairs
	 * that ended and began. A contact that names a body that the game does not have, or the same body twice, is a
	 * fatal error: the physics scene broke its contract.
	 */
	void TellTouches(WScene& Scene, const std::vector<FPhysicsContact>& Contacts);

	/** Adds a contact to the pairs of a set, unless its pair has a point already. */
	void AddTouch(FTouches& Touches, const FPhysicsContact& Contact) const;

	/** Adds to OutEvents a change for every pair that is in From and not in Without. */
	static void CollectChanges(
		const FTouches& From, const FTouches& Without, ETouchChange Change, std::vector<FTouchEvent>& OutEvents);

	/**
	 * Tells the components of one side of a pair of a change, each that has begun play, in the order of the entity.
	 * Does nothing if the side's entity has been destroyed.
	 *
	 * @param Normal The direction in which the other side pushes this one, for a collision that began.
	 */
	static void TellSide(WScene& Scene,
		ETouchChange Change,
		const FTouchSide& Side,
		const FTouchSide& OtherSide,
		const FVector& Point,
		const FVector3f& Normal);

	/** Returns the body of a rigid body, or null if it has none. */
	FBody* FindBody(const WRigidBodyComponent& RigidBody);

	/**
	 * Returns the body that the physics scene names by a number. A number of no body of the game is a fatal error: the
	 * physics scene reports only the bodies that it has.
	 */
	const FBody& GetBodyByNumber(int64 Number) const;

	/**
	 * Returns what a body of a rigid body would be made from now, with the colliders at a scale.
	 *
	 * @param Scale The world scale of the entity that the colliders are read at.
	 */
	static FBodyInputs ReadInputs(const WRigidBodyComponent& RigidBody, const FVector3f& Scale);

	/** Where a body is put in the physics scene (FindPlacement). */
	struct FPlacement
	{
		/** The place of the entity, measured from the physics origin. */
		FVector Location = FVector(0.0);

		/** The rotation of the entity, of unit length. */
		FQuat Rotation = FQuat(1.0f, 0.0f, 0.0f, 0.0f);
	};

	/**
	 * Returns where a world transform of the entity of a rigid body puts its body in the physics scene: its place
	 * measured from the physics origin, if that is finite, and its rotation made of unit length, if it has a length
	 * that can be made one, that is, it is finite and not zero. Before the game has made a body, the place is measured
	 * from where the origin would be put for this one. Otherwise returns nothing, and warns once in a game for the
	 * rigid body.
	 */
	std::optional<FPlacement> FindPlacement(const WRigidBodyComponent& RigidBody, const FTransform& World);

	/** Logs a warning about a component to LogPhysics, after DescribeComponent's words for it. */
	static void Warn(const WComponent& Component, std::string_view Text);

	/** The physics scene of the backend, or null for a game without one. */
	std::unique_ptr<IPhysicsScene> PhysicsScene;

	/** The place from which the physics scene measures locations: chosen when the first body is made. */
	std::optional<FVector> Origin;

	/** The bodies of the game, by the identifiers of their rigid bodies. */
	std::unordered_map<int64, FBody> Bodies;

	/** The identifiers of the rigid bodies of the bodies of the game, by the numbers of the bodies. */
	std::unordered_map<int64, int64> RigidBodyIdsByNumber;

	/**
	 * Every number that the physics scene has given a body of the game, also of a body that has been taken out since:
	 * a number given twice would carry a pair of the sets over to a body that never touched anything.
	 */
	std::unordered_set<int64> GivenNumbers;

	/** The pairs of bodies that collided, through shapes that are no trigger, after the last step. */
	FTouches Collisions;

	/** The pairs of bodies that touched through a trigger after the last step. */
	FTouches Triggers;

	/** The rigid bodies that were warned about as not the first of their entities. */
	std::unordered_set<int64> ExtraRigidBodies;

	/** The colliders that were warned about as on an entity without a rigid body. */
	std::unordered_set<int64> LoneColliders;

	/** The rigid bodies that were warned about as on an entity that is not placed (FindPlacement). */
	std::unordered_set<int64> UnplacedRigidBodies;

	/** True once a game without a backend has warned that its rigid bodies do not move. */
	bool bHasWarnedOfNoBackend = false;
};
