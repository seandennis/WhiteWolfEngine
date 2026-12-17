#include "Physics/TestPhysics.h"

#include "Logging/LogMessage.h"
#include "Logging/LogVerbosity.h"
#include "Object/GarbageCollector.h"
#include "Physics/PhysicsContact.h"
#include "Physics/PhysicsRayHit.h"
#include "TestSupport/ScopedLogCapture.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

FTestPhysicsRecord& FTestPhysicsRecord::Get()
{
	static FTestPhysicsRecord Record;
	return Record;
}

std::string FTestPhysicsRecord::Describe(const FVector& Vector)
{
	return std::format("({}, {}, {})", Vector.x, Vector.y, Vector.z);
}

std::string FTestPhysicsRecord::Describe(const FVector3f& Vector)
{
	return std::format("({}, {}, {})", Vector.x, Vector.y, Vector.z);
}

std::string FTestPhysicsRecord::Describe(const FQuat& Rotation)
{
	return std::format("({}, {}, {}, {})", Rotation.w, Rotation.x, Rotation.y, Rotation.z);
}

std::vector<std::string> FTestPhysicsRecord::FindCalls(std::initializer_list<std::string_view> Starts) const
{
	std::vector<std::string> Found;
	for (const std::string& Call : Calls)
	{
		const bool bIsWanted =
			std::ranges::any_of(Starts, [&Call](const std::string_view Start) { return Call.starts_with(Start); });
		if (bIsWanted)
		{
			Found.push_back(Call);
		}
	}
	return Found;
}

FScopedPhysicsRecord::FScopedPhysicsRecord()
{
	FTestPhysicsRecord::Get() = FTestPhysicsRecord();
}

FScopedPhysicsRecord::~FScopedPhysicsRecord()
{
	FTestPhysicsRecord::Get() = FTestPhysicsRecord();
}

FTestPhysicsScene::FTestPhysicsScene()
{
	FTestPhysicsRecord& Record = FTestPhysicsRecord::Get();
	Record.Calls.emplace_back("CreateScene");
	Record.LiveScenes.push_back(this);
}

FTestPhysicsScene::~FTestPhysicsScene()
{
	FTestPhysicsRecord& Record = FTestPhysicsRecord::Get();
	Record.Calls.emplace_back("DestroyScene");
	Record.ObjectCountWhenLastDestroyed = FGarbageCollector::GetObjectCount();
	std::erase(Record.LiveScenes, this);
}

int64 FTestPhysicsScene::AddBody(const FPhysicsBodyDescription& Description)
{
	++LastBody;
	FBody& Body = Bodies[LastBody];
	Body.Motion = Description.Motion;
	Body.State.Location = Description.Location;
	Body.State.Rotation = Description.Rotation;

	FTestPhysicsRecord& Record = FTestPhysicsRecord::Get();
	Record.Calls.push_back(std::format("AddBody {}", LastBody));
	Record.MadeBodies.push_back(Description);
	return LastBody;
}

void FTestPhysicsScene::RemoveBody(int64 Body)
{
	FindBody(Body);
	Bodies.erase(Body);
	FTestPhysicsRecord::Get().Calls.push_back(std::format("RemoveBody {}", Body));
}

void FTestPhysicsScene::MoveBody(int64 Body, const FVector& Location, const FQuat& Rotation)
{
	FBody& Moved = FindBody(Body);
	Moved.State.Location = Location;
	Moved.State.Rotation = Rotation;
	FTestPhysicsRecord::Get().Calls.push_back(std::format(
		"MoveBody {} {} {}", Body, FTestPhysicsRecord::Describe(Location), FTestPhysicsRecord::Describe(Rotation)));
}

void FTestPhysicsScene::SetKinematicTarget(int64 Body, const FVector& Location, const FQuat& Rotation)
{
	FBody& Moved = FindBody(Body);
	if (Moved.Motion == EBodyMotion::Kinematic)
	{
		Moved.Target = FTransform{Location, Rotation, FVector3f(1.0f)};
	}
	FTestPhysicsRecord::Get().Calls.push_back(std::format("SetKinematicTarget {} {} {}",
		Body,
		FTestPhysicsRecord::Describe(Location),
		FTestPhysicsRecord::Describe(Rotation)));
}

void FTestPhysicsScene::AddForce(int64 Body, const FVector3f& Force)
{
	// A force moves nothing in this scene; the body only has to be one of it.
	FindBody(Body);
	FTestPhysicsRecord::Get().Calls.push_back(std::format("AddForce {} {}", Body, FTestPhysicsRecord::Describe(Force)));
}

void FTestPhysicsScene::AddImpulse(int64 Body, const FVector3f& Impulse)
{
	// An impulse moves nothing in this scene; the body only has to be one of it.
	FindBody(Body);
	FTestPhysicsRecord::Get().Calls.push_back(
		std::format("AddImpulse {} {}", Body, FTestPhysicsRecord::Describe(Impulse)));
}

void FTestPhysicsScene::SetLinearVelocity(int64 Body, const FVector3f& Velocity)
{
	FBody& Moved = FindBody(Body);
	if (Moved.Motion == EBodyMotion::Dynamic)
	{
		Moved.State.LinearVelocity = Velocity;
	}
	FTestPhysicsRecord::Get().Calls.push_back(
		std::format("SetLinearVelocity {} {}", Body, FTestPhysicsRecord::Describe(Velocity)));
}

void FTestPhysicsScene::SetAngularVelocity(int64 Body, const FVector3f& Velocity)
{
	FBody& Moved = FindBody(Body);
	if (Moved.Motion == EBodyMotion::Dynamic)
	{
		Moved.State.AngularVelocity = Velocity;
	}
	FTestPhysicsRecord::Get().Calls.push_back(
		std::format("SetAngularVelocity {} {}", Body, FTestPhysicsRecord::Describe(Velocity)));
}

FPhysicsBodyState FTestPhysicsScene::GetBodyState(int64 Body) const
{
	return FindBody(Body).State;
}

void FTestPhysicsScene::Step(double Seconds, std::vector<FPhysicsContact>& OutContacts)
{
	WW_CHECKF(std::isfinite(Seconds) && Seconds > 0.0,
		"A physics step has to last a finite time above zero, not {}",
		Seconds);
	FTestPhysicsRecord& Record = FTestPhysicsRecord::Get();
	Record.Calls.push_back(std::format("Step {}", Seconds));
	for (std::pair<const int64, FBody>& Entry : Bodies)
	{
		FBody& Body = Entry.second;
		if (Body.Target.has_value())
		{
			Body.State.Location = Body.Target->Location;
			Body.State.Rotation = Body.Target->Rotation;
			Body.Target.reset();
		}
		const auto Given = Record.StatesAfterNextStep.find(Entry.first);
		if (Given != Record.StatesAfterNextStep.end())
		{
			Body.State = Given->second;
		}
	}
	Record.StatesAfterNextStep.clear();
	OutContacts.clear();
}

std::optional<FPhysicsRayHit> FTestPhysicsScene::RayCast([[maybe_unused]] const FVector& Start,
	[[maybe_unused]] const FVector3f& Direction,
	[[maybe_unused]] double MaxDistance) const
{
	// A ray meets nothing in this scene.
	return std::nullopt;
}

int32 FTestPhysicsScene::GetBodyCount() const
{
	return static_cast<int32>(Bodies.size());
}

FTestPhysicsScene::FBody& FTestPhysicsScene::FindBody(int64 Body)
{
	const auto Found = Bodies.find(Body);
	WW_CHECKF(Found != Bodies.end(), "The test's physics scene has no body {}", Body);
	return Found->second;
}

const FTestPhysicsScene::FBody& FTestPhysicsScene::FindBody(int64 Body) const
{
	const auto Found = Bodies.find(Body);
	WW_CHECKF(Found != Bodies.end(), "The test's physics scene has no body {}", Body);
	return Found->second;
}

std::unique_ptr<IPhysicsScene> WTestPhysicsBackend::CreateScene() const
{
	return std::make_unique<FTestPhysicsScene>();
}

std::unique_ptr<IPhysicsScene> WTestBrokenPhysicsBackend::CreateScene() const
{
	return nullptr;
}

std::vector<std::string> GetPhysicsWarnings(const FScopedLogCapture& Capture)
{
	std::vector<std::string> Warnings;
	for (const FLogMessage& Message : Capture.GetMessages())
	{
		if (Message.Category == "LogPhysics" && Message.Verbosity == ELogVerbosity::Warning)
		{
			Warnings.push_back(Message.Text);
		}
	}
	return Warnings;
}
