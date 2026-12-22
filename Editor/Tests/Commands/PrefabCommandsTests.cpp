#include "Assets/AssetManager.h"
#include "Assets/AssetPackage.h"
#include "Assets/TestAssets.h"
#include "Commands/CommandResult.h"
#include "Commands/TestAssetCommands.h"
#include "Core/FileHelper.h"
#include "Core/FileStamp.h"
#include "Editor.h"
#include "History/UndoHistory.h"
#include "Json/JsonReader.h"
#include "Json/JsonValue.h"
#include "Json/JsonWriter.h"
#include "Object/GarbageCollector.h"
#include "Object/ObjectGlobals.h"
#include "Rendering/Material.h"
#include "Rendering/StaticMesh.h"
#include "Rendering/StaticMeshComponent.h"
#include "Scene/Entity.h"
#include "Scene/Prefab.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "TestEditorObjects.h"
#include "TestSupport/ScopedLogCapture.h"
#include "TestSupport/TestDirectoryListing.h"

#include <doctest/doctest.h>

#include <cstddef>
#include <filesystem>
#include <format>
#include <optional>
#include <ostream>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace
{
	/**
	 * Returns every file and folder of the project's content directory, by its path below it with forward slashes,
	 * in the order of the paths.
	 */
	std::vector<std::string> ListContent(const FAssetCommandTest& Test)
	{
		return ListTestDirectory(Test.GetContentDirectory());
	}

	/** Returns the text of a file of the content directory. */
	std::string ReadContentFile(const FAssetCommandTest& Test, const std::string& File)
	{
		std::string Text;
		std::string Error;
		INFO("Error: ", Error);
		REQUIRE(
			FFileHelper::LoadFileToString(Test.GetContentDirectory() / FFileHelper::PathFromUtf8(File), Text, Error));
		return Text;
	}

	/** Gives the editor Asset.CreatePrefab of an entity, with Overwrite where it is given. */
	FCommandResult CreatePrefab(
		FAssetCommandTest& Test, int64 EntityId, const std::string& Path, std::optional<bool> bOverwrite = std::nullopt)
	{
		FJsonValue Arguments = FJsonValue::MakeObject();
		Arguments.SetMember("Entity", EntityId);
		Arguments.SetMember("Path", Path);
		if (bOverwrite.has_value())
		{
			Arguments.SetMember("Overwrite", *bOverwrite);
		}
		return Test.Editor.ExecuteCommand("Asset.CreatePrefab", Arguments);
	}

	/** Returns the text that a prefab file of an entity has: its document as a scene file is written. */
	std::string MakePrefabText(const WEntity& Root)
	{
		FJsonValue Document;
		std::string Error;
		INFO("Error: ", Error);
		REQUIRE(FSceneSerializer::SavePrefabToJson(Root, Document, Error));
		return FJsonWriter::Write(Document, EJsonFormat::Pretty) + "\n";
	}

	/** Returns the lines of a text. */
	std::vector<std::string> SplitLines(const std::string& Text)
	{
		std::vector<std::string> Lines;
		std::istringstream Stream(Text);
		for (std::string Line; std::getline(Stream, Line);)
		{
			Lines.push_back(Line);
		}
		return Lines;
	}

	/** A prefab that a test holds in the root set for as long as it lives, as something that uses it would. */
	class FHeldPrefab
	{
	public:
		explicit FHeldPrefab(const std::string& AssetPath)
		{
			std::string Error;
			HeldPrefab = FAssetManager::Load<WPrefab>(AssetPath, Error);
			INFO("Error: ", Error);
			REQUIRE(HeldPrefab != nullptr);
			HeldPrefab->AddToRoot();
		}

		~FHeldPrefab()
		{
			HeldPrefab->RemoveFromRoot();
		}

		FHeldPrefab(const FHeldPrefab&) = delete;
		FHeldPrefab& operator=(const FHeldPrefab&) = delete;

		WPrefab& Get() const
		{
			return *HeldPrefab;
		}

	private:
		WPrefab* HeldPrefab = nullptr;
	};

	/** Makes "Crate" at the root of the editor's scene, with a child "Lid", and returns the root. */
	WEntity& MakeCrate(FAssetCommandTest& Test)
	{
		WScene& Scene = Test.Editor.GetScene();
		WEntity* const Root = Scene.CreateEntity("Crate");
		REQUIRE(Root != nullptr);
		REQUIRE(Scene.CreateEntity("Lid", Root) != nullptr);
		return *Root;
	}
}

TEST_SUITE("Asset commands for prefabs")
{
	TEST_CASE("Asset.CreatePrefab writes an entity with everything below it as a prefab file, which is no step")
	{
		FAssetCommandTest Test;
		WEntity& Root = MakeCrate(Test);
		FTransform Transform = Root.GetRelativeTransform();
		Transform.Location = FVector(4.0, 1.0, -2.0);
		Root.SetRelativeTransform(Transform);
		const std::string SceneBefore = FSceneSerializer::SaveToText(Test.Editor.GetScene());
		const std::vector<std::string> StepsBefore = Test.Editor.GetHistory().GetUndoStepNames();
		const int64 RevisionBefore = Test.Editor.GetContentRevision();

		const FCommandResult Result = CreatePrefab(Test, Root.GetId(), "Prefabs/Crate.wwprefab");

		INFO("Error: ", Result.GetError());
		REQUIRE(Result.HasSucceeded());
		CHECK(WriteTestJson(Result.GetValue()) == R"({"File":"Prefabs/Crate.wwprefab","Warnings":[]})");
		// The folder that was not there is made, and the file is the prefab's document as a scene file is written.
		CHECK(ListContent(Test) == std::vector<std::string>{"Prefabs", "Prefabs/Crate.wwprefab"});
		CHECK(ReadContentFile(Test, "Prefabs/Crate.wwprefab") == MakePrefabText(Root));
		CHECK(Test.Editor.GetContentRevision() != RevisionBefore);
		// Writing a file is no change to the scene, and no step of the history.
		CHECK(FSceneSerializer::SaveToText(Test.Editor.GetScene()) == SceneBefore);
		CHECK(Test.Editor.GetHistory().GetUndoStepNames() == StepsBefore);

		// It is an asset of the project, which Asset.Place puts into the scene.
		const FCommandResult Described = Test.Execute("Asset.Describe", R"({"File": "Prefabs/Crate.wwprefab"})");
		REQUIRE(Described.HasSucceeded());
		CHECK(WriteTestJson(Described.GetValue()) ==
			R"({"File":"Prefabs/Crate.wwprefab","Assets":[{"Path":"Prefabs/Crate.wwprefab","Class":"WPrefab"}],)"
			R"("Warnings":[]})");
	}

	TEST_CASE("Asset.CreatePrefab writes a reference out of the tree as null, and returns its warning")
	{
		FAssetCommandTest Test;
		WEntity& Root = MakeCrate(Test);
		WEntity* const Outside = Test.Editor.GetScene().CreateEntity("Outside");
		REQUIRE(Outside != nullptr);
		WEditorTestComponent* const Component = Root.AddComponent<WEditorTestComponent>();
		REQUIRE(Component != nullptr);
		Component->TargetEntity = Outside;
		// The warning is the prefab writer's own.
		FJsonValue Expected;
		std::string Error;
		std::vector<std::string> ExpectedWarnings;
		REQUIRE(FSceneSerializer::SavePrefabToJson(Root, Expected, Error, &ExpectedWarnings));
		REQUIRE(ExpectedWarnings.size() == 1);
		CHECK(ExpectedWarnings[0].find("TargetEntity") != std::string::npos);
		CHECK(ExpectedWarnings[0].find("'Outside'") != std::string::npos);

		const FCommandResult Result = CreatePrefab(Test, Root.GetId(), "Crate.wwprefab");

		INFO("Error: ", Result.GetError());
		REQUIRE(Result.HasSucceeded());
		const FJsonValue* const Warnings = Result.GetValue().FindMember("Warnings");
		REQUIRE(Warnings != nullptr);
		REQUIRE(Warnings->GetElements().size() == 1);
		CHECK(Warnings->GetElements()[0].GetString() == ExpectedWarnings[0]);
		FJsonValue Document;
		REQUIRE(FJsonReader::Parse(ReadContentFile(Test, "Crate.wwprefab"), Document, Error));
		const FJsonValue* const Entities = Document.FindMember("Entities");
		REQUIRE(Entities != nullptr);
		const FJsonValue& Written = Entities->GetElements()[0].FindMember("Components")->GetElements()[0];
		const FJsonValue* const Target = Written.FindMember("Properties")->FindMember("TargetEntity");
		REQUIRE(Target != nullptr);
		CHECK(Target->IsNull());
	}

	TEST_CASE("Asset.CreatePrefab needs a project")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		WEntity* const Root = Editor.GetScene().CreateEntity("Crate");
		REQUIRE(Root != nullptr);
		FJsonValue Arguments = FJsonValue::MakeObject();
		Arguments.SetMember("Entity", Root->GetId());
		Arguments.SetMember("Path", "Prefabs/Crate.wwprefab");

		const FCommandResult Result = Editor.ExecuteCommand("Asset.CreatePrefab", Arguments);

		CHECK_FALSE(Result.HasSucceeded());
		CHECK(Result.GetError() ==
			"No project is open, and assets belong to a project. Create one with Project.New or "
			"open one with Project.Open.");
	}

	TEST_CASE("Asset.CreatePrefab says why it cannot make a prefab, and leaves the project, the scene and the history")
	{
		FAssetCommandTest Test;
		WEntity& Root = MakeCrate(Test);
		REQUIRE(CreatePrefab(Test, Root.GetId(), "Prefabs/A.wwprefab").HasSucceeded());
		const std::string FileBefore = ReadContentFile(Test, "Prefabs/A.wwprefab");
		// The file is written over by what it would not be: the root renamed.
		Root.SetName("Changed");
		const std::vector<std::string> ContentBefore = ListContent(Test);
		const std::string SceneBefore = FSceneSerializer::SaveToText(Test.Editor.GetScene());
		const std::vector<std::string> StepsBefore = Test.Editor.GetHistory().GetUndoStepNames();
		const int64 RevisionBefore = Test.Editor.GetContentRevision();
		int64 EntityId = Root.GetId();
		std::string Path;
		std::string Expected;

		SUBCASE("An entity that is not there")
		{
			EntityId = 99;
			Path = "Prefabs/B.wwprefab";
			Expected = "There is no entity with the identifier 99.";
		}
		SUBCASE("A path that leads out of the content directory")
		{
			Path = "../Out.wwprefab";
			Expected = "The prefab was not created: \"../Out.wwprefab\" is not the path of an asset: it must not have "
					   "the part \"..\".";
		}
		SUBCASE("A path with a key")
		{
			Path = "Prefabs/A.wwprefab#Key";
			Expected = "The prefab was not created: \"Prefabs/A.wwprefab#Key\" names an asset inside a file, and a "
					   "prefab is a file of its own.";
		}
		SUBCASE("A name with another ending")
		{
			Path = "Prefabs/A.json";
			Expected = "The prefab was not created: the name of a prefab file ends in \".wwprefab\", as in "
					   "\"Prefabs/Crate.wwprefab\", and \"Prefabs/A.json\" does not.";
		}
		SUBCASE("A name that Windows takes for a device")
		{
			Path = "Prefabs/NUL.wwprefab";
			Expected =
				"The prefab was not created: the name \"NUL.wwprefab\" is the device NUL to Windows, which keeps "
				"no file or folder under it.";
		}
		SUBCASE("A file that is there, without Overwrite")
		{
			Path = "Prefabs/A.wwprefab";
			Expected = "The prefab was not created: the project already has a file \"Prefabs/A.wwprefab\", and "
					   "Overwrite was not given.";
		}

		const FCommandResult Result = CreatePrefab(Test, EntityId, Path);

		CHECK_FALSE(Result.HasSucceeded());
		CHECK(Result.GetError() == Expected);
		CHECK(ListContent(Test) == ContentBefore);
		CHECK(ReadContentFile(Test, "Prefabs/A.wwprefab") == FileBefore);
		CHECK(FSceneSerializer::SaveToText(Test.Editor.GetScene()) == SceneBefore);
		CHECK(Test.Editor.GetHistory().GetUndoStepNames() == StepsBefore);
		CHECK(Test.Editor.GetContentRevision() == RevisionBefore);
	}

	TEST_CASE("Asset.CreatePrefab with Overwrite false refuses a file that is there, as without it")
	{
		FAssetCommandTest Test;
		WEntity& Root = MakeCrate(Test);
		REQUIRE(CreatePrefab(Test, Root.GetId(), "Crate.wwprefab").HasSucceeded());
		const std::string FileBefore = ReadContentFile(Test, "Crate.wwprefab");
		Root.SetName("Changed");

		const FCommandResult Result = CreatePrefab(Test, Root.GetId(), "Crate.wwprefab", false);

		CHECK_FALSE(Result.HasSucceeded());
		CHECK(Result.GetError() ==
			"The prefab was not created: the project already has a file \"Crate.wwprefab\", "
			"and Overwrite was not given.");
		CHECK(ReadContentFile(Test, "Crate.wwprefab") == FileBefore);
	}

	TEST_CASE("Asset.CreatePrefab refuses a folder that the project spells otherwise, where the file system takes the "
			  "one for the other")
	{
		FAssetCommandTest Test;
		const WEntity& Root = MakeCrate(Test);
		REQUIRE(CreatePrefab(Test, Root.GetId(), "Prefabs/Crate.wwprefab").HasSucceeded());
		// Whether the file system takes one spelling for another is asked of the directory, so that the test holds on
		// every file system.
		std::error_code ErrorCode;
		const bool bIgnoresCapitals = std::filesystem::exists(Test.GetContentDirectory() / "PREFABS", ErrorCode);
		CAPTURE(bIgnoresCapitals);

		const FCommandResult Result = CreatePrefab(Test, Root.GetId(), "prefabs/A.wwprefab");

		if (bIgnoresCapitals)
		{
			CHECK_FALSE(Result.HasSucceeded());
			CHECK(Result.GetError() ==
				"The prefab was not created: the content directory has no folder \"prefabs\", "
				"only one whose name is spelt differently.");
			CHECK(ListContent(Test) == std::vector<std::string>{"Prefabs", "Prefabs/Crate.wwprefab"});
		}
		else
		{
			CHECK(Result.HasSucceeded());
			CHECK(ListContent(Test) ==
				std::vector<std::string>{"Prefabs", "Prefabs/Crate.wwprefab", "prefabs", "prefabs/A.wwprefab"});
		}
	}

	TEST_CASE("Asset.CreatePrefab refuses a path whose prefab is still in use although its file is gone")
	{
		FAssetCommandTest Test;
		const WEntity& Root = MakeCrate(Test);
		REQUIRE(CreatePrefab(Test, Root.GetId(), "Prefabs/Gone.wwprefab").HasSucceeded());
		std::optional<FHeldPrefab> Held;
		Held.emplace("Prefabs/Gone.wwprefab");
		REQUIRE(std::filesystem::remove(Test.GetContentDirectory() / "Prefabs" / "Gone.wwprefab"));
		const std::vector<std::string> ContentBefore = ListContent(Test);
		std::string Path = "Prefabs/Gone.wwprefab";
		std::optional<bool> bOverwrite;
		std::string Expected =
			"The prefab was not created: \"Prefabs/Gone.wwprefab\" is still in use although its file is gone.";

		SUBCASE("Without Overwrite")
		{
		}
		SUBCASE("With Overwrite")
		{
			bOverwrite = true;
		}
		SUBCASE("In other capitals")
		{
			Path = "Prefabs/GONE.wwprefab";
			bOverwrite = true;
			Expected = "The prefab was not created: \"Prefabs/GONE.wwprefab\" differs only in capitals from "
					   "\"Prefabs/Gone.wwprefab\", which is still in use although its file is gone.";
		}

		// A collection that something before asked for is done, so that the one after the refusal is the refusal's.
		RunRequestedCollection();

		const FCommandResult Result = CreatePrefab(Test, Root.GetId(), Path, bOverwrite);

		CHECK_FALSE(Result.HasSucceeded());
		CHECK(Result.GetError() == Expected);
		CHECK(ListContent(Test) == ContentBefore);

		// Once nothing uses it, the path is free after the collection that the refusal asked for.
		Held.reset();
		RunRequestedCollection();
		CHECK(CreatePrefab(Test, Root.GetId(), Path, bOverwrite).HasSucceeded());
	}

	TEST_CASE("Asset.CreatePrefab refuses a tree that holds a component whose class is not found")
	{
		FAssetCommandTest Test;
		const std::string_view Text = R"({"Format": "WhiteWolfPrefab", "Version": 2, "Entities": [
			{"Id": 1, "Properties": {"Name": "Odd"}, "Components": []},
			{"Id": 2, "Parent": 1, "Properties": {"Name": "Wheel"}, "Components": [
				{"Id": 3, "Class": "WNoSuchComponent", "Properties": {"Speed": 2.5}}]}]})";
		REQUIRE(Test.Import(Test.WriteText("Odd.wwprefab", Text)).HasSucceeded());
		const FCommandResult Placed = Test.Execute("Asset.Place", R"({"Asset": "Odd.wwprefab"})");
		REQUIRE(Placed.HasSucceeded());
		const int64 RootId = Placed.GetValue().FindMember("Id")->GetInteger();
		const WEntity* const Root = Test.Editor.GetScene().FindEntityById(RootId);
		REQUIRE(Root != nullptr);
		REQUIRE(Root->GetChildren().size() == 1);
		const WEntity& Wheel = *Root->GetChildren()[0];
		const std::vector<std::string> ContentBefore = ListContent(Test);

		const FCommandResult Result = CreatePrefab(Test, RootId, "Prefabs/Odd.wwprefab");

		CHECK_FALSE(Result.HasSucceeded());
		CHECK(Result.GetError() ==
			std::format("The prefab was not created: entity {} 'Wheel' has a component of the class WNoSuchComponent, "
						"which is not available, and a prefab cannot hold it: its data may name objects by identifiers "
						"that the prefab does not keep.",
				Wheel.GetId()));
		CHECK(ListContent(Test) == ContentBefore);
	}

	TEST_CASE("Asset.CreatePrefab is refused while a game plays, and writes nothing")
	{
		FAssetCommandTest Test;
		const WEntity& Root = MakeCrate(Test);
		const int64 RootId = Root.GetId();
		Test.Editor.StartPlay();
		REQUIRE(Test.Editor.IsPlaying());
		std::optional<bool> bOverwrite;
		SUBCASE("Without Overwrite")
		{
		}
		SUBCASE("With Overwrite")
		{
			bOverwrite = true;
		}

		const FCommandResult Result = CreatePrefab(Test, RootId, "Prefabs/Crate.wwprefab", bOverwrite);

		CHECK_FALSE(Result.HasSucceeded());
		CHECK(Result.GetError() ==
			"Asset.CreatePrefab cannot be given while a game plays, because it would act on what waits unchanged until "
			"the game stops: the scene being edited, its file, its history, the project, a material or a prefab. "
			"Play.Stop stops the game.");
		CHECK(ListContent(Test).empty());
		Test.Editor.StopPlay();
	}

	TEST_CASE("Asset.CreatePrefab that cannot write its file leaves no folder behind, and the folders that were there")
	{
		FAssetCommandTest Test;
		const WEntity& Root = MakeCrate(Test);
		std::string Folder;
		SUBCASE("Into folders that are not there")
		{
		}
		SUBCASE("Into a folder that is there")
		{
			REQUIRE(Test.Execute("Asset.CreateFolder", R"({"Path": "Prefabs"})").HasSucceeded());
		}
		const std::vector<std::string> ContentBefore = ListContent(Test);

		// No file system takes a name of three hundred letters, so the file cannot be written into the folders that
		// were made for it.
		const FCommandResult Result =
			CreatePrefab(Test, Root.GetId(), "Prefabs/Deeper/" + std::string(300, 'a') + ".wwprefab");

		CHECK_FALSE(Result.HasSucceeded());
		CHECK(Result.GetError().starts_with("The prefab was not created: cannot "));
		CHECK(ListContent(Test) == ContentBefore);
	}

	TEST_CASE("Asset.CreatePrefab with Overwrite writes over the file and gives the loaded prefab the new tree")
	{
		FAssetCommandTest Test;
		REQUIRE(Test.Import(Test.WriteMaterial("Red.wwmaterial"), "Materials").HasSucceeded());
		WEntity& Root = MakeCrate(Test);
		REQUIRE(CreatePrefab(Test, Root.GetId(), "Prefabs/Crate.wwprefab").HasSucceeded());
		std::optional<FHeldPrefab> Held;
		Held.emplace("Prefabs/Crate.wwprefab");
		// The new tree shows a cube in a material that the tree before did not name.
		WEntity* const Lid = Root.GetChildren()[0];
		WStaticMeshComponent* const Mesh = Lid->AddComponent<WStaticMeshComponent>();
		REQUIRE(Mesh != nullptr);
		std::string Error;
		Mesh->Mesh = FAssetManager::Load<WStaticMesh>(FAssetManager::CubeShape, Error);
		Mesh->Material = FAssetManager::Load<WMaterial>("Materials/Red.wwmaterial", Error);
		REQUIRE(Mesh->Material != nullptr);
		const std::string NewText = MakePrefabText(Root);

		const FCommandResult Result = CreatePrefab(Test, Root.GetId(), "Prefabs/Crate.wwprefab", true);

		INFO("Error: ", Result.GetError());
		REQUIRE(Result.HasSucceeded());
		CHECK(WriteTestJson(Result.GetValue()) == R"({"File":"Prefabs/Crate.wwprefab","Warnings":[]})");
		CHECK(ReadContentFile(Test, "Prefabs/Crate.wwprefab") == NewText);
		// The prefab that is held is the file as it is now.
		const WAssetPackage* const Package = Held->Get().GetPackage();
		REQUIRE(Package != nullptr);
		CHECK(Package->GetFileStamp() == FFileStamp::Read(Test.GetContentDirectory() / "Prefabs" / "Crate.wwprefab"));

		// Held alone, with the scene that named the material gone and the material's file removed, it spawns the new
		// tree with the material that it holds, and reads no file.
		REQUIRE(Test.Execute("Scene.New").HasSucceeded());
		CollectGarbage();
		REQUIRE(std::filesystem::remove(Test.GetContentDirectory() / "Materials" / "Red.wwmaterial"));
		const FScopedLogCapture Capture;
		const FCommandResult Placed = Test.Execute("Asset.Place", R"({"Asset": "Prefabs/Crate.wwprefab"})");
		INFO("Error: ", Placed.GetError());
		REQUIRE(Placed.HasSucceeded());
		const FJsonValue* const PlacedWarnings = Placed.GetValue().FindMember("Warnings");
		REQUIRE(PlacedWarnings != nullptr);
		CHECK(PlacedWarnings->GetElements().empty());
		CHECK(CountLoggedProblems(Capture) == 0);
		const WEntity* const PlacedRoot =
			Test.Editor.GetScene().FindEntityById(Placed.GetValue().FindMember("Id")->GetInteger());
		REQUIRE(PlacedRoot != nullptr);
		REQUIRE(PlacedRoot->GetChildren().size() == 1);
		const WStaticMeshComponent* const PlacedMesh =
			PlacedRoot->GetChildren()[0]->FindComponent<WStaticMeshComponent>();
		REQUIRE(PlacedMesh != nullptr);
		REQUIRE(PlacedMesh->Material != nullptr);
		CHECK(PlacedMesh->Material->GetAssetPath() == "Materials/Red.wwmaterial");
		Held.reset();
	}

	TEST_CASE("A model placed, made a prefab and the prefab placed give the same entities, identifiers aside")
	{
		FAssetCommandTest Test;
		REQUIRE(Test.Import(Test.WriteSquare("Square.gltf"), "Models").HasSucceeded());
		// Both are placed with the same Location, resting on a floor.
		const auto Place = [&Test](std::string_view Asset)
		{
			return Test.Execute(
				"Asset.Place", std::format(R"({{"Asset": "{}", "Location": [2, 0, -3], "Normal": [0, 1, 0]}})", Asset));
		};
		const FCommandResult Model = Place("Models/Square.gltf");
		REQUIRE(Model.HasSucceeded());
		const WEntity* const ModelRoot =
			Test.Editor.GetScene().FindEntityById(Model.GetValue().FindMember("Id")->GetInteger());
		REQUIRE(ModelRoot != nullptr);
		REQUIRE(CreatePrefab(Test, ModelRoot->GetId(), "Prefabs/Square.wwprefab").HasSucceeded());

		const FCommandResult Prefab = Place("Prefabs/Square.wwprefab");

		INFO("Error: ", Prefab.GetError());
		REQUIRE(Prefab.HasSucceeded());
		const WEntity* const PrefabRoot =
			Test.Editor.GetScene().FindEntityById(Prefab.GetValue().FindMember("Id")->GetInteger());
		REQUIRE(PrefabRoot != nullptr);
		CHECK(PrefabRoot->GetId() != ModelRoot->GetId());
		// The two trees, written with numbers in the place of their identifiers, are the same text, and their roots
		// are at the same place.
		CHECK(MakePrefabText(*PrefabRoot) == MakePrefabText(*ModelRoot));
		CHECK(PrefabRoot->GetRelativeTransform() == ModelRoot->GetRelativeTransform());
	}

	TEST_CASE("A prefab placed, changed and written over its file differs from the file before only where it changed")
	{
		FAssetCommandTest Test;
		WScene& Scene = Test.Editor.GetScene();
		WEntity* const Original = Scene.CreateEntity("Crate");
		REQUIRE(Original != nullptr);
		for (const std::string_view Name : {"Left", "Right"})
		{
			WEntity* const Child = Scene.CreateEntity(std::string(Name), Original);
			REQUIRE(Child != nullptr);
			REQUIRE(Child->AddComponent<WEditorTestComponent>() != nullptr);
		}
		REQUIRE(CreatePrefab(Test, Original->GetId(), "Prefabs/Crate.wwprefab").HasSucceeded());
		const std::string TextBefore = ReadContentFile(Test, "Prefabs/Crate.wwprefab");
		const FCommandResult Placed = Test.Execute("Asset.Place", R"({"Asset": "Prefabs/Crate.wwprefab"})");
		REQUIRE(Placed.HasSucceeded());
		const WEntity* const Copy = Scene.FindEntityById(Placed.GetValue().FindMember("Id")->GetInteger());
		REQUIRE(Copy != nullptr);
		REQUIRE(Copy->GetChildren().size() == 2);
		const WEditorTestComponent* const Right = Copy->GetChildren()[1]->FindComponent<WEditorTestComponent>();
		REQUIRE(Right != nullptr);
		REQUIRE(Test.Execute("Object.SetProperty",
						std::format(R"({{"Object": {}, "Property": "Health", "Value": 7}})", Right->GetId()))
					.HasSucceeded());

		const FCommandResult Result = CreatePrefab(Test, Copy->GetId(), "Prefabs/Crate.wwprefab", true);

		INFO("Error: ", Result.GetError());
		REQUIRE(Result.HasSucceeded());
		const std::vector<std::string> LinesBefore = SplitLines(TextBefore);
		const std::vector<std::string> LinesAfter = SplitLines(ReadContentFile(Test, "Prefabs/Crate.wwprefab"));
		REQUIRE(LinesAfter.size() == LinesBefore.size());
		std::vector<std::string> Changed;
		for (std::size_t Index = 0; Index < LinesAfter.size(); ++Index)
		{
			if (LinesAfter[Index] != LinesBefore[Index])
			{
				Changed.push_back(LinesBefore[Index] + " -> " + LinesAfter[Index]);
			}
		}
		REQUIRE(Changed.size() == 1);
		CHECK(Changed[0].find("\"Health\": 100") != std::string::npos);
		CHECK(Changed[0].find("\"Health\": 7") != std::string::npos);
	}
}
