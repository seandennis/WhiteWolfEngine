#include "Assets/AssetManager.h"
#include "Commands/CommandResult.h"
#include "Core/FileHelper.h"
#include "Editor.h"
#include "Json/JsonReader.h"
#include "Json/JsonValue.h"
#include "Math/Vector.h"
#include "Object/Class.h"
#include "Physics/PhysicsBackend.h"
#include "Play/PlayState.h"
#include "Plugins/PluginManager.h"
#include "Scene/Scene.h"
#include "TestChronoPhysics.h"
#include "TestSupport/ScopedLogCapture.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "TestSupport/ScopedTestPlugins.h"

#include <doctest/doctest.h>

#include <format>
#include <string>
#include <string_view>

namespace
{
	/** Returns the JSON value that a text is, which the test expects to be valid JSON. */
	FJsonValue ParseJson(std::string_view Text)
	{
		FJsonValue Value;
		std::string Error;
		const bool bIsParsed = FJsonReader::Parse(Text, Value, Error);
		INFO("JSON error: ", Error);
		REQUIRE(bIsParsed);
		return Value;
	}

	/** Gives the editor a command, which the test expects to succeed, and returns what the command returned. */
	FJsonValue Execute(FEditor& Editor, std::string_view Name, const FJsonValue& Arguments)
	{
		const FCommandResult Result = Editor.ExecuteCommand(Name, Arguments);
		INFO("Command ", std::string(Name), ": ", Result.GetError());
		REQUIRE(Result.HasSucceeded());
		return Result.GetValue();
	}

	/** Returns the identifier that a command which makes an entity or a component returned. */
	int64 GetMadeId(const FJsonValue& Value)
	{
		const FJsonValue* const Id = Value.FindMember("Id");
		REQUIRE(Id != nullptr);
		return Id->GetInteger();
	}

	/** Adds a component of a class to an entity through a command, and returns the component's identifier. */
	int64 AddComponent(FEditor& Editor, int64 EntityId, std::string_view ClassName)
	{
		return GetMadeId(Execute(Editor,
			"Component.Add",
			ParseJson(std::format(R"({{"Entity": {}, "Class": "{}"}})", EntityId, ClassName))));
	}

	/** Sets a property of an entity or component, to a value given as JSON text, through a command. */
	void SetProperty(FEditor& Editor, int64 ObjectId, std::string_view Property, std::string_view ValueText)
	{
		Execute(Editor,
			"Object.SetProperty",
			ParseJson(
				std::format(R"({{"Object": {}, "Property": "{}", "Value": {}}})", ObjectId, Property, ValueText)));
	}

	/**
	 * Adds a shape of the engine through the commands that Add > Cube and Add > Sphere of the toolbar give: an entity
	 * with a static mesh component that shows the shape. Then it places and sizes the entity, as a person does in the
	 * Details panel, and returns its identifier.
	 *
	 * @param TransformText The entity's transform as JSON text, in which what is left out is as a new entity has it.
	 */
	int64 AddShape(FEditor& Editor, std::string_view Name, std::string_view MeshPath, std::string_view TransformText)
	{
		const int64 EntityId =
			GetMadeId(Execute(Editor, "Entity.Create", ParseJson(std::format(R"({{"Name": "{}"}})", Name))));
		SetProperty(
			Editor, AddComponent(Editor, EntityId, "WStaticMeshComponent"), "Mesh", std::format(R"("{}")", MeshPath));
		SetProperty(Editor, EntityId, "RelativeTransform", TransformText);
		return EntityId;
	}

	/** Returns where an entity is relative to its parent, read through a command. */
	FVector ReadLocation(FEditor& Editor, int64 EntityId)
	{
		const FJsonValue Transform = Execute(Editor,
			"Object.GetProperty",
			ParseJson(std::format(R"({{"Object": {}, "Property": "RelativeTransform"}})", EntityId)));
		const FJsonValue* const Location = Transform.FindMember("Location");
		REQUIRE(Location != nullptr);
		REQUIRE(Location->GetElements().size() == 3);
		return FVector(Location->GetElements()[0].GetNumber(),
			Location->GetElements()[1].GetNumber(),
			Location->GetElements()[2].GetNumber());
	}
}

TEST_SUITE("FEditor")
{
	TEST_CASE("A ball that the editor plays in a new project with ChronoPhysics enabled comes to rest on the ground")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FScopedTempDirectory Directory;
		// The editor makes the plugins of its project the active ones; the plugins that were active come back after.
		const FScopedTestPlugins Plugins(FPluginManager::GetDefaultDirectory());
		const FScopedLogCapture LogCapture;
		FEditor Editor;

		FJsonValue NewProject = FJsonValue::MakeObject();
		NewProject.SetMember("Directory", FFileHelper::PathToUtf8(Directory.GetPath() / "Game"));
		NewProject.SetMember("Name", "Game");
		Execute(Editor, "Project.New", NewProject);
		const FJsonValue Enabled = Execute(Editor, "Plugin.Enable", ParseJson(R"({"Name": "ChronoPhysics"})"));
		const FJsonValue* const EnabledPlugins = Enabled.FindMember("Plugins");
		REQUIRE(EnabledPlugins != nullptr);
		REQUIRE(EnabledPlugins->GetElements().size() == 1);
		CHECK(EnabledPlugins->GetElements()[0].GetString() == "ChronoPhysics");

		// As a person makes them, leaving every value that fits already as it is: a cube of the engine sized to 10 by 1
		// by 10 metres, whose top is at the height 0, made a static body whose box collider takes its size from the
		// entity's scale, and a ball of a metre 3 metres above it, away from the middle, where only the scaled collider
		// is, made a dynamic body, which a rigid body is unless it is told otherwise, whose collider fits the sphere.
		const int64 GroundId =
			AddShape(Editor, "Ground", FAssetManager::CubeShape, R"({"Location": [0, -0.5, 0], "Scale": [10, 1, 10]})");
		SetProperty(Editor, AddComponent(Editor, GroundId, "WRigidBodyComponent"), "Motion", R"("Static")");
		AddComponent(Editor, GroundId, "WBoxColliderComponent");
		const int64 BallId = AddShape(Editor, "Ball", FAssetManager::SphereShape, R"({"Location": [3, 3, -2]})");
		AddComponent(Editor, BallId, "WRigidBodyComponent");
		AddComponent(Editor, BallId, "WSphereColliderComponent");

		Execute(Editor, "Play.Start", ParseJson("{}"));
		Execute(Editor, "Play.Step", ParseJson(R"({"Frames": 120})"));

		const WPhysicsBackend* const Backend = Editor.GetScene().GetPhysicsBackend();
		REQUIRE(Backend != nullptr);
		CHECK(Backend->GetClass()->GetName() == "WChronoPhysicsBackend");
		// Two seconds: the ball fell for less than one, and rests a radius above the top of the box.
		CheckNear(ReadLocation(Editor, BallId), FVector(3.0, 0.5, -2.0), 1.0e-3);
		Execute(Editor, "Play.Stop", ParseJson("{}"));
		CHECK(Editor.GetPlayState() == EPlayState::Stopped);
		CHECK(CountProblems(LogCapture.GetMessages()) == 0);
	}
}
