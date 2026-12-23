#include "Assets/AssetManager.h"
#include "Commands/CommandResult.h"
#include "Commands/TestAssetCommands.h"
#include "Editor.h"
#include "History/UndoHistory.h"
#include "Json/JsonValue.h"
#include "Math/Quat.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Object/ObjectGlobals.h"
#include "Rendering/EnvironmentMap.h"
#include "Rendering/Material.h"
#include "Rendering/SkyLightComponent.h"
#include "Rendering/StaticMesh.h"
#include "Rendering/StaticMeshComponent.h"
#include "Rendering/TestGltfFiles.h"
#include "Rendering/Texture.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "TestEditorObjects.h"

#include <doctest/doctest.h>
#include <glm/gtc/quaternion.hpp>
#include <glm/trigonometric.hpp>

#include <filesystem>
#include <format>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

namespace
{
	/** Gives Asset.Place, which the test expects to succeed, and returns the entity that it made. */
	const WEntity& Place(FAssetCommandTest& Test, std::string_view ArgumentText)
	{
		const FCommandResult Result = Test.Execute("Asset.Place", ArgumentText);
		INFO("Arguments: ", std::string(ArgumentText));
		INFO("Error: ", Result.GetError());
		REQUIRE(Result.HasSucceeded());
		const FJsonValue* const Id = Result.GetValue().FindMember("Id");
		REQUIRE(Id != nullptr);
		const WEntity* const Entity = Test.Editor.GetScene().FindEntityById(Id->GetInteger());
		REQUIRE(Entity != nullptr);
		return *Entity;
	}

	/** Checks that two places are the same to well within a millimetre. */
	void CheckNear(const FVector& Actual, const FVector& Expected)
	{
		CHECK(Actual.x == doctest::Approx(Expected.x).epsilon(1.0e-9));
		CHECK(Actual.y == doctest::Approx(Expected.y).epsilon(1.0e-9));
		CHECK(Actual.z == doctest::Approx(Expected.z).epsilon(1.0e-9));
	}

	/** Returns the only static mesh component of an entity. */
	const WStaticMeshComponent& GetMeshComponent(const WEntity& Entity)
	{
		const WStaticMeshComponent* const Component = Entity.FindComponent<WStaticMeshComponent>();
		REQUIRE(Component != nullptr);
		return *Component;
	}

	/** Writes a model of the test square whose node is lifted along Y, which puts its box above its origin. */
	std::filesystem::path WriteLiftedSquare(const FAssetCommandTest& Test, const std::string& Name)
	{
		FTestGltf Gltf;
		Gltf.Nodes = R"([{"name": "Square", "mesh": 0, "translation": [0, 0.5, 0]}])";
		return Test.WriteText(Name, Gltf.BuildWithEmbeddedBuffer(MakeTestSquareBuffer()));
	}

	/** Writes a model of a lamp alone, which shows nothing. */
	std::filesystem::path WriteLamp(const FAssetCommandTest& Test, const std::string& Name)
	{
		FTestGltf Gltf;
		Gltf.Nodes = R"([{"name": "Lamp", "extensions": {"KHR_lights_punctual": {"light": 0}}}])";
		Gltf.More = R"("extensionsUsed": ["KHR_lights_punctual"],
			"extensions": {"KHR_lights_punctual": {"lights": [{"type": "point", "intensity": 800}]}}, )";
		return Test.WriteText(Name, Gltf.BuildWithEmbeddedBuffer(MakeTestSquareBuffer()));
	}
}

TEST_SUITE("Asset commands for placing")
{
	TEST_CASE("Asset.Place puts a model into the scene, with its meshes and materials")
	{
		FAssetCommandTest Test;
		REQUIRE(Test.Import(Test.WriteSquare("Square.gltf"), "Models").HasSucceeded());

		const FCommandResult Result = Test.Execute("Asset.Place", R"({"Asset": "Models/Square.gltf"})");

		INFO("Error: ", Result.GetError());
		REQUIRE(Result.HasSucceeded());
		CHECK(WriteTestJson(Result.GetValue()) == R"({"Id":1,"Warnings":[]})");
		const WEntity* const Root = Test.Editor.GetScene().FindEntityById(1);
		REQUIRE(Root != nullptr);
		CHECK(Root->GetName() == "Square");
		CHECK(Root->GetParent() == nullptr);
		const std::vector<WStaticMeshComponent*> Components =
			Test.Editor.GetScene().GetComponents<WStaticMeshComponent>();
		REQUIRE(Components.size() == 1);
		REQUIRE(Components[0]->Mesh != nullptr);
		CHECK(Components[0]->Mesh->GetAssetPath() == "Models/Square.gltf#Meshes/0/Primitives/0");
		REQUIRE(Components[0]->Material != nullptr);
		CHECK(Components[0]->Material->GetAssetPath() == "Models/Square.gltf#Materials/0");
	}

	TEST_CASE("Asset.Place attaches the model to the given entity, and can be undone")
	{
		FAssetCommandTest Test;
		REQUIRE(Test.Import(Test.WriteSquare("Square.gltf")).HasSucceeded());
		REQUIRE(Test.Execute("Entity.Create", R"({"Name": "Room"})").HasSucceeded());

		const FCommandResult Result = Test.Execute("Asset.Place", R"({"Asset": "Square.gltf", "Parent": 1})");

		INFO("Error: ", Result.GetError());
		REQUIRE(Result.HasSucceeded());
		const WEntity* const Room = Test.Editor.GetScene().FindEntityById(1);
		REQUIRE(Room != nullptr);
		REQUIRE(Room->GetChildren().size() == 1);
		CHECK(Room->GetChildren()[0]->GetName() == "Square");

		const std::optional<std::string> Undone = Test.Editor.Undo();
		REQUIRE(Undone.has_value());
		CHECK(*Undone == "Asset.Place");
		CHECK(Test.Editor.GetScene().GetAllEntities().size() == 1);
		CHECK(Test.Editor.GetScene().GetComponents<WStaticMeshComponent>().empty());
	}

	TEST_CASE("A scene with a placed model is saved and opened again with the model")
	{
		FAssetCommandTest Test;
		REQUIRE(Test.Import(Test.WriteSquareWithExternalFiles("Square.gltf"), "Models").HasSucceeded());
		REQUIRE(Test.Execute("Asset.Place", R"({"Asset": "Models/Square.gltf"})").HasSucceeded());
		REQUIRE(Test.Execute("Scene.Save", R"({"Path": "Scenes/Level.json"})").HasSucceeded());
		REQUIRE(Test.Execute("Scene.New").HasSucceeded());

		const FCommandResult Opened = Test.Execute("Scene.Open", R"({"Path": "Scenes/Level.json"})");

		INFO("Error: ", Opened.GetError());
		REQUIRE(Opened.HasSucceeded());
		CHECK(WriteTestJson(Opened.GetValue()) == R"({"Warnings":[]})");
		const std::vector<WStaticMeshComponent*> Components =
			Test.Editor.GetScene().GetComponents<WStaticMeshComponent>();
		REQUIRE(Components.size() == 1);
		REQUIRE(Components[0]->Mesh != nullptr);
		CHECK(Components[0]->Mesh->GetTriangleCount() == 2);
		REQUIRE(Components[0]->Material != nullptr);
		REQUIRE(Components[0]->Material->BaseColorTexture != nullptr);
		CHECK(Components[0]->Material->BaseColorTexture->GetAssetPath() == "Models/Square.gltf#Textures/0/Srgb");
	}

	TEST_CASE(
		"Asset.Place puts a mesh of a model into the scene as one entity named after the model, without a material")
	{
		FAssetCommandTest Test;
		REQUIRE(Test.Import(Test.WriteSquare("Square.gltf"), "Models").HasSucceeded());

		const WEntity& Placed = Place(Test, R"({"Asset": "Models/Square.gltf#Meshes/0/Primitives/0"})");

		CHECK(Placed.GetName() == "Square");
		CHECK(Placed.GetParent() == nullptr);
		CHECK(Placed.GetChildren().empty());
		REQUIRE(Placed.GetComponents().size() == 1);
		const WStaticMeshComponent& Component = GetMeshComponent(Placed);
		REQUIRE(Component.Mesh != nullptr);
		CHECK(Component.Mesh->GetAssetPath() == "Models/Square.gltf#Meshes/0/Primitives/0");
		CHECK(Component.Material == nullptr);
	}

	TEST_CASE("Asset.Place puts a shape that the engine has built in into the scene, also without a project")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;

		const FCommandResult Result =
			Editor.ExecuteCommand("Asset.Place", ParseTestJson(R"({"Asset": "Engine/Shapes#Cube"})"));

		INFO("Error: ", Result.GetError());
		REQUIRE(Result.HasSucceeded());
		CHECK(WriteTestJson(Result.GetValue()) == R"({"Id":1,"Warnings":[]})");
		const WEntity* const Placed = Editor.GetScene().FindEntityById(1);
		REQUIRE(Placed != nullptr);
		CHECK(Placed->GetName() == "Cube");
		const WStaticMeshComponent* const Component = Placed->FindComponent<WStaticMeshComponent>();
		REQUIRE(Component != nullptr);
		REQUIRE(Component->Mesh != nullptr);
		CHECK(Component->Mesh->GetAssetPath() == "Engine/Shapes#Cube");
	}

	TEST_CASE("Asset.Place puts an environment into the scene as a Sky Light whose environment it is")
	{
		FAssetCommandTest Test;
		REQUIRE(Test.Import(Test.WriteEnvironment("Evening.hdr"), "Skies").HasSucceeded());

		const WEntity& Placed = Place(Test, R"({"Asset": "Skies/Evening.hdr"})");

		CHECK(Placed.GetName() == "Sky Light");
		REQUIRE(Placed.GetComponents().size() == 1);
		const WSkyLightComponent* const Light = Placed.FindComponent<WSkyLightComponent>();
		REQUIRE(Light != nullptr);
		REQUIRE(Light->Environment != nullptr);
		CHECK(Light->Environment->GetAssetPath() == "Skies/Evening.hdr");
	}

	TEST_CASE("Asset.Place puts a second Sky Light after one that lights the scene, and leaves that one as it was")
	{
		FAssetCommandTest Test;
		REQUIRE(Test.Import(Test.WriteEnvironment("Noon.hdr")).HasSucceeded());
		REQUIRE(Test.Import(Test.WriteEnvironment("Evening.hdr")).HasSucceeded());
		const int64 First = Place(Test, R"({"Asset": "Noon.hdr"})").GetId();

		const WEntity& Second = Place(Test, R"({"Asset": "Evening.hdr"})");

		// The renderer lights the scene with the first sky light that can, which is still the one of noon.
		const std::vector<WSkyLightComponent*> Lights = Test.Editor.GetScene().GetComponents<WSkyLightComponent>();
		REQUIRE(Lights.size() == 2);
		CHECK(Lights[0]->GetOwner()->GetId() == First);
		REQUIRE(Lights[0]->Environment != nullptr);
		CHECK(Lights[0]->Environment->GetAssetPath() == "Noon.hdr");
		CHECK(Lights[1]->GetOwner() == &Second);
		REQUIRE(Lights[1]->Environment != nullptr);
		CHECK(Lights[1]->Environment->GetAssetPath() == "Evening.hdr");
	}

	TEST_CASE("Asset.Place puts the origin of what it places at Location, unturned and at its own size")
	{
		FAssetCommandTest Test;
		REQUIRE(Test.Import(Test.WriteSquare("Square.gltf")).HasSucceeded());
		REQUIRE(Test.Import(Test.WriteEnvironment("Evening.hdr")).HasSucceeded());

		for (const std::string_view Asset : {"Engine/Shapes#Cube", "Square.gltf", "Evening.hdr"})
		{
			const WEntity& Placed = Place(Test, std::format(R"({{"Asset": "{}", "Location": [1, -2, 3.5]}})", Asset));
			const FTransform& Transform = Placed.GetRelativeTransform();
			CHECK(Transform.Location == FVector(1.0, -2.0, 3.5));
			CHECK(Transform.Rotation == FQuat(1.0f, 0.0f, 0.0f, 0.0f));
			CHECK(Transform.Scale == FVector3f(1.0f));
		}
	}

	TEST_CASE("Asset.Place with Normal rests a box on the surface at Location")
	{
		FAssetCommandTest Test;
		std::string Surface;
		FVector Expected(0.0);
		SUBCASE("On a floor")
		{
			Surface = R"("Location": [0, 0, 0], "Normal": [0, 1, 0])";
			Expected = FVector(0.0, 0.5, 0.0);
		}
		SUBCASE("Below a ceiling")
		{
			Surface = R"("Location": [0, 3, 0], "Normal": [0, -1, 0])";
			Expected = FVector(0.0, 2.5, 0.0);
		}
		SUBCASE("Against a wall")
		{
			Surface = R"("Location": [1, 0, 0], "Normal": [1, 0, 0])";
			Expected = FVector(1.5, 0.0, 0.0);
		}
		SUBCASE("On a slope, touching it with an edge")
		{
			Surface = R"("Location": [0, 0, 0], "Normal": [0.6, 0.8, 0])";
			Expected = FVector(0.42, 0.56, 0.0);
		}
		SUBCASE("On a slope given by a normal of another length")
		{
			Surface = R"("Location": [0, 0, 0], "Normal": [3, 4, 0])";
			Expected = FVector(0.42, 0.56, 0.0);
		}
		SUBCASE("On a slope given by a normal so long that the square of its length is no double")
		{
			Surface = R"("Location": [0, 0, 0], "Normal": [1e200, 1e200, 0])";
			Expected = FVector(0.5, 0.5, 0.0);
		}
		SUBCASE("Against a wall given by a normal so short that the square of its length is zero")
		{
			Surface = R"("Location": [1, 0, 0], "Normal": [1e-200, 0, 0])";
			Expected = FVector(1.5, 0.0, 0.0);
		}

		// The cube of a metre that the engine has built in, whose box reaches half a metre from its origin each way.
		const WEntity& Placed = Place(Test, std::format(R"({{"Asset": "Engine/Shapes#Cube", {}}})", Surface));

		CheckNear(Placed.GetRelativeTransform().Location, Expected);
		CHECK(Placed.GetRelativeTransform().Rotation == FQuat(1.0f, 0.0f, 0.0f, 0.0f));
	}

	TEST_CASE(
		"Asset.Place with Normal rests a model by the box of all its meshes, with the middle of the box over Location")
	{
		FAssetCommandTest Test;
		REQUIRE(Test.Import(Test.WriteSquare("Square.gltf")).HasSucceeded());
		REQUIRE(Test.Import(WriteLiftedSquare(Test, "Lifted.gltf")).HasSucceeded());
		std::string Arguments;
		FVector Expected(0.0);
		SUBCASE("A square that stands across the floor, half of it above its origin")
		{
			Arguments = R"({"Asset": "Square.gltf", "Location": [2, 0, 3], "Normal": [0, 1, 0]})";
			Expected = FVector(2.0, 0.5, 3.0);
		}
		SUBCASE("A square flat against a wall that it faces along")
		{
			Arguments = R"({"Asset": "Square.gltf", "Location": [2, 0, 3], "Normal": [0, 0, 1]})";
			Expected = FVector(2.0, 0.0, 3.0);
		}
		SUBCASE("A square whose node lifts it so that it stands on its origin")
		{
			Arguments = R"({"Asset": "Lifted.gltf", "Location": [2, 0, 3], "Normal": [0, 1, 0]})";
			Expected = FVector(2.0, 0.0, 3.0);
		}

		const WEntity& Placed = Place(Test, Arguments);

		CheckNear(Placed.GetRelativeTransform().Location, Expected);
	}

	TEST_CASE("Asset.Place with Normal leaves what shows nothing with its origin at Location")
	{
		FAssetCommandTest Test;
		REQUIRE(Test.Import(Test.WriteEnvironment("Evening.hdr")).HasSucceeded());
		REQUIRE(Test.Import(WriteLamp(Test, "Lamp.gltf")).HasSucceeded());

		for (const std::string_view Asset : {"Evening.hdr", "Lamp.gltf"})
		{
			const WEntity& Placed =
				Place(Test, std::format(R"({{"Asset": "{}", "Location": [1, 2, 3], "Normal": [0, 1, 0]}})", Asset));
			CHECK(Placed.GetRelativeTransform().Location == FVector(1.0, 2.0, 3.0));
		}
	}

	TEST_CASE("Asset.Place below a parent takes Location and Normal in the parent's space")
	{
		FAssetCommandTest Test;
		WEntity* const Room = Test.Editor.GetScene().CreateEntity("Room");
		REQUIRE(Room != nullptr);
		FTransform RoomTransform;
		RoomTransform.Location = FVector(10.0, 0.0, 0.0);
		RoomTransform.Rotation = glm::angleAxis(glm::radians(90.0f), FVector3f(0.0f, 1.0f, 0.0f));
		RoomTransform.Scale = FVector3f(2.0f);
		Room->SetRelativeTransform(RoomTransform);

		// Against the wall of the room that faces along the room's X, which its turn makes the world's -Z.
		const WEntity& Placed = Place(Test,
			std::format(
				R"({{"Asset": "Engine/Shapes#Cube", "Parent": {}, "Location": [1, 0, 0], "Normal": [1, 0, 0]}})",
				Room->GetId()));

		CHECK(Placed.GetParent() == Test.Editor.GetScene().FindEntityById(Room->GetId()));
		const FTransform& Transform = Placed.GetRelativeTransform();
		CheckNear(Transform.Location, FVector(1.5, 0.0, 0.0));
		CHECK(Transform.Rotation == FQuat(1.0f, 0.0f, 0.0f, 0.0f));
		CHECK(Transform.Scale == FVector3f(1.0f));
		// In the world, the room makes the cube twice as large, and so three metres out from the room's middle. The
		// turn is a float quaternion, which leaves a part in some millions of that.
		const FVector World = Placed.GetWorldLocation();
		CHECK(World.x == doctest::Approx(10.0).epsilon(1.0e-6));
		CHECK(World.y == doctest::Approx(0.0).epsilon(1.0e-6));
		CHECK(World.z == doctest::Approx(-3.0).epsilon(1.0e-6));
	}

	TEST_CASE("Asset.Place far from the origin of the world puts things exactly where it is told")
	{
		FAssetCommandTest Test;

		// Ten million kilometres out, single precision counts in steps of a kilometre and double precision in steps of
		// two millionths of a millimetre: the quarter metre of the place, and the half metre that the cube rests by,
		// would be lost in the one and are kept in the other.
		const WEntity& Placed = Place(Test,
			R"({"Asset": "Engine/Shapes#Cube", "Location": [10000000000.25, 0, -10000000000.25], "Normal": [1, 0, 0]})");

		CHECK(Placed.GetRelativeTransform().Location == FVector(1.0e10 + 0.75, 0.0, -1.0e10 - 0.25));
	}

	TEST_CASE("Asset.Place is one step, which one undo takes back, for a model, a mesh and an environment alike")
	{
		FAssetCommandTest Test;
		REQUIRE(Test.Import(Test.WriteSquare("Square.gltf")).HasSucceeded());
		REQUIRE(Test.Import(Test.WriteEnvironment("Evening.hdr")).HasSucceeded());
		std::string Asset;
		SUBCASE("A model")
		{
			Asset = "Square.gltf";
		}
		SUBCASE("A mesh")
		{
			Asset = "Engine/Shapes#Sphere";
		}
		SUBCASE("An environment")
		{
			Asset = "Evening.hdr";
		}

		Place(Test, std::format(R"({{"Asset": "{}", "Location": [0, 1, 0], "Normal": [0, 1, 0]}})", Asset));
		REQUIRE_FALSE(Test.Editor.GetScene().GetAllEntities().empty());

		const std::optional<std::string> Undone = Test.Editor.Undo();
		REQUIRE(Undone.has_value());
		CHECK(*Undone == "Asset.Place");
		CHECK(Test.Editor.GetScene().GetAllEntities().empty());
		CHECK_FALSE(Test.Editor.GetHistory().CanUndo());
	}

	TEST_CASE("During a game, Asset.Place puts what it places into the game's copy, and is no step")
	{
		FAssetCommandTest Test;
		Test.Editor.StartPlay();
		REQUIRE(Test.Editor.IsPlaying());

		const WEntity& Placed = Place(Test, R"({"Asset": "Engine/Shapes#Cube", "Location": [0, 2, 0]})");

		CHECK(Placed.GetName() == "Cube");
		CHECK_FALSE(Test.Editor.GetHistory().CanUndo());
		Test.Editor.StopPlay();
		CHECK(Test.Editor.GetScene().GetAllEntities().empty());
	}

	TEST_CASE("Asset.Place puts a copy of a prefab into the scene, its root as the prefab saved it, resting on a floor")
	{
		FAssetCommandTest Test;
		REQUIRE(Test.Import(Test.WriteText("Crate.wwprefab", CratePrefabText), "Prefabs").HasSucceeded());

		const FCommandResult Result = Test.Execute(
			"Asset.Place", R"({"Asset": "Prefabs/Crate.wwprefab", "Location": [3, 0, 4], "Normal": [0, 1, 0]})");

		INFO("Error: ", Result.GetError());
		REQUIRE(Result.HasSucceeded());
		CHECK(WriteTestJson(Result.GetValue()) == R"({"Id":1,"Warnings":[]})");
		const WEntity* const Root = Test.Editor.GetScene().FindEntityById(1);
		REQUIRE(Root != nullptr);
		// The root keeps its own name, not the file's, and its rotation and scale.
		CHECK(Root->GetName() == "Crate Root");
		CHECK(Root->GetParent() == nullptr);
		const FTransform& Transform = Root->GetRelativeTransform();
		CHECK(Transform.Rotation == FQuat(0.0f, 0.0f, 1.0f, 0.0f));
		CHECK(Transform.Scale == FVector3f(2.0f));
		// The lid's box, two metres along each side with its middle at (0, 0.5, -1) from the root, stands on the floor
		// with its middle over Location.
		CheckNear(Transform.Location, FVector(3.0, 0.5, 5.0));
		REQUIRE(Root->GetChildren().size() == 1);
		const WEntity& Lid = *Root->GetChildren()[0];
		CHECK(Lid.GetName() == "Lid");
		const WStaticMeshComponent& Component = GetMeshComponent(Lid);
		REQUIRE(Component.Mesh != nullptr);
		CHECK(Component.Mesh->GetAssetPath() == "Engine/Shapes#Cube");
		CheckNear(Component.GetWorldBounds().Min, FVector(2.0, 0.0, 3.0));
	}

	TEST_CASE("Asset.Place puts a prefab at Location without Normal, below a parent, as one step that undo takes back")
	{
		FAssetCommandTest Test;
		REQUIRE(Test.Import(Test.WriteText("Crate.wwprefab", CratePrefabText), "Prefabs").HasSucceeded());
		REQUIRE(Test.Execute("Entity.Create", R"({"Name": "Room"})").HasSucceeded());
		REQUIRE(
			Test.Execute("Object.SetProperty",
					R"({"Object": 1, "Property": "RelativeTransform", "Value": {"Location": [10, 0, 0], "Rotation": [1, 0, 0, 0], "Scale": [1, 1, 1]}})")
				.HasSucceeded());

		const WEntity& Root = Place(Test, R"({"Asset": "Prefabs/Crate.wwprefab", "Parent": 1, "Location": [1, 2, 3]})");

		REQUIRE(Root.GetParent() != nullptr);
		CHECK(Root.GetParent()->GetId() == 1);
		CHECK(Root.GetName() == "Crate Root");
		CheckNear(Root.GetRelativeTransform().Location, FVector(1.0, 2.0, 3.0));
		CheckNear(Root.GetWorldLocation(), FVector(11.0, 2.0, 3.0));
		CHECK(Root.GetRelativeTransform().Scale == FVector3f(2.0f));

		const std::optional<std::string> Undone = Test.Editor.Undo();
		REQUIRE(Undone.has_value());
		CHECK(*Undone == "Asset.Place");
		CHECK(Test.Editor.GetScene().GetAllEntities().size() == 1);
		CHECK(Test.Editor.GetScene().GetComponents<WStaticMeshComponent>().empty());
	}

	TEST_CASE("Asset.Place returns what the copy of a prefab warned of, and keeps a component whose class is not found")
	{
		FAssetCommandTest Test;
		const std::string_view Text = R"({"Format": "WhiteWolfPrefab", "Version": 2, "Entities": [
			{"Id": 1, "Properties": {"Name": "Odd"}, "Components": [
				{"Id": 2, "Class": "WNoSuchComponent", "Properties": {"Speed": 2.5}}]}]})";
		REQUIRE(Test.Import(Test.WriteText("Odd.wwprefab", Text)).HasSucceeded());

		const FCommandResult Result = Test.Execute("Asset.Place", R"({"Asset": "Odd.wwprefab"})");

		INFO("Error: ", Result.GetError());
		REQUIRE(Result.HasSucceeded());
		CHECK(WriteTestJson(Result.GetValue()) ==
			R"({"Id":1,"Warnings":["component 2 of entity 1: the class WNoSuchComponent may be a class of the )"
			R"(scripts, which are not loaded; its data is kept and will be saved again unchanged"]})");
		const WEntity* const Root = Test.Editor.GetScene().FindEntityById(1);
		REQUIRE(Root != nullptr);
		CHECK(Root->GetName() == "Odd");
		CHECK(Root->GetComponents().size() == 1);
	}

	TEST_CASE("During a game, Asset.Place puts a copy of a prefab into the game's copy, and is no step")
	{
		FAssetCommandTest Test;
		REQUIRE(Test.Import(Test.WriteText("Crate.wwprefab", CratePrefabText), "Prefabs").HasSucceeded());
		REQUIRE(Test.Execute("Entity.Create", R"({"Name": "Room"})").HasSucceeded());
		const std::string EditedBefore = FSceneSerializer::SaveToText(Test.Editor.GetScene());
		const std::vector<std::string> StepsBefore = Test.Editor.GetHistory().GetUndoStepNames();
		Test.Editor.StartPlay();
		REQUIRE(Test.Editor.IsPlaying());

		const WEntity& Root = Place(Test, R"({"Asset": "Prefabs/Crate.wwprefab", "Location": [0, 2, 0]})");

		CHECK(Root.GetName() == "Crate Root");
		CHECK(Root.GetScene() == &Test.Editor.GetScene());
		CHECK(Test.Editor.GetScene().GetAllEntities().size() == 3);
		CHECK(Test.Editor.GetHistory().GetUndoStepNames() == StepsBefore);
		Test.Editor.StopPlay();
		CHECK(FSceneSerializer::SaveToText(Test.Editor.GetScene()) == EditedBefore);
		CHECK(Test.Editor.GetHistory().GetUndoStepNames() == StepsBefore);
	}

	TEST_CASE("Asset.Place gives a reference inside a prefab's tree the copy of what it names")
	{
		FAssetCommandTest Test;
		// The prefab's root refers to its child, the prefab's 3, which is another identifier in a scene that has
		// entities already.
		const std::string_view Text = R"({"Format": "WhiteWolfPrefab", "Version": 2, "Entities": [
			{"Id": 1, "Properties": {"Name": "Crate"}, "Components": [
				{"Id": 2, "Class": "WEditorTestComponent", "Properties": {"TargetEntity": 3}}]},
			{"Id": 3, "Parent": 1, "Properties": {"Name": "Lid"}, "Components": []}]})";
		REQUIRE(Test.Import(Test.WriteText("Crate.wwprefab", Text), "Prefabs").HasSucceeded());
		for (const std::string_view Name : {"First", "Second", "Third"})
		{
			REQUIRE(Test.Execute("Entity.Create", std::format(R"({{"Name": "{}"}})", Name)).HasSucceeded());
		}

		const WEntity& Root = Place(Test, R"({"Asset": "Prefabs/Crate.wwprefab"})");

		REQUIRE(Root.GetChildren().size() == 1);
		const WEntity* const Lid = Root.GetChildren()[0];
		CHECK(Lid->GetId() != 3);
		const WEditorTestComponent* const Component = Root.FindComponent<WEditorTestComponent>();
		REQUIRE(Component != nullptr);
		CHECK(Component->TargetEntity.Get() == Lid);
	}

	TEST_CASE("Asset.Place with Normal leaves a prefab that shows nothing with its root at Location")
	{
		FAssetCommandTest Test;
		const std::string_view Text = R"({"Format": "WhiteWolfPrefab", "Version": 2, "Entities": [
			{"Id": 1, "Properties": {"Name": "Lamp"}, "Components": [
				{"Id": 2, "Class": "WPointLightComponent", "Properties": {}}]}]})";
		REQUIRE(Test.Import(Test.WriteText("Lamp.wwprefab", Text), "Prefabs").HasSucceeded());
		const std::vector<std::string> StepsBefore = Test.Editor.GetHistory().GetUndoStepNames();

		const FCommandResult Result = Test.Execute(
			"Asset.Place", R"({"Asset": "Prefabs/Lamp.wwprefab", "Location": [1, 2, 3], "Normal": [0, 1, 0]})");

		INFO("Error: ", Result.GetError());
		REQUIRE(Result.HasSucceeded());
		CHECK(WriteTestJson(Result.GetValue()) == R"({"Id":1,"Warnings":[]})");
		const WEntity* const Root = Test.Editor.GetScene().FindEntityById(1);
		REQUIRE(Root != nullptr);
		CHECK(Root->GetWorldLocation() == FVector(1.0, 2.0, 3.0));
		std::vector<std::string> Steps = StepsBefore;
		Steps.push_back("Asset.Place");
		CHECK(Test.Editor.GetHistory().GetUndoStepNames() == Steps);
	}

	TEST_CASE("Asset.Place says why it cannot place an asset, and places nothing")
	{
		FAssetCommandTest Test;
		REQUIRE(Test.Import(Test.WriteSquareWithExternalFiles("Square.gltf")).HasSucceeded());
		REQUIRE(Test.Import(Test.WritePicture("Wood.png")).HasSucceeded());
		REQUIRE(Test.Import(Test.WriteMaterial("Red.wwmaterial")).HasSucceeded());
		std::string ArgumentText;
		std::string ExpectedError;
		// Of the failure to read a model, the sentence is known as far as the reason, which is the importer's own.
		bool bIsWholeSentence = true;

		SUBCASE("A picture")
		{
			ArgumentText = R"({"Asset": "Wood.png"})";
			ExpectedError =
				"\"Wood.png\" is a picture, which is not placed: a material shows it, as one of its textures.";
		}
		SUBCASE("A picture as data")
		{
			ArgumentText = R"({"Asset": "Wood.png#Linear"})";
			ExpectedError =
				"\"Wood.png#Linear\" is a picture, which is not placed: a material shows it, as one of its textures.";
		}
		SUBCASE("A material file")
		{
			ArgumentText = R"({"Asset": "Red.wwmaterial"})";
			ExpectedError = "\"Red.wwmaterial\" is a material, which is not placed: it is the Material of a "
							"WStaticMeshComponent, which Object.SetProperty sets.";
		}
		SUBCASE("A material of a model")
		{
			ArgumentText = R"({"Asset": "Square.gltf#Materials/0"})";
			ExpectedError = "\"Square.gltf#Materials/0\" is a material, which is not placed: it is the Material of a "
							"WStaticMeshComponent, which Object.SetProperty sets.";
		}
		SUBCASE("A texture of a model")
		{
			ArgumentText = R"({"Asset": "Square.gltf#Textures/0/Srgb"})";
			ExpectedError = "\"Square.gltf#Textures/0/Srgb\" is a picture, which is not placed: a material shows it, "
							"as one of its textures.";
		}
		SUBCASE("A sound")
		{
			REQUIRE(Test.Import(Test.WriteSound("Click.wav", 1, 48000, {1, 2})).HasSucceeded());
			ArgumentText = R"({"Asset": "Click.wav"})";
			ExpectedError =
				"\"Click.wav\" is a sound, which is not placed: it is heard, and there is nothing of it to see.";
		}
		SUBCASE("A scene")
		{
			REQUIRE(Test.Execute("Scene.Save", R"({"Path": "Levels/Arena.wwscene"})").HasSucceeded());
			ArgumentText = R"({"Asset": "Levels/Arena.wwscene"})";
			ExpectedError = "\"Levels/Arena.wwscene\" is a scene, which is not placed in another: Scene.Open opens it.";
		}
		SUBCASE("A file of the engine's that holds several assets")
		{
			ArgumentText = R"({"Asset": "Engine/Shapes"})";
			ExpectedError = "\"Engine/Shapes\" holds several assets, and one of them is placed: give its path, as "
							"Asset.Describe lists them.";
		}
		SUBCASE("A file of the project's that is no asset file, without a key")
		{
			// The buffer that the model keeps its data in.
			ArgumentText = R"({"Asset": "Square.bin"})";
			ExpectedError = "The asset could not be loaded: \"Square.bin\" is not a kind of file that holds assets.";
		}
		SUBCASE("A name of no asset file that the project does not have")
		{
			ArgumentText = R"({"Asset": "Notes.txt"})";
			ExpectedError = "The asset could not be loaded: \"Notes.txt\" is not a kind of file that holds assets.";
		}
		SUBCASE("A mesh that the model does not have")
		{
			ArgumentText = R"({"Asset": "Square.gltf#Meshes/7/Primitives/0"})";
			ExpectedError =
				"The asset could not be loaded: the file \"Square.gltf\" has no asset \"Meshes/7/Primitives/0\".";
		}
		SUBCASE("A model that the project does not have")
		{
			ArgumentText = R"({"Asset": "Gone.gltf"})";
			ExpectedError = "The file was not placed: the content directory has no file \"Gone.gltf\".";
		}
		SUBCASE("A model that cannot be read")
		{
			WriteTestGltfFile(Test.GetContentDirectory() / "Broken.gltf", "not a model");
			ArgumentText = R"({"Asset": "Broken.gltf"})";
			ExpectedError = "The file was not placed: ";
			bIsWholeSentence = false;
		}
		SUBCASE("Text that is no asset path")
		{
			ArgumentText = R"({"Asset": "../Square.gltf"})";
			ExpectedError = "The asset cannot be placed: \"../Square.gltf\" is not the path of an asset: it must not "
							"have the part \"..\".";
		}
		SUBCASE("A parent that does not exist")
		{
			ArgumentText = R"({"Asset": "Square.gltf", "Parent": 99})";
			ExpectedError = "There is no entity with the identifier 99.";
		}
		SUBCASE("Normal without Location")
		{
			ArgumentText = R"({"Asset": "Square.gltf", "Normal": [0, 1, 0]})";
			ExpectedError = "Normal says which way the surface at Location faces, and is given only with Location.";
		}
		SUBCASE("A Location of two numbers")
		{
			ArgumentText = R"({"Asset": "Square.gltf", "Location": [1, 2]})";
			ExpectedError = "Location must be a position: three finite numbers, as [x, y, z].";
		}
		SUBCASE("A Location that is a word")
		{
			ArgumentText = R"({"Asset": "Square.gltf", "Location": "here"})";
			ExpectedError = "Location must be a position: three finite numbers, as [x, y, z].";
		}
		SUBCASE("A Normal of no length")
		{
			ArgumentText = R"({"Asset": "Square.gltf", "Location": [0, 0, 0], "Normal": [0, 0, 0]})";
			ExpectedError = "Normal must be a direction: three finite numbers that are not all zero, as [x, y, z].";
		}
		SUBCASE("A Normal that is a word")
		{
			ArgumentText = R"({"Asset": "Square.gltf", "Location": [0, 0, 0], "Normal": "up"})";
			ExpectedError = "Normal must be a direction: three finite numbers that are not all zero, as [x, y, z].";
		}
		// What the imports loaded to say which assets the files are is let go of.
		CollectGarbage();
		const int64 EntityCount = static_cast<int64>(Test.Editor.GetScene().GetAllEntities().size());
		const bool bCouldUndo = Test.Editor.GetHistory().CanUndo();

		const FCommandResult Result = Test.Execute("Asset.Place", ArgumentText);

		CHECK_FALSE(Result.HasSucceeded());
		INFO("Error: ", Result.GetError());
		CHECK((bIsWholeSentence ? Result.GetError() == ExpectedError : Result.GetError().starts_with(ExpectedError)));
		CHECK(static_cast<int64>(Test.Editor.GetScene().GetAllEntities().size()) == EntityCount);
		CHECK(Test.Editor.GetHistory().CanUndo() == bCouldUndo);
		// A picture, a material file and a scene are known by the names of their files, and not loaded to be refused.
		CHECK(FAssetManager::FindLoadedPackage("Wood.png") == nullptr);
		CHECK(FAssetManager::FindLoadedPackage("Red.wwmaterial") == nullptr);
	}
}
