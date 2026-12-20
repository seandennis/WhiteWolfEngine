#pragma once

#include "CoreMinimal.h"

#include "ChronoCollisionStatistics.h"
#include "ChronoSystem.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "MeshContact.h"
#include "MeshSurface.h"
#include "Physics/BodyMotion.h"
#include "Physics/PhysicsContact.h"
#include "Physics/PhysicsScene.h"
#include "Physics/PhysicsShape.h"

#include <cstddef>
#include <map>
#include <memory>
#include <optional>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

namespace chrono
{
	class ChBody;
	class ChBodyAuxRef;
	class ChCollisionInfo;
	class ChCollisionModel;
	class ChCollisionShape;
	struct ChCollisionShapeInstance;
	class ChContactable;
	class ChFunctionPositionSetpoint;
	class ChFunctionRotationSetpoint;
	class ChLinkMotionImposed;
	class ChTriangleMeshConnected;
}

/**
 * The physics of one game on Project Chrono (D-125, D-126): the bodies of the game in a Chrono system of their own
 * (FChronoSystem), which WChronoPhysicsBackend makes for each game.
 *
 * A static body never moves, and a dynamic body falls, collides and comes to rest, pushed by forces, impulses and
 * velocities, with the mass, centre of mass and inertia tensor that the engine works out for it. Every body is a
 * ChBodyAuxRef whose reference frame is the body's origin and whose centre of mass is where the engine says, so that a
 * body turns about its centre of mass and is read back at its origin. Its boxes, balls, capsules and meshes collide,
 * each with the friction and restitution of its collider, and two that meet take the smaller of each.
 *
 * A kinematic body is a million times as heavy as the engine works out, so that nothing that it meets moves it, and is
 * tied to a fixed ground body by Chrono's imposed-motion link, which moves it evenly to its target over the sub-steps
 * of a step, so that it pushes what is in its way and carries what rests on it by friction. Contacts between two bodies
 * of which neither is dynamic are dropped, so a kinematic body goes through static and kinematic ones.
 *
 * A capsule is two balls and a cylinder between them, along the body's Y axis, because Chrono's own algorithm for a
 * capsule against a box takes the capsule to lie along another axis than every other algorithm does. A mesh is one
 * triangle shape of Chrono for each of its triangles, whose corners the scene puts into the body's space itself, and
 * one surface for its contacts (FMeshSurface): Chrono's collision system finds the contacts of each triangle on its
 * own, which the scene takes from it before the solver, gives the triangle's normal where they are at an inner edge or
 * corner, and of which it gives the solver a choice for each body and mesh (FMeshContactChoice), after the other
 * contacts of a sub-step. So a body slides across the edges of a flat mesh as across a box, and costs the solver about
 * as many contacts on a mesh of many triangles as on one of two. The safe margin of a body, by which Chrono's collision
 * detection rounds its boxes and cylinders, is a centimetre or a fifth of the thinnest of them, whichever is less, so
 * that a thin plate or a small cube keeps an inside. A dynamic body lighter than Chrono is sure to hold up, a
 * microgram, is warned about once in a game, to LogPhysics.
 *
 * A trigger collides with nothing: every contact of a trigger shape is dropped before Chrono's solver sees it, and
 * one whose shapes overlap is reported, where one of its two bodies is not static. A step reports every pair of
 * bodies whose shapes touched at the start of one of its sub-steps, or pushed each other in one, so that a touch within
 * a step is reported too, each pair once, of solid shapes and of triggers apart. A ray meets every shape, triggers too,
 * where it is (FShapeRayCast).
 *
 * Chrono checks nothing that it is given, so the scene checks every value before it gives it to Chrono: a value that
 * is not as IPhysicsScene asks, as a place that is not finite, a rotation that is not of unit length or a body without
 * a mass above zero, is a fatal error, as naming a body that the scene did not make is.
 *
 * Create, use and destroy it on one thread.
 */
class CHRONOPHYSICS_API FChronoPhysicsScene : public IPhysicsScene
{
public:
	/** Makes the scene, with its system and the ground body that kinematic bodies are tied to. */
	FChronoPhysicsScene();

	/** Destroys the scene with its bodies. */
	~FChronoPhysicsScene() override;

	FChronoPhysicsScene(const FChronoPhysicsScene&) = delete;
	FChronoPhysicsScene& operator=(const FChronoPhysicsScene&) = delete;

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

	/**
	 * How far apart two solid shapes may be at the start of a sub-step and still touch, in metres (D-126): Chrono
	 * finds contacts up to its envelope apart, and one that far apart has not touched yet.
	 */
	static constexpr double TouchDistance = 1.0e-3;

	/**
	 * The most triangles of a part of a mesh of a static body: a larger mesh that is not a trigger is split into parts
	 * of triangles that lie together, each a fixed Chrono body of its own at the body's place, because what Bullet
	 * does for a body near a Chrono body of a mesh in every sub-step grows with all the triangles of that Chrono body
	 * (D-126), which a part bounds. Everything outside the scene still sees one body.
	 */
	static constexpr int32 MeshPartTriangleCount = 4096;

	/**
	 * Returns how many contacts Chrono's solver was given in the last sub-step of the last step: what the bodies cost
	 * it, for the tests that measure that. None before the first step.
	 */
	int32 GetSolverContactCount() const;

	/** Returns how much work the collision system of the scene's system has done, for the tests that measure it. */
	const FChronoCollisionStatistics& GetCollisionStatistics() const;

private:
	/**
	 * A part of a mesh of a body, as one triangle shape of Chrono's for each of its triangles: the whole mesh, in the
	 * body's own Chrono body, or of a large mesh of a static body some triangles that lie together, in a fixed Chrono
	 * body of their own at the body's place (MeshPartTriangleCount).
	 */
	struct FMeshPart
	{
		/** Chrono's shape of the part, which its triangle shapes name as their parent. */
		const chrono::ChCollisionShape* Shape = nullptr;

		/** Chrono's mesh of the part, whose corners the triangle shapes point into. */
		std::shared_ptr<chrono::ChTriangleMeshConnected> Mesh;

		/** The index in the whole mesh of each corner of the part, or nothing where the part is the whole mesh. */
		std::vector<uint32> WholeCorners;

		/** The Chrono body that the part collides as, whose reference frame is the body's place. */
		std::shared_ptr<chrono::ChBodyAuxRef> ChronoBody;
	};

	/** A mesh of a body that is not a trigger. */
	struct FBodyMesh
	{
		/** The parts of the mesh, which are the whole mesh where it is not split. */
		std::vector<FMeshPart> Parts;

		/** The whole mesh as one surface, with its triangles in the order of the engine's. */
		FMeshSurface Surface;
	};

	/**
	 * What the contacts of a body with a mesh of another are put together by: the number of the body that touches the
	 * mesh, the number of the body of the mesh and the index of the mesh among the meshes of its body.
	 */
	using FMeshContactKey = std::tuple<int64, int64, std::size_t>;

	/** A body of the scene. */
	struct FBody
	{
		/** Whether it never moves, is moved by the physics or follows a target. */
		EBodyMotion Motion = EBodyMotion::Dynamic;

		/** The body in Chrono's system. */
		std::shared_ptr<chrono::ChBodyAuxRef> ChronoBody;

		/**
		 * The accumulator of Chrono's body that holds the forces of the next step of a dynamic body, which is emptied
		 * after each step. Another body has none.
		 */
		uint32 ForceAccumulator = 0;

		/** The shapes of the body, in its space, which rays are cast against. */
		std::vector<FPhysicsShape> Shapes;

		/** Chrono's shapes that are the body's triggers, which collide with nothing. */
		std::vector<const chrono::ChCollisionShape*> TriggerShapes;

		/** The meshes of the body that are not triggers. */
		std::vector<FBodyMesh> Meshes;

		/**
		 * The safe margin of the body's collision model, by which Bullet rounds its boxes: a box is its core, the box
		 * less this along each axis, grown by this.
		 */
		double SafeMargin = 0.0;

		/** The link that moves a kinematic body; null for another. */
		std::shared_ptr<chrono::ChLinkMotionImposed> Link;

		/** Where the link of a kinematic body puts the body's origin, and how fast that moves. */
		std::shared_ptr<chrono::ChFunctionPositionSetpoint> PositionSetpoint;

		/** How the link of a kinematic body turns the body, and how fast that turns. */
		std::shared_ptr<chrono::ChFunctionRotationSetpoint> RotationSetpoint;

		/** Where a kinematic body is to be at the start of the next step: its last target, or where it was put. */
		FTransform Placement;

		/** Where a kinematic body is to be at the end of the next step, if it was given a target since the last. */
		std::optional<FTransform> Target;
	};

	/** A pair of bodies, the lower number first, and whether a trigger is one of the shapes that touched. */
	using FTouchKey = std::tuple<int64, int64, bool>;

	/** Returns a body of the scene, which it is a fatal error not to be. */
	FBody& FindBody(int64 Body);

	/** Returns a body of the scene, which it is a fatal error not to be. */
	const FBody& FindBody(int64 Body) const;

	/**
	 * Makes the parts of a mesh shape of a static body that has more than MeshPartTriangleCount triangles, each a fixed
	 * Chrono body of the system, at the place of the body's own Chrono body.
	 *
	 * @param Shape The mesh shape, which is not a trigger.
	 * @param ChronoBody The body's own Chrono body, placed already.
	 * @return The mesh, as one surface, with its parts.
	 */
	FBodyMesh MakeSplitMesh(const FPhysicsShape& Shape, const chrono::ChBodyAuxRef& ChronoBody);

	/** Returns the number of the body of a contactable of Chrono, or nothing for one that is no body of the scene. */
	std::optional<int64> FindBodyNumber(const chrono::ChContactable* Contactable) const;

	/**
	 * Decides about a contact that Chrono's collision system found at the start of a sub-step, before it reaches the
	 * solver: drops every contact of a trigger, which it notes as a touch of a trigger where the shapes overlap and
	 * one of the two bodies is not static, and every contact between two bodies of which neither is dynamic, and
	 * takes every other contact of a triangle of a mesh for AddMeshContacts.
	 *
	 * @return Whether Chrono is to keep the contact as it is.
	 */
	bool AcceptContact(const chrono::ChCollisionInfo& Info);

	/**
	 * Returns the mesh of a body that a shape of Chrono's collision system is a triangle of, or null where it is no
	 * triangle of a mesh.
	 *
	 * @param OutPart The part of the mesh that the triangle belongs to, where it is one.
	 */
	static const FBodyMesh* FindBodyMesh(
		const FBody& Body, const chrono::ChCollisionShape* Shape, const FMeshPart*& OutPart);

	/**
	 * Keeps a contact of a triangle of a mesh for AddMeshContacts, with the mesh as B and its normal mended where it
	 * is at an inner edge or corner of the triangle (FMeshSurface::MendNormal).
	 *
	 * @param Info The contact, as the collision system found it.
	 * @param OtherBody The number of the body that touches the mesh.
	 * @param MeshBodyNumber The number of the body of the mesh.
	 * @param MeshBody The body of the mesh, A or B of the contact.
	 * @param Mesh The mesh, one of the meshes of its body.
	 * @param Part The part of the mesh whose triangle the contact is of, A or B of the contact.
	 */
	void GatherMeshContact(const chrono::ChCollisionInfo& Info,
		int64 OtherBody,
		int64 MeshBodyNumber,
		const FBody& MeshBody,
		const FBodyMesh& Mesh,
		const FMeshPart& Part);

	/**
	 * Keeps for AddMeshContacts, beside a contact of a box with a triangle of a mesh that the collision system found,
	 * the corners of the box that are over the triangle and within the reach of the two collision models from the
	 * triangle's plane on the side of the surface that the box is on, or behind it, once for each box and triangle in a
	 * sub-step (D-126). Chrono forgets the points of a box and a triangle in every sub-step, and Bullet finds one of
	 * them anew, the nearest, so that the far end of a thin box that comes down at a slant over the triangle that its
	 * near end rests on had no contact until it was inside the mesh.
	 *
	 * Each corner is the point of the box as Bullet rounds it that is nearest the plane: the corner of its core moved
	 * by the safe margin toward the plane, with its distance from the plane and the triangle's normal on the box's
	 * side. AddMeshContacts gives the solver those that IsCornerWanted wants.
	 *
	 * @param Contact The contact, with the box as A and the triangle as B, its normal mended.
	 * @param Key What the contacts of the body and the mesh are put together by.
	 * @param CornerPair The place in CorneredPairDistances of the box and the triangle.
	 * @param Instance The box as its collision model holds it.
	 * @param SafeMargin The safe margin of the box's collision model.
	 * @param Normal The triangle's normal on the side of the surface that the box is on, in the world.
	 * @param Part The part of the mesh whose triangle the contact is of.
	 */
	void GatherBoxCorners(const chrono::ChCollisionInfo& Contact,
		const FMeshContactKey& Key,
		int32 CornerPair,
		const chrono::ChCollisionShapeInstance& Instance,
		double SafeMargin,
		const FVector& Normal,
		const FMeshPart& Part);

	/**
	 * Returns whether the solver is to be given a corner that GatherBoxCorners gathered, among the contacts of its body
	 * and mesh that WeighedMeshContactOrder holds so far: not where it is deeper behind the triangle's plane, by more
	 * than FMeshContactChoice::TouchDistance, than the box can move sideways to leave the triangle, by the deepest of
	 * Bullet's points of its box and triangle whose normal leans from the triangle's by more than the angle of
	 * SidewaysCosine, as a corner past the triangle's edge is, nor where a contact of the same box that is given
	 * already is within TouchDistance of it and pushes the same way, within FMeshContactChoice::GroupCosine, as the
	 * same corner over the next triangle of a flat part of the mesh is.
	 *
	 * @param Corner The corner, as a contact.
	 * @param PairDistance The distance of the deepest of Bullet's points of the corner's box and triangle whose normal
	 * leans sideways, or infinity where none does.
	 */
	bool IsCornerWanted(const chrono::ChCollisionInfo& Corner, double PairDistance) const;

	/**
	 * Gives Chrono's contact container the contacts of meshes that the collision system found in a sub-step, once it
	 * has all others: of each body and mesh the ones that FMeshContactChoice chooses, by the numbers of the bodies.
	 * Forgets them all then, keeping the room that they took for the next sub-step.
	 *
	 * Chrono's collision system has closed the container by then, which deletes the contacts of the last sub-step that
	 * it did not reuse, so the container makes each of these anew; a plugin cannot add them before, as only the
	 * collision system's own report sees them all before it closes the container (D-126).
	 */
	void AddMeshContacts();

	/**
	 * Notes a contact of the contact container after a sub-step as a touch of solid shapes, where its shapes were no
	 * further apart than TouchDistance at the start of the sub-step or pushed each other in it.
	 */
	void NoteContact(const FVector& PointA,
		const FVector& PointB,
		const FVector& NormalFromAToB,
		double Distance,
		double NormalForce,
		const chrono::ChContactable* ContactableA,
		const chrono::ChContactable* ContactableB);

	/**
	 * Notes a touch of two bodies, unless the pair was noted in this step already, with the point between the two
	 * points of the contact and the normal from A to B.
	 */
	void NoteTouch(int64 BodyA,
		int64 BodyB,
		const FVector& PointA,
		const FVector& PointB,
		const FVector& NormalFromAToB,
		bool bInvolvesTrigger);

	/** Gives the link of each kinematic body the place of a sub-step on its way to its target, and its velocity. */
	void SteerKinematicBodies(double Seconds, int32 SubStepIndex, int32 SubStepCount);

	/** The scene's Chrono system, which holds the Chrono bodies of all its bodies, and is destroyed after them. */
	FChronoSystem System;

	/** The fixed body without shapes, at the physics origin, that the links of kinematic bodies are tied to. */
	std::shared_ptr<chrono::ChBody> Ground;

	/** The bodies of the scene, by the numbers that name them, in the order in which they were made. */
	std::map<int64, FBody> Bodies;

	/** The numbers of the bodies of the scene, by Chrono's bodies as the collision system names them. */
	std::unordered_map<const chrono::ChContactable*, int64> BodyNumbers;

	/** The touches of the step that is being taken, by pair, each with the first contact noted of it. */
	std::map<FTouchKey, FPhysicsContact> Touches;

	/**
	 * The contacts of meshes that the collision system found in the sub-step that is being taken, as it found them,
	 * the mesh's always B and their normals mended.
	 */
	std::vector<chrono::ChCollisionInfo> GatheredMeshContacts;

	/** The key of each contact of GatheredMeshContacts. */
	std::vector<FMeshContactKey> GatheredMeshContactKeys;

	/**
	 * How far from a triangle's normal, either way, the normal of a point of a box that Bullet found leans where the
	 * box leaves the triangle sideways by it, as a cosine: that of 45 degrees. A box that has gone through a mesh at
	 * one end is found to leave a triangle there through its plane, the other way, which says nothing of where its
	 * corners are.
	 */
	static constexpr double SidewaysCosine = 0.70710678118654752;

	/** What GatheredCornerPairs holds for a contact that Bullet found, which is no corner. */
	static constexpr int32 NoCornerPair = -1;

	/**
	 * For each contact of GatheredMeshContacts, NoCornerPair where Bullet found it, and for a corner of a box the place
	 * in CorneredPairDistances of its box and triangle.
	 */
	std::vector<int32> GatheredCornerPairs;

	/**
	 * For each box and triangle whose corners GatherBoxCorners gathered in the sub-step that is being taken, the
	 * distance of the deepest of the points of the two that Bullet found while they were the last and whose normal
	 * leans from the triangle's by more than the angle of SidewaysCosine, or infinity where none did.
	 */
	std::vector<double> CorneredPairDistances;

	/**
	 * The indices of the contacts of GatheredMeshContacts by their keys, and those of one key in the order in which
	 * they were found, so that the solver is given them in the same order whenever the same scene is played.
	 */
	std::vector<std::size_t> MeshContactOrder;

	/** The contacts of one body and mesh, as FMeshContactChoice weighs them. */
	std::vector<FMeshContact> WeighedMeshContacts;

	/** For each contact of WeighedMeshContacts, its place in MeshContactOrder. */
	std::vector<std::size_t> WeighedMeshContactOrder;

	/**
	 * The box and the triangle whose corners GatherBoxCorners gathered last in the sub-step that is being taken: the
	 * collision system reports the points of one box and one triangle one after another.
	 */
	std::pair<const chrono::ChCollisionShape*, const chrono::ChCollisionShape*> LastCorneredShapes = {nullptr, nullptr};

	/** The number that named the body made last, or 0 before the first. */
	int64 LastBody = 0;

	/** Whether a dynamic body lighter than Chrono holds up was warned about, which is done once in a game. */
	bool bHasWarnedOfLightBody = false;
};
