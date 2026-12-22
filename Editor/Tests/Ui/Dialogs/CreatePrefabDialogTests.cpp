#include "Assets/AssetManager.h"
#include "Assets/TestAssets.h"
#include "Core/FileHelper.h"
#include "Editor.h"
#include "Input/InputEvent.h"
#include "Input/Key.h"
#include "Input/MouseButton.h"
#include "Json/JsonReader.h"
#include "Json/JsonValue.h"
#include "Logging/LogMessage.h"
#include "Logging/LogVerbosity.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Object/ObjectGlobals.h"
#include "Scene/Entity.h"
#include "Scene/Prefab.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "TestSupport/TestDirectoryListing.h"
#include "Ui/Panels/TestContentBrowser.h"
#include "Ui/Panels/TestViewport.h"
#include "Ui/TestEditorUi.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <format>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

// Making a prefab is tested as a person does it: with the menu of a row of the outliner, and by typing into the window
// it opens. The tests read no text: what the field opens with is the file that Enter makes.

namespace
{
	/** Returns the name of the row of an entity in the outliner. */
	std::string Row(int64 EntityId)
	{
		return std::format("Outliner/{}", EntityId);
	}

	/**
	 * Adds an entity that shows the engine's cube, so that the picture of its prefab is drawn without a word, a way
	 * from where the viewport looks, and returns its identifier.
	 */
	int64 AddCube(FEditorUiTest& Test, const char* Name)
	{
		const int64 EntityId = AddShape(Test, Name, FAssetManager::CubeShape, FVector(0.0, -50.0, 0.0));
		Test.DrawFrames(3);
		return EntityId;
	}

	/** Opens the menu of an entity's row and chooses Create Prefab..., which the test expects to open the window. */
	void OpenCreatePrefabWindow(FEditorUiTest& Test, int64 EntityId)
	{
		Test.Click(Row(EntityId), EMouseButton::Right);
		Test.Click("Outliner/Menu/Create Prefab...");
		REQUIRE(Test.HasItem("CreatePrefab/Path"));
	}

	/** Returns the warnings that have been logged, in their order. */
	std::vector<std::string> GetLoggedWarnings(const FEditorUiTest& Test)
	{
		std::vector<std::string> Warnings;
		for (const FLogMessage& Message : Test.Capture.GetMessages())
		{
			if (Message.Verbosity == ELogVerbosity::Warning)
			{
				Warnings.push_back(Message.Text);
			}
		}
		return Warnings;
	}

	/** Returns the name of the root of a prefab file of the project, which the test expects to be there. */
	std::string ReadRootName(const FContentBrowserTest& Test, const std::string& File)
	{
		std::string Text;
		std::string Error;
		INFO("File: ", File, ", error: ", Error);
		REQUIRE(FFileHelper::LoadFileToString(Test.Content / FFileHelper::PathFromUtf8(File), Text, Error));
		FJsonValue Document;
		REQUIRE(FJsonReader::Parse(Text, Document, Error));
		const FJsonValue* const Entities = Document.FindMember("Entities");
		REQUIRE(Entities != nullptr);
		REQUIRE_FALSE(Entities->GetElements().empty());
		// The root is the first entity of a prefab, and its name one of its properties.
		const FJsonValue* const Properties = Entities->GetElements()[0].FindMember("Properties");
		REQUIRE(Properties != nullptr);
		const FJsonValue* const Name = Properties->FindMember("Name");
		REQUIRE(Name != nullptr);
		return Name->GetString();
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

		const WPrefab& Get() const
		{
			return *HeldPrefab;
		}

	private:
		WPrefab* HeldPrefab = nullptr;
	};
}

TEST_SUITE("FCreatePrefabDialog")
{
	TEST_CASE("Create Prefab in the menu of a row opens the window with the entity's name in the folder of prefabs")
	{
		FContentBrowserTest Test;
		const int64 Crate = AddCube(Test, "Crate");

		OpenCreatePrefabWindow(Test, Crate);
		// Nothing is made until the user says so.
		CHECK_FALSE(std::filesystem::exists(Test.Content / "Prefabs"));
		Test.PressKey(EKey::Enter);

		CHECK_FALSE(Test.HasItem("CreatePrefab/Path"));
		CHECK(ListTestDirectory(Test.Content / "Prefabs") == std::vector<std::string>{"Crate.wwprefab"});
		CHECK(ReadRootName(Test, "Prefabs/Crate.wwprefab") == "Crate");
		// It is no change to the scene, and no step of the history.
		CHECK_FALSE(Test.Editor.GetHistory().CanUndo());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A name that cannot name a prefab's file has the window suggest one of its own, which is free")
	{
		FContentBrowserTest Test;
		std::string Name;
		SUBCASE("The name of a device")
		{
			Name = "NUL";
		}
		SUBCASE("A name with the mark of a key")
		{
			Name = "Crate#Lid";
		}
		SUBCASE("A name with a slash, which would put the file into a folder")
		{
			Name = "A/B";
		}
		SUBCASE("A name with a character that Windows keeps out of the names of files")
		{
			Name = "Crate?";
		}
		INFO("Name: ", Name);
		const int64 EntityId = AddCube(Test, Name.c_str());

		OpenCreatePrefabWindow(Test, EntityId);
		Test.PressKey(EKey::Enter);

		CHECK_FALSE(Test.HasItem("CreatePrefab/Path"));
		CHECK(ListTestDirectory(Test.Content / "Prefabs") == std::vector<std::string>{"NewPrefab.wwprefab"});
		CHECK(ReadRootName(Test, "Prefabs/NewPrefab.wwprefab") == Name);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The name that the window suggests is one that no file of the project has, with a number after it")
	{
		FContentBrowserTest Test;
		std::string Name;
		std::string Taken;
		std::string Expected;
		SUBCASE("The entity's name")
		{
			Name = "Crate";
			Taken = "Crate.wwprefab";
			Expected = "Crate2.wwprefab";
		}
		SUBCASE("The window's own name")
		{
			Name = "NUL";
			Taken = "NewPrefab.wwprefab";
			Expected = "NewPrefab2.wwprefab";
		}
		const int64 EntityId = AddCube(Test, Name.c_str());
		RunCommand(
			Test, "Asset.CreatePrefab", std::format(R"({{"Entity": {}, "Path": "Prefabs/{}"}})", EntityId, Taken));

		OpenCreatePrefabWindow(Test, EntityId);
		Test.PressKey(EKey::Enter);

		CHECK_FALSE(Test.HasItem("CreatePrefab/Path"));
		CHECK(ListTestDirectory(Test.Content / "Prefabs") == std::vector<std::string>{Taken, Expected});
	}

	TEST_CASE("Create, or Enter, makes the prefab, closes the window and has the Content Browser select its file")
	{
		FContentBrowserTest Test;
		const int64 Crate = AddCube(Test, "Crate");

		OpenCreatePrefabWindow(Test, Crate);
		SUBCASE("Create")
		{
			Test.Click("CreatePrefab/Create");
		}
		SUBCASE("Enter")
		{
			Test.PressKey(EKey::Enter);
		}

		CHECK_FALSE(Test.HasItem("CreatePrefab/Path"));
		CHECK(Test.IsTileSelected("ContentBrowser/Tile/Prefabs/Crate.wwprefab"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("What is typed replaces the suggestion, and a name without the ending is given it")
	{
		FContentBrowserTest Test;
		const int64 Crate = AddCube(Test, "Crate");

		OpenCreatePrefabWindow(Test, Crate);
		Test.Type("Props/Barrel");
		Test.Click("CreatePrefab/Create");

		CHECK_FALSE(Test.HasItem("CreatePrefab/Path"));
		CHECK(ListTestDirectory(Test.Content / "Props") == std::vector<std::string>{"Barrel.wwprefab"});
		CHECK_FALSE(std::filesystem::exists(Test.Content / "Prefabs"));
	}

	TEST_CASE("The prefab is of the row that the menu was opened on, not of the entity that was selected last")
	{
		FContentBrowserTest Test;
		const int64 Lamp = AddCube(Test, "Lamp");
		const int64 Crate = AddCube(Test, "Crate");
		Test.Editor.SetSelection({Lamp, Crate});
		Test.DrawFrames(3);

		OpenCreatePrefabWindow(Test, Lamp);
		// A right click on a row that is selected leaves what is selected as it is.
		REQUIRE(Test.Editor.GetSelection() == std::vector<int64>{Lamp, Crate});
		Test.PressKey(EKey::Enter);

		CHECK_FALSE(Test.HasItem("CreatePrefab/Path"));
		CHECK(ListTestDirectory(Test.Content / "Prefabs") == std::vector<std::string>{"Lamp.wwprefab"});
		CHECK(ReadRootName(Test, "Prefabs/Lamp.wwprefab") == "Lamp");
	}

	TEST_CASE(
		"A file that is there is refused until the box says to replace it, which the window unticks when it opens")
	{
		FContentBrowserTest Test;
		const int64 Crate = AddCube(Test, "Crate");
		const int64 Barrel = AddCube(Test, "Barrel");
		RunCommand(
			Test, "Asset.CreatePrefab", std::format(R"({{"Entity": {}, "Path": "Prefabs/Crate.wwprefab"}})", Crate));
		const FHeldPrefab Held("Prefabs/Crate.wwprefab");

		// Unticked, the file that is there is refused: the window stays open with the command's sentence.
		OpenCreatePrefabWindow(Test, Barrel);
		CHECK_FALSE(Test.HasItem("CreatePrefab/Error"));
		Test.Type("Prefabs/Crate");
		Test.Click("CreatePrefab/Create");
		CHECK(Test.HasItem("CreatePrefab/Path"));
		CHECK(Test.HasItem("CreatePrefab/Error"));
		CHECK(GetLoggedWarnings(Test) ==
			std::vector<std::string>{
				"Command Asset.CreatePrefab failed: The prefab was not created: the project already "
				"has a file \"Prefabs/Crate.wwprefab\", and Overwrite was not given."});
		CHECK(ReadRootName(Test, "Prefabs/Crate.wwprefab") == "Crate");

		// Ticked, Create writes over the file, and the prefab that is held is the new tree.
		Test.Click("CreatePrefab/Replace");
		Test.Click("CreatePrefab/Create");
		CHECK_FALSE(Test.HasItem("CreatePrefab/Path"));
		CHECK_FALSE(Test.HasItem("CreatePrefab/Error"));
		CHECK(ReadRootName(Test, "Prefabs/Crate.wwprefab") == "Barrel");
		WScene* const Scene = NewObject<WScene>();
		std::string Error;
		const WEntity* const Spawned = FSceneSerializer::SpawnPrefab(Held.Get(), *Scene, FTransform(), nullptr, Error);
		INFO("Error: ", Error);
		REQUIRE(Spawned != nullptr);
		CHECK(Spawned->GetName() == "Barrel");
		Scene->Destroy();

		// Opened again, the box is unticked: the same file is refused once more, and the window stays.
		OpenCreatePrefabWindow(Test, Crate);
		CHECK_FALSE(Test.HasItem("CreatePrefab/Error"));
		Test.Type("Prefabs/Crate");
		Test.Click("CreatePrefab/Create");
		CHECK(Test.HasItem("CreatePrefab/Path"));
		CHECK(Test.HasItem("CreatePrefab/Error"));
		CHECK(GetLoggedWarnings(Test).size() == 2);
		CHECK(ReadRootName(Test, "Prefabs/Crate.wwprefab") == "Barrel");
		Test.PressKey(EKey::Escape);
		CHECK_FALSE(Test.HasItem("CreatePrefab/Path"));
	}

	TEST_CASE("Cancel and Escape close the window, and make nothing")
	{
		FContentBrowserTest Test;
		const int64 Crate = AddCube(Test, "Crate");

		OpenCreatePrefabWindow(Test, Crate);
		SUBCASE("Cancel")
		{
			Test.Click("CreatePrefab/Cancel");
		}
		SUBCASE("Escape")
		{
			Test.PressKey(EKey::Escape);
		}

		CHECK_FALSE(Test.HasItem("CreatePrefab/Path"));
		CHECK_FALSE(std::filesystem::exists(Test.Content / "Prefabs"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Create Prefab cannot be chosen while no project is open")
	{
		FEditorUiTest Test;
		const int64 Crate = AddCube(Test, "Crate");

		Test.Click(Row(Crate), EMouseButton::Right);
		Test.Click("Outliner/Menu/Create Prefab...");

		// The entry was not chosen: the menu is still open, and no window opened.
		CHECK(Test.HasItem("Outliner/Menu/Create Prefab..."));
		CHECK_FALSE(Test.HasItem("CreatePrefab/Path"));
	}

	TEST_CASE("Create Prefab cannot be chosen while a game plays")
	{
		FContentBrowserTest Test;
		const int64 Crate = AddCube(Test, "Crate");
		Test.Editor.StartPlay();
		Test.DrawFrames(3);

		// The game's copy of the entity has the identifier of the entity.
		Test.Click(Row(Crate), EMouseButton::Right);
		Test.Click("Outliner/Menu/Create Prefab...");

		CHECK(Test.HasItem("Outliner/Menu/Create Prefab..."));
		CHECK_FALSE(Test.HasItem("CreatePrefab/Path"));
		Test.PressKey(EKey::Escape);
		Test.Click("Toolbar/Stop");
		CHECK_FALSE(Test.Editor.IsPlaying());
		CHECK_FALSE(Test.HasItem("CreatePrefab/Path"));
		CHECK_FALSE(std::filesystem::exists(Test.Content / "Prefabs"));
	}

	TEST_CASE(
		"A game that Alt+P begins in the frame after Create Prefab was chosen opens no window, during it or after")
	{
		FContentBrowserTest Test;
		const int64 Crate = AddCube(Test, "Crate");
		Test.Click(Row(Crate), EMouseButton::Right);

		// The entry is chosen as the button comes up over it, in the frame of which the menu is still the last picture.
		// In the next frame Alt+P goes down: the menu bar plays the game first in a frame, and then sees what the
		// outliner asked of it in the frame before.
		Test.MoveMouse(Test.RequireItem("Outliner/Menu/Create Prefab...").GetCenter());
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Released);
		Test.DrawFrame();
		Test.Input.HandleKeyEvent(EKey::LeftAlt, EInputEvent::Pressed);
		Test.Input.HandleKeyEvent(EKey::P, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.Input.HandleKeyEvent(EKey::P, EInputEvent::Released);
		Test.Input.HandleKeyEvent(EKey::LeftAlt, EInputEvent::Released);
		Test.DrawFrames(3);

		REQUIRE(Test.Editor.IsPlaying());
		CHECK_FALSE(Test.HasItem("CreatePrefab/Path"));
		Test.Click("Toolbar/Stop");
		REQUIRE_FALSE(Test.Editor.IsPlaying());
		Test.DrawFrames(3);
		CHECK_FALSE(Test.HasItem("CreatePrefab/Path"));
		CHECK_FALSE(std::filesystem::exists(Test.Content / "Prefabs"));
	}
}
