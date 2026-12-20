#include "TestChronoPhysics.h"

#include "Core/FileHelper.h"
#include "Logging/LogVerbosity.h"
#include "Math/Transform.h"
#include "Object/Class.h"
#include "Physics/BoxColliderComponent.h"
#include "Physics/CapsuleColliderComponent.h"
#include "Physics/MeshColliderComponent.h"
#include "Physics/PhysicsBackend.h"
#include "Physics/PhysicsBackends.h"
#include "Physics/PhysicsContact.h"
#include "Physics/PhysicsMassProperties.h"
#include "Physics/PhysicsScene.h"
#include "Physics/PhysicsShapeKind.h"
#include "Physics/RigidBodyComponent.h"
#include "Physics/SphereColliderComponent.h"
#include "Plugins/PluginManager.h"
#include "Rendering/StaticMesh.h"
#include "Scene/Entity.h"
#include "Scene/PlayServices.h"
#include "Scene/Scene.h"

#include <doctest/doctest.h>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/trigonometric.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <iostream>

#if defined(_WIN32)
#include <fcntl.h>
#include <io.h>
#include <share.h>
#include <sys/stat.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace
{
	/** The file descriptor of standard output. */
	constexpr int StandardOutput = 1;

	/** The file descriptor of standard error. */
	constexpr int StandardError = 2;

	/** Returns the file that what is written goes into, in the capture's directory. */
	std::filesystem::path GetCaptureFile(const std::filesystem::path& Directory)
	{
		return Directory / "Captured.txt";
	}

	/** Writes out what the C and C++ streams of standard output and standard error hold, to where they go now. */
	void FlushStandardStreams()
	{
		std::cout.flush();
		std::cerr.flush();
		std::fflush(stdout);
		std::fflush(stderr);
	}

	/** Opens a file to write to, empty, and returns its file descriptor, or -1 if it cannot be opened. */
	int OpenToWrite(const std::filesystem::path& Path)
	{
#if defined(_WIN32)
		int Descriptor = -1;
		const errno_t Error = _wsopen_s(
			&Descriptor, Path.c_str(), _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY, _SH_DENYNO, _S_IREAD | _S_IWRITE);
		return Error == 0 ? Descriptor : -1;
#else
		return open(Path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, S_IRUSR | S_IWUSR);
#endif
	}

	/** Returns a new file descriptor of what a file descriptor refers to, or -1. */
	int DuplicateDescriptor(int Descriptor)
	{
#if defined(_WIN32)
		return _dup(Descriptor);
#else
		return dup(Descriptor);
#endif
	}

	/** Makes a file descriptor refer to what another refers to, and returns whether it does. */
	bool RedirectDescriptor(int Source, int Target)
	{
#if defined(_WIN32)
		return _dup2(Source, Target) == 0;
#else
		return dup2(Source, Target) == Target;
#endif
	}

	/** Closes a file descriptor. */
	void CloseDescriptor(int Descriptor)
	{
#if defined(_WIN32)
		_close(Descriptor);
#else
		close(Descriptor);
#endif
	}
}

FScopedStandardStreamsCapture::FScopedStandardStreamsCapture()
{
	// What the streams hold from before goes where it was meant to.
	FlushStandardStreams();
	const int File = OpenToWrite(GetCaptureFile(Directory.GetPath()));
	if (File < 0)
	{
		return;
	}
	SavedOutput = DuplicateDescriptor(StandardOutput);
	SavedError = DuplicateDescriptor(StandardError);
	bIsCapturing = SavedOutput >= 0 && SavedError >= 0 && RedirectDescriptor(File, StandardOutput) &&
		RedirectDescriptor(File, StandardError);
	// Standard output and standard error keep the file open while they refer to it.
	CloseDescriptor(File);
	if (!bIsCapturing)
	{
		Restore();
	}
}

FScopedStandardStreamsCapture::~FScopedStandardStreamsCapture()
{
	Restore();
}

bool FScopedStandardStreamsCapture::IsCapturing() const
{
	return bIsCapturing;
}

std::optional<std::string> FScopedStandardStreamsCapture::Finish()
{
	if (!bIsCapturing)
	{
		return std::nullopt;
	}
	Restore();

	std::string Captured;
	std::string Error;
	if (!FFileHelper::LoadFileToString(GetCaptureFile(Directory.GetPath()), Captured, Error))
	{
		return std::nullopt;
	}
	return Captured;
}

void FScopedStandardStreamsCapture::Restore()
{
	// What the streams hold goes into the file before they are sent back.
	FlushStandardStreams();
	// A test run whose output goes nowhere cannot go on: what it reports would be lost.
	if (SavedOutput >= 0)
	{
		const bool bIsSentBack = RedirectDescriptor(SavedOutput, StandardOutput);
		WW_CHECKF(bIsSentBack, "Standard output cannot be sent back to where it went before it was captured");
		CloseDescriptor(SavedOutput);
		SavedOutput = -1;
	}
	if (SavedError >= 0)
	{
		const bool bIsSentBack = RedirectDescriptor(SavedError, StandardError);
		WW_CHECKF(bIsSentBack, "Standard error cannot be sent back to where it went before it was captured");
		CloseDescriptor(SavedError);
		SavedError = -1;
	}
	bIsCapturing = false;
}

double FallVelocity(double StartVelocity, int32 SubStepCount)
{
	return StartVelocity - Gravity * SubStepSeconds * SubStepCount;
}

double FallDistance(double StartVelocity, int32 SubStepCount)
{
	const double Count = static_cast<double>(SubStepCount);
	return SubStepSeconds * (Count * StartVelocity - Gravity * SubStepSeconds * Count * (Count + 1.0) / 2.0);
}

FQuat Turn(float Degrees, const FVector3f& Axis)
{
	return glm::angleAxis(glm::radians(Degrees), glm::normalize(Axis));
}

void CheckNear(double Actual, double Expected, double Tolerance)
{
	INFO("Actual ", Actual, ", expected ", Expected, ", tolerance ", Tolerance);
	CHECK(std::abs(Actual - Expected) <= Tolerance);
}

void CheckNear(const FVector& Actual, const FVector& Expected, double Tolerance)
{
	CheckNear(Actual.x, Expected.x, Tolerance);
	CheckNear(Actual.y, Expected.y, Tolerance);
	CheckNear(Actual.z, Expected.z, Tolerance);
}

int32 CountProblems(const std::vector<FLogMessage>& Messages)
{
	return static_cast<int32>(std::ranges::count_if(Messages,
		[](const FLogMessage& Message)
		{ return Message.Verbosity == ELogVerbosity::Warning || Message.Verbosity == ELogVerbosity::Error; }));
}

int32 CountWarnings(const std::vector<FLogMessage>& Messages, std::string_view Part)
{
	return static_cast<int32>(std::ranges::count_if(Messages,
		[Part](const FLogMessage& Message)
		{ return Message.Verbosity == ELogVerbosity::Warning && Message.Text.find(Part) != std::string::npos; }));
}

bool IsLastFatalError(const FScopedLogCapture& LogCapture, std::string_view Part)
{
	const std::vector<FLogMessage> Messages = LogCapture.GetMessages();
	return !Messages.empty() && Messages.back().Verbosity == ELogVerbosity::Fatal &&
		Messages.back().Text.find(Part) != std::string::npos;
}

FActiveChronoPhysics::FActiveChronoPhysics()
	: Plugins(FPluginManager::GetDefaultDirectory())
{
	std::string Error;
	REQUIRE(FPluginManager::Activate({"ChronoPhysics"}, Error));
}

std::unique_ptr<IPhysicsScene> FActiveChronoPhysics::CreateScene() const
{
	WClass* const Class = FPhysicsBackends::FindActive();
	REQUIRE(Class != nullptr);
	const WPhysicsBackend* const Backend = Cast<WPhysicsBackend>(NewObject(Class));
	REQUIRE(Backend != nullptr);
	std::unique_ptr<IPhysicsScene> Scene = Backend->CreateScene();
	REQUIRE(Scene != nullptr);
	return Scene;
}

FChronoGame::FChronoGame()
	: Scene(NewObject<WScene>())
{
	Scene->AddToRoot();
}

FChronoGame::~FChronoGame()
{
	if (Scene->IsPlaying())
	{
		Scene->EndPlay();
	}
	// Destroying the scene takes it out of the root set.
	Scene->Destroy();
}

WScene& FChronoGame::GetScene() const
{
	return *Scene;
}

std::vector<FLogMessage> FChronoGame::GetMessages() const
{
	return LogCapture.GetMessages();
}

WRigidBodyComponent* FChronoGame::AddBody(
	const FVector& Location, EBodyMotion Motion, float Mass, const FQuat& Rotation) const
{
	WEntity* const Entity = Scene->CreateEntity("Body", nullptr);
	REQUIRE(Entity != nullptr);
	FTransform Transform = Entity->GetRelativeTransform();
	Transform.Location = Location;
	Transform.Rotation = Rotation;
	Entity->SetRelativeTransform(Transform);
	WRigidBodyComponent* const RigidBody = Entity->AddComponent<WRigidBodyComponent>();
	REQUIRE(RigidBody != nullptr);
	RigidBody->Motion = Motion;
	RigidBody->Mass = Mass;
	return RigidBody;
}

WSphereColliderComponent* FChronoGame::AddBall(const WRigidBodyComponent& RigidBody, float Radius)
{
	WSphereColliderComponent* const Collider = RigidBody.GetOwner()->AddComponent<WSphereColliderComponent>();
	REQUIRE(Collider != nullptr);
	Collider->Radius = Radius;
	return Collider;
}

WBoxColliderComponent* FChronoGame::AddBox(const WRigidBodyComponent& RigidBody, const FVector3f& HalfExtents)
{
	WBoxColliderComponent* const Collider = RigidBody.GetOwner()->AddComponent<WBoxColliderComponent>();
	REQUIRE(Collider != nullptr);
	Collider->HalfExtents = HalfExtents;
	return Collider;
}

WCapsuleColliderComponent* FChronoGame::AddCapsule(const WRigidBodyComponent& RigidBody, float Radius, float Height)
{
	WCapsuleColliderComponent* const Collider = RigidBody.GetOwner()->AddComponent<WCapsuleColliderComponent>();
	REQUIRE(Collider != nullptr);
	Collider->Radius = Radius;
	Collider->Height = Height;
	return Collider;
}

WMeshColliderComponent* FChronoGame::AddMesh(const WRigidBodyComponent& RigidBody, WStaticMesh* Mesh)
{
	WMeshColliderComponent* const Collider = RigidBody.GetOwner()->AddComponent<WMeshColliderComponent>();
	REQUIRE(Collider != nullptr);
	Collider->Mesh = Mesh;
	return Collider;
}

WBoxColliderComponent* FChronoGame::AddFloor() const
{
	const WRigidBodyComponent* const Floor = AddBody(FVector(0.0, FloorTop - 0.5, 0.0), EBodyMotion::Static);
	return AddBox(*Floor, FVector3f(5.0f, 0.5f, 5.0f));
}

void FChronoGame::BeginPlay() const
{
	FPlayServices Services;
	Services.PhysicsBackend = FPhysicsBackends::FindActive();
	REQUIRE(Services.PhysicsBackend != nullptr);
	Scene->BeginPlay(FrameSeconds, Services);
}

void FChronoGame::StepFrames(int32 FrameCount) const
{
	for (int32 Frame = 0; Frame < FrameCount; ++Frame)
	{
		Scene->StepFrame();
	}
}

FVector GetLocation(const WRigidBodyComponent& RigidBody)
{
	return RigidBody.GetOwner()->GetWorldTransform().Location;
}

FQuat GetRotation(const WRigidBodyComponent& RigidBody)
{
	return RigidBody.GetOwner()->GetWorldTransform().Rotation;
}

FPhysicsShape MakeShape(const WColliderComponent& Collider)
{
	std::string Problem;
	const std::optional<FPhysicsShape> Shape = Collider.MakeShape(FVector3f(1.0f), Problem);
	REQUIRE(Shape.has_value());
	return *Shape;
}

FPhysicsShape MakeBoxShape(const FVector3f& HalfExtents)
{
	FPhysicsShape Shape;
	Shape.Kind = EPhysicsShapeKind::Box;
	Shape.HalfExtents = HalfExtents;
	Shape.Friction = 0.5f;
	return Shape;
}

FPhysicsShape MakeBallShape(float Radius)
{
	FPhysicsShape Shape;
	Shape.Kind = EPhysicsShapeKind::Sphere;
	Shape.Radius = Radius;
	Shape.Friction = 0.5f;
	return Shape;
}

FPhysicsBodyDescription MakeBody(EBodyMotion Motion, const FVector& Location, const std::vector<FPhysicsShape>& Shapes)
{
	FPhysicsBodyDescription Description;
	Description.Motion = Motion;
	Description.Location = Location;
	Description.MassProperties = FPhysicsMassProperties::Compute(1.0f, Shapes);
	Description.Shapes = Shapes;
	return Description;
}

int64 AddFloor(IPhysicsScene& Scene)
{
	return Scene.AddBody(
		MakeBody(EBodyMotion::Static, FVector(0.0, FloorTop - 0.5, 0.0), {MakeBoxShape(FVector3f(5.0f, 0.5f, 5.0f))}));
}

void StepFrames(IPhysicsScene& Scene, int32 FrameCount)
{
	std::vector<FPhysicsContact> Contacts;
	for (int32 Frame = 0; Frame < FrameCount; ++Frame)
	{
		Scene.Step(FrameSeconds, Contacts);
	}
}

int32 WChronoTestTouchComponent::CountCalls(std::string_view Call) const
{
	return static_cast<int32>(std::ranges::count(Calls, Call));
}

void WChronoTestTouchComponent::OnCollisionBegin(WEntity* Other, const FVector& Point, const FVector3f& Normal)
{
	Super::OnCollisionBegin(Other, Point, Normal);
	LastPoint = Point;
	LastNormal = Normal;
	WriteDown("CollisionBegin", Other);
}

void WChronoTestTouchComponent::OnCollisionEnd(WEntity* Other)
{
	Super::OnCollisionEnd(Other);
	WriteDown("CollisionEnd", Other);
}

void WChronoTestTouchComponent::OnTriggerEnter(WEntity* Other)
{
	Super::OnTriggerEnter(Other);
	WriteDown("TriggerEnter", Other);
}

void WChronoTestTouchComponent::OnTriggerLeave(WEntity* Other)
{
	Super::OnTriggerLeave(Other);
	WriteDown("TriggerLeave", Other);
}

void WChronoTestTouchComponent::OnWorldOriginShifted(const FVector& Shift)
{
	Super::OnWorldOriginShifted(Shift);
	LastPoint -= Shift;
}

void WChronoTestTouchComponent::WriteDown(std::string_view Change, const WEntity* Other)
{
	Calls.push_back(std::string(Change) + " " + (Other != nullptr ? Other->GetName() : std::string("null")));
}

WChronoTestTouchComponent* AddTouch(const WRigidBodyComponent& RigidBody, const std::string& Name)
{
	WEntity* const Entity = RigidBody.GetOwner();
	Entity->SetName(Name);
	WChronoTestTouchComponent* const Touch = Entity->AddComponent<WChronoTestTouchComponent>();
	REQUIRE(Touch != nullptr);
	return Touch;
}

void PlaceEntity(const WRigidBodyComponent& RigidBody, const FVector& Location)
{
	WEntity* const Entity = RigidBody.GetOwner();
	FTransform Transform = Entity->GetRelativeTransform();
	Transform.Location = Location;
	Entity->SetRelativeTransform(Transform);
}
