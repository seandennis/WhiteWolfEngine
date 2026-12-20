#pragma once

#include "CoreMinimal.h"

#include "ChronoSystem.h"
#include "Logging/LogMessage.h"
#include "Math/Quat.h"
#include "Math/Vector.h"
#include "Object/ObjectGlobals.h"
#include "Object/ObjectMacros.h"
#include "Physics/BodyMotion.h"
#include "Physics/PhysicsBodyDescription.h"
#include "Physics/PhysicsShape.h"
#include "Scene/Component.h"
#include "TestSupport/ScopedLogCapture.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "TestSupport/ScopedTestPlugins.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class IPhysicsScene;
class WBoxColliderComponent;
class WCapsuleColliderComponent;
class WColliderComponent;
class WEntity;
class WMeshColliderComponent;
class WRigidBodyComponent;
class WScene;
class WSphereColliderComponent;
class WStaticMesh;

/**
 * Collects garbage before and after a test of the ChronoPhysics plugin, so that the objects of one test cannot affect
 * another and none is left for the report of leaked objects at the end of the run.
 *
 * It does for the plugin's tests what FScopedObjectTest does for the engine's: that one lives beside reflected classes
 * of EngineTests and cannot be linked into another test executable.
 */
class FScopedChronoPhysicsTest
{
public:
	FScopedChronoPhysicsTest()
	{
		CollectGarbage();
	}

	~FScopedChronoPhysicsTest()
	{
		CollectGarbage();
	}

	FScopedChronoPhysicsTest(const FScopedChronoPhysicsTest&) = delete;
	FScopedChronoPhysicsTest& operator=(const FScopedChronoPhysicsTest&) = delete;
};

/**
 * Sends what the process writes to standard output and standard error into a file of its own while it captures, so
 * that a test can see whether a library wrote anything there: through std::cout and std::cerr, through printf, or to
 * the file descriptors 1 and 2 themselves, which is where all of those end.
 *
 * doctest reports a failed CHECK or REQUIRE on standard output, where the capture would take it from the person who
 * reads the report: check what was written once the capture is finished.
 */
class FScopedStandardStreamsCapture
{
public:
	/**
	 * Begins to capture. Where the process's standard output or standard error cannot be sent elsewhere, it captures
	 * nothing and leaves both as they were (IsCapturing).
	 */
	FScopedStandardStreamsCapture();

	/** Ends the capture if Finish has not ended it, and sends standard output and standard error back. */
	~FScopedStandardStreamsCapture();

	FScopedStandardStreamsCapture(const FScopedStandardStreamsCapture&) = delete;
	FScopedStandardStreamsCapture& operator=(const FScopedStandardStreamsCapture&) = delete;

	/** Returns whether it captures. */
	bool IsCapturing() const;

	/**
	 * Ends the capture, sends standard output and standard error back to where they went before, and returns what was
	 * written to the two while it captured.
	 *
	 * @return What was written, or nothing if it did not capture or the file of what was written cannot be read.
	 */
	std::optional<std::string> Finish();

private:
	/** Sends standard output and standard error back to where they went before, and closes what it opened. */
	void Restore();

	/** The directory of the file that what is written goes into. */
	FScopedTempDirectory Directory;

	/** A file descriptor of where standard output went before, or -1. */
	int SavedOutput = -1;

	/** A file descriptor of where standard error went before, or -1. */
	int SavedError = -1;

	/** Whether standard output and standard error go into the file. */
	bool bIsCapturing = false;
};

/** The length of a frame of the games of the tests. */
inline constexpr double FrameSeconds = 1.0 / 60.0;

/** The length of a sub-step of Chrono's system. */
inline constexpr double SubStepSeconds = 1.0 / FChronoSystem::SubStepsPerSecond;

/** How many sub-steps a frame takes. */
inline constexpr int32 SubStepsPerFrame = 4;

/** Gravity, in m/s^2, down the world's Y axis. */
inline constexpr double Gravity = 9.81;

/** The height of the top of the floors of the tests. */
inline constexpr double FloorTop = 0.0;

/** The radius of the balls of the tests, in metres. */
inline constexpr float BallRadius = 0.5f;

/**
 * Returns how fast a body moves up after sub-steps in which nothing but gravity pushes it: Chrono's linearized
 * implicit Euler adds a sub-step of gravity to the velocity in each.
 */
double FallVelocity(double StartVelocity, int32 SubStepCount);

/**
 * Returns how far a body moves up in sub-steps in which nothing but gravity pushes it: each sub-step moves it by the
 * velocity at its end, so by the sum of the velocities after the first, the second and so on.
 */
double FallDistance(double StartVelocity, int32 SubStepCount);

/** Returns a rotation by an angle in degrees about an axis, which need not be of unit length. */
FQuat Turn(float Degrees, const FVector3f& Axis);

/** Checks that a number is within a tolerance of what was expected, and says both where it is not. */
void CheckNear(double Actual, double Expected, double Tolerance);

/** Checks that a vector is within a tolerance of what was expected along each axis. */
void CheckNear(const FVector& Actual, const FVector& Expected, double Tolerance);

/** Returns how many of the messages are warnings or errors. */
int32 CountProblems(const std::vector<FLogMessage>& Messages);

/** Returns how many of the messages are warnings with a text in them. */
int32 CountWarnings(const std::vector<FLogMessage>& Messages, std::string_view Part);

/** Returns whether the last message that a capture recorded is a fatal error with a text in it. */
bool IsLastFatalError(const FScopedLogCapture& LogCapture, std::string_view Part);

/**
 * The ChronoPhysics plugin as the only active plugin, for as long as it lives, with the plugin manager pointed at the
 * plugins beside the engine's library; the plugins and the directory of before are put back when it goes.
 */
class FActiveChronoPhysics
{
public:
	FActiveChronoPhysics();

	/** Returns a new physics scene of the plugin's backend, as a game makes it. */
	std::unique_ptr<IPhysicsScene> CreateScene() const;

private:
	const FScopedTestPlugins Plugins;
};

/**
 * A game of a scene with the physics of the ChronoPhysics plugin: the plugin made active, the log captured and a scene
 * kept in the root set, whose game ends and which is destroyed when it goes.
 */
class FChronoGame
{
public:
	FChronoGame();
	~FChronoGame();

	FChronoGame(const FChronoGame&) = delete;
	FChronoGame& operator=(const FChronoGame&) = delete;

	/** Returns the scene of the game. */
	WScene& GetScene() const;

	/** Returns the messages that were logged since the game was made. */
	std::vector<FLogMessage> GetMessages() const;

	/** Creates an entity at a place, turned by a rotation, with a rigid body of a motion and a mass. */
	WRigidBodyComponent* AddBody(const FVector& Location,
		EBodyMotion Motion,
		float Mass = 1.0f,
		const FQuat& Rotation = FQuat(1.0f, 0.0f, 0.0f, 0.0f)) const;

	/** Adds a ball collider of a radius to the entity of a rigid body. */
	static WSphereColliderComponent* AddBall(const WRigidBodyComponent& RigidBody, float Radius);

	/** Adds a box collider of half extents to the entity of a rigid body. */
	static WBoxColliderComponent* AddBox(const WRigidBodyComponent& RigidBody, const FVector3f& HalfExtents);

	/** Adds a capsule collider of a radius and a height, the straight part, to the entity of a rigid body. */
	static WCapsuleColliderComponent* AddCapsule(const WRigidBodyComponent& RigidBody, float Radius, float Height);

	/** Adds a mesh collider of a mesh to the entity of a rigid body. */
	static WMeshColliderComponent* AddMesh(const WRigidBodyComponent& RigidBody, WStaticMesh* Mesh);

	/** Adds a static box of 10 by 1 by 10 metres whose top is at FloorTop, and returns its collider. */
	WBoxColliderComponent* AddFloor() const;

	/** Begins the game, in frames of FrameSeconds, with the backend of the active plugin. */
	void BeginPlay() const;

	/** Plays frames of the game. */
	void StepFrames(int32 FrameCount) const;

private:
	const FScopedLogCapture LogCapture;
	const FActiveChronoPhysics Physics;
	WScene* Scene;
};

/** Returns where the entity of a rigid body is in the world. */
FVector GetLocation(const WRigidBodyComponent& RigidBody);

/** Returns how the entity of a rigid body is turned in the world. */
FQuat GetRotation(const WRigidBodyComponent& RigidBody);

/** Returns the shape that a collider gives its body at the scale of 1. */
FPhysicsShape MakeShape(const WColliderComponent& Collider);

/** Returns a box of half extents for a physics scene, with a friction of 0.5 and no restitution. */
FPhysicsShape MakeBoxShape(const FVector3f& HalfExtents);

/** Returns a ball of a radius for a physics scene, with a friction of 0.5 and no restitution. */
FPhysicsShape MakeBallShape(float Radius);

/** Returns the description of a body of a motion at a place, of a kilogram spread over its shapes. */
FPhysicsBodyDescription MakeBody(EBodyMotion Motion, const FVector& Location, const std::vector<FPhysicsShape>& Shapes);

/** Adds a static box of 10 by 1 by 10 metres whose top is at FloorTop to a physics scene. */
int64 AddFloor(IPhysicsScene& Scene);

/** Steps a physics scene for a number of frames. */
void StepFrames(IPhysicsScene& Scene, int32 FrameCount);

/**
 * A component that writes down every collision and trigger that it is told of, in the order it is told: "CollisionBegin
 * Floor", "CollisionEnd Floor", "TriggerEnter Zone" and "TriggerLeave Zone", with "null" in the place of an other
 * entity that has been destroyed. It keeps the point and the normal of the last collision that began, the point moved
 * with the world origin of its scene (WComponent::OnWorldOriginShifted), as a component that keeps a place of the world
 * moves it.
 */
WCLASS()
class WChronoTestTouchComponent : public WComponent
{
	WW_DECLARE_CLASS(WChronoTestTouchComponent, WComponent)

public:
	/** What the component was told, oldest first. */
	std::vector<std::string> Calls;

	/** Where the last collision that began touched, in the places of the scene as they are now. */
	FVector LastPoint = FVector(0.0);

	/** The normal of the last collision that began, from the other entity toward this one. */
	FVector3f LastNormal = FVector3f(0.0f);

	/** Returns how many of the calls are a text. */
	int32 CountCalls(std::string_view Call) const;

protected:
	void OnCollisionBegin(WEntity* Other, const FVector& Point, const FVector3f& Normal) override;
	void OnCollisionEnd(WEntity* Other) override;
	void OnTriggerEnter(WEntity* Other) override;
	void OnTriggerLeave(WEntity* Other) override;
	void OnWorldOriginShifted(const FVector& Shift) override;

private:
	/** Writes a call down, as the change and the name of the other entity. */
	void WriteDown(std::string_view Change, const WEntity* Other);
};

/** Gives the entity of a rigid body a name and a WChronoTestTouchComponent, and returns the component. */
WChronoTestTouchComponent* AddTouch(const WRigidBodyComponent& RigidBody, const std::string& Name);

/**
 * Puts the entity of a rigid body at a place, keeping its rotation and scale, as a game moves it: a kinematic body
 * follows it in the next step.
 */
void PlaceEntity(const WRigidBodyComponent& RigidBody, const FVector& Location);
