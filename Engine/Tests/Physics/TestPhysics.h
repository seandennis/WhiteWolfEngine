#pragma once

#include "CoreMinimal.h"

#include "Math/Quat.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Object/ObjectMacros.h"
#include "Physics/BodyMotion.h"
#include "Physics/PhysicsBackend.h"
#include "Physics/PhysicsBodyDescription.h"
#include "Physics/PhysicsBodyState.h"
#include "Physics/PhysicsContact.h"
#include "Physics/PhysicsRayHit.h"
#include "Physics/PhysicsScene.h"
#include "Scene/Component.h"

#include <functional>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class FScopedLogCapture;
class FTestPhysicsScene;
class WEntity;
class WTestTouchComponent;

/**
 * What the physics scenes of the tests' own backend were asked (FTestPhysicsScene), for the tests of the physics of a
 * game to read, and the states, contacts and ray hits that a test has them give back. There is one record for the
 * test executable, which FScopedPhysicsRecord empties before and after a test.
 */
struct FTestPhysicsRecord
{
	/** Returns the one record. */
	static FTestPhysicsRecord& Get();

	/**
	 * Every call that a scene was given, in order, but GetBodyState, which changes nothing: "CreateScene", "AddBody 1",
	 * "MoveBody 1 (1, 2, 3) (1, 0, 0, 0)", "SetKinematicTarget 2 ...", "AddForce 1 (0, 5, 0)", "AddImpulse ...",
	 * "SetLinearVelocity ...", "SetAngularVelocity ...", "Step 0.25", "RayCast (0, 1, 0) (0, -1, 0) 10",
	 * "RemoveBody 1" and "DestroyScene", with the vectors and rotations written by Describe. A test may write lines of
	 * its own between them, as a component's Tick does through the hooks of FTestComponentStats, and the components
	 * that are told of collisions and triggers write theirs (WTestTouchComponent).
	 */
	std::vector<std::string> Calls;

	/**
	 * The contacts that every step of a scene reports, as a test sets them, until it changes them: a step reports
	 * them all but those that name a body that the scene has removed, as the physics of a plugin reports a removed
	 * body in no contact. One that names a body that the scene never made is reported, so that a test can see the
	 * engine refuse it.
	 */
	std::vector<FPhysicsContact> Contacts;

	/**
	 * What every ray that a scene casts meets, as a test sets it, whatever the ray: a body or nothing. A ray meets
	 * nothing where it is a body that the scene has removed, as the ray of a plugin's physics meets no removed body.
	 * One that the scene never made is met, so that a test can see the engine refuse it.
	 */
	std::optional<FPhysicsRayHit> RayHit;

	/**
	 * The number that the next body a scene makes is given, in place of a number of its own, as a test sets it: how a
	 * test has a scene break its contract by giving a number twice. Forgotten by the AddBody that takes it.
	 */
	std::optional<int64> NextBodyNumber;

	/**
	 * Called by every WTestTouchComponent when it is told of a collision or trigger, after it wrote the call down, if
	 * it is set: how a test has a component look at something or do something when it is told. The change is the
	 * word that the call is written down with, as "CollisionBegin".
	 */
	std::function<void(WTestTouchComponent& Component, std::string_view Change, WEntity* Other)> OnTouch;

	/**
	 * What each body was made from, in the order the bodies were made, by every scene: while one scene has been made
	 * since the record was emptied, its body N is at N - 1.
	 */
	std::vector<FPhysicsBodyDescription> MadeBodies;

	/**
	 * The states that the next step of a scene leaves bodies in, by the numbers of the bodies, as the physics of a
	 * plugin would move them: set by a test, and forgotten by the step that takes them.
	 */
	std::unordered_map<int64, FPhysicsBodyState> StatesAfterNextStep;

	/** The scenes that exist, the last made last. */
	std::vector<const FTestPhysicsScene*> LiveScenes;

	/**
	 * How many objects there were when a scene was destroyed last (FGarbageCollector::GetObjectCount), or nothing
	 * before the first. A scene that a collection destroys in an object's BeginDestroy finds every object of the
	 * collection still there; one that it destroys in a destructor finds fewer.
	 */
	std::optional<int32> ObjectCountWhenLastDestroyed;

	/** Returns a vector as the calls write it: "(1, 2.5, -3)". */
	static std::string Describe(const FVector& Vector);

	/** Returns a vector as the calls write it: "(1, 2.5, -3)". */
	static std::string Describe(const FVector3f& Vector);

	/** Returns a rotation as the calls write it, w first: "(1, 0, 0, 0)". */
	static std::string Describe(const FQuat& Rotation);

	/** Returns the calls that begin with one of some texts, as "Step" or "AddBody ", in order. */
	std::vector<std::string> FindCalls(std::initializer_list<std::string_view> Starts) const;
};

/** Empties the physics record of the tests when it is made and when it goes, so that tests cannot affect each other. */
class FScopedPhysicsRecord
{
public:
	FScopedPhysicsRecord();
	~FScopedPhysicsRecord();

	FScopedPhysicsRecord(const FScopedPhysicsRecord&) = delete;
	FScopedPhysicsRecord& operator=(const FScopedPhysicsRecord&) = delete;
};

/**
 * The physics scene of the tests' own backend (WTestPhysicsBackend), which writes down every call that it is given
 * (FTestPhysicsRecord) and in which nothing moves by itself, as in the scene of the plugin TestPluginBase: a body
 * stays where it was made or last put, a kinematic body is at its target after the next step, and, unless a test
 * says otherwise, no body touches another and a ray meets nothing. Forces, impulses and gravity move nothing, and the
 * velocities that a dynamic body is given are kept and said back, and move nothing either. A test can still have a
 * step leave bodies where it says (FTestPhysicsRecord::StatesAfterNextStep), and report contacts, and a ray meet a
 * body, as a plugin's physics would (Contacts, RayHit), and give a body a number that it gave before
 * (NextBodyNumber), as a plugin's physics must not. Naming a body that it did not make, or stepping for a time that is
 * not finite and above zero, is a fatal error, as IPhysicsScene says.
 */
class FTestPhysicsScene : public IPhysicsScene
{
public:
	/** Makes a scene without bodies, and writes it down as "CreateScene". */
	FTestPhysicsScene();

	/** Writes the scene down as "DestroyScene", with how many objects there are now. */
	~FTestPhysicsScene() override;

	FTestPhysicsScene(const FTestPhysicsScene&) = delete;
	FTestPhysicsScene& operator=(const FTestPhysicsScene&) = delete;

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

	/** Returns the number of bodies in the scene. */
	int32 GetBodyCount() const;

private:
	/** A body of the scene. */
	struct FBody
	{
		/** Whether it never moves, is moved by the physics or follows a target. */
		EBodyMotion Motion = EBodyMotion::Dynamic;

		/** Where it is and the velocities that it was given. */
		FPhysicsBodyState State;

		/** Where a kinematic body is to be after the next step, if it was given a target since the last. */
		std::optional<FTransform> Target;
	};

	/** Returns a body of the scene, which it is a fatal error not to be. */
	FBody& FindBody(int64 Body);

	/** Returns a body of the scene, which it is a fatal error not to be. */
	const FBody& FindBody(int64 Body) const;

	/** The bodies of the scene, by the numbers that name them. */
	std::unordered_map<int64, FBody> Bodies;

	/** The numbers of the bodies that the scene has removed. */
	std::unordered_set<int64> RemovedBodies;

	/** The number that the scene last chose for a body itself, or 0 before the first. */
	int64 LastBody = 0;
};

/**
 * A physics backend of the test executable, which belongs to no plugin, so that FPhysicsBackends::FindActive is seen
 * to pass it over, though its name comes before those of the test plugins' backends, and so that a test can give a
 * game physics that writes down what it is asked (FPlayServices). Its scenes are FTestPhysicsScene.
 */
WCLASS()
class WTestPhysicsBackend : public WPhysicsBackend
{
	WW_DECLARE_CLASS(WTestPhysicsBackend, WPhysicsBackend)

public:
	std::unique_ptr<IPhysicsScene> CreateScene() const override;
};

/**
 * A physics backend of the test executable that breaks the contract of WPhysicsBackend: it makes no scene, which is a
 * fatal error for a game that is given it. Like WTestPhysicsBackend, it belongs to no plugin.
 */
WCLASS()
class WTestBrokenPhysicsBackend : public WPhysicsBackend
{
	WW_DECLARE_CLASS(WTestBrokenPhysicsBackend, WPhysicsBackend)

public:
	/** Returns null. */
	std::unique_ptr<IPhysicsScene> CreateScene() const override;
};

/**
 * A component that writes down every collision and trigger that it is told of in FTestPhysicsRecord::Calls, after its
 * label: "Crate CollisionBegin Floor (0, 0.5, 0) (0, 1, 0)" with the point and the normal, "Crate CollisionEnd Floor",
 * "Crate TriggerEnter Zone" and "Crate TriggerLeave Zone", with "null" in the place of an other entity that has been
 * destroyed. Then it calls FTestPhysicsRecord::OnTouch, if it is set.
 */
WCLASS()
class WTestTouchComponent : public WComponent
{
	WW_DECLARE_CLASS(WTestTouchComponent, WComponent)

public:
	/** The first word of what the component writes down. */
	WPROPERTY()
	std::string Label = "Unnamed";

protected:
	void OnCollisionBegin(WEntity* Other, const FVector& Point, const FVector3f& Normal) override;
	void OnCollisionEnd(WEntity* Other) override;
	void OnTriggerEnter(WEntity* Other) override;
	void OnTriggerLeave(WEntity* Other) override;

private:
	/**
	 * Writes a call down, as the label, the change, the name of the other entity and what follows, and calls
	 * FTestPhysicsRecord::OnTouch.
	 *
	 * @param Details What follows the name of the other entity, after a space, or nothing.
	 */
	void WriteDown(std::string_view Change, WEntity* Other, std::string_view Details);
};

/** Returns the warnings that were logged to LogPhysics while a capture was alive, oldest first. */
std::vector<std::string> GetPhysicsWarnings(const FScopedLogCapture& Capture);
