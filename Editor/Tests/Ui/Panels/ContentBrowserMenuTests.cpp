#include "Assets/TestAssets.h"
#include "Core/FileHelper.h"
#include "Input/Key.h"
#include "Input/MouseButton.h"
#include "Json/JsonValue.h"
#include "Json/JsonWriter.h"
#include "Math/Vector.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "Ui/EditorUi.h"
#include "Ui/Panels/TestContentBrowser.h"
#include "Ui/TestClipboard.h"
#include "Ui/TestEditorUi.h"
#include "Ui/UiRectangle.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <format>
#include <initializer_list>
#include <ostream>
#include <string>
#include <string_view>

// The menu of a folder of the Content Browser, which a right click opens, and the Import button: where they are offered
// and where not. The windows that their entries open are tested with the windows.

namespace
{
	/** Returns true if the menu of a folder is open: its three entries are there. */
	bool IsFolderMenuOpen(const FContentBrowserTest& Test)
	{
		return Test.HasItem("ContentBrowser/Menu/New Folder...") &&
			Test.HasItem("ContentBrowser/Menu/New Material...") && Test.HasItem("ContentBrowser/Menu/Import...");
	}

	/** Clicks with the right button beside the tiles, in the corner of their area. */
	void RightClickBesideTiles(FContentBrowserTest& Test)
	{
		const FUiRectangle Tiles = Test.RequireItem("ContentBrowser/Tiles");
		Test.ClickAt(FVector2D(Tiles.Right - 20.0f, Tiles.Bottom - 20.0f), EMouseButton::Right);
	}

	/** Opens the menu of an item, or not, and closes whatever it opened, and says whether it opened. */
	bool OpensFolderMenu(FContentBrowserTest& Test, std::string_view Item)
	{
		Test.Click(Item, EMouseButton::Right);
		const bool bIsOpen = IsFolderMenuOpen(Test);
		Test.PressKey(EKey::Escape);
		return bIsOpen;
	}
}

TEST_SUITE("FContentBrowserPanel menus")
{
	TEST_CASE("A right click on a folder, in the tree or as a tile, or beside the tiles of a folder opens its menu")
	{
		FContentBrowserTest Test;
		std::filesystem::create_directories(Test.Content / "Models");
		Test.Refresh();

		CHECK(OpensFolderMenu(Test, "ContentBrowser/Tree/Content"));
		CHECK(OpensFolderMenu(Test, "ContentBrowser/Tree/Content/Models"));
		CHECK(OpensFolderMenu(Test, "ContentBrowser/Folder/Models"));
		RightClickBesideTiles(Test);
		CHECK(IsFolderMenuOpen(Test));
		Test.PressKey(EKey::Escape);
		CHECK_FALSE(IsFolderMenuOpen(Test));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("No menu of a folder is offered for the files that the engine has built in, a file, or an opened model")
	{
		FContentBrowserTest Test;
		Test.WriteSquare("Crate.gltf");
		Test.WritePicture("Wood.png");
		Test.Refresh();

		CHECK_FALSE(OpensFolderMenu(Test, "ContentBrowser/Tree/Engine"));
		CHECK_FALSE(OpensFolderMenu(Test, "ContentBrowser/Tree/Engine/Shapes"));
		CHECK_FALSE(OpensFolderMenu(Test, "ContentBrowser/Tile/Wood.png"));

		Test.Click("ContentBrowser/Tree/Engine");
		RightClickBesideTiles(Test);
		CHECK_FALSE(IsFolderMenuOpen(Test));

		Test.Click("ContentBrowser/Tree/Content");
		Test.DoubleClick("ContentBrowser/Tile/Crate.gltf");
		REQUIRE(Test.HasItem("ContentBrowser/Tile/Crate.gltf#Materials/0"));
		RightClickBesideTiles(Test);
		CHECK_FALSE(IsFolderMenuOpen(Test));
	}

	TEST_CASE("Import in the menu of a folder imports into that folder")
	{
		FContentBrowserTest Test;
		std::filesystem::create_directories(Test.Content / "Textures");
		Test.Refresh();
		const std::filesystem::path Source = Test.WriteDownload("Oak.png");

		Test.Click("ContentBrowser/Folder/Textures", EMouseButton::Right);
		Test.Click("ContentBrowser/Menu/Import...");
		REQUIRE(Test.HasItem("Import/Source"));
		Test.Type(FFileHelper::PathToUtf8(Source));
		Test.PressKey(EKey::Enter);

		CHECK(std::filesystem::is_regular_file(Test.Content / "Textures" / "Oak.png"));
		CHECK(Test.IsTileSelected("ContentBrowser/Tile/Textures/Oak.png"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A folder with a # in its path has no menu, and inside it nothing is imported or made")
	{
		FContentBrowserTest Test;
		// Folders whose files no asset path can name, as another program may make them.
		std::filesystem::create_directories(Test.Content / "A#B");
		std::filesystem::create_directories(Test.Content / "A##B");
		Test.Refresh();

		for (const char* const Folder : {"A#B", "A##B"})
		{
			CAPTURE(Folder);
			CHECK_FALSE(OpensFolderMenu(Test, std::string("ContentBrowser/Tree/Content/") + Folder));
			CHECK_FALSE(OpensFolderMenu(Test, std::string("ContentBrowser/Folder/") + Folder));

			Test.Click(std::string("ContentBrowser/Tree/Content/") + Folder);
			RightClickBesideTiles(Test);
			CHECK_FALSE(IsFolderMenuOpen(Test));
			Test.Click("ContentBrowser/Import");
			CHECK_FALSE(Test.HasItem("Import/Source"));
			Test.Click("ContentBrowser/Tree/Content");
		}
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The keys that act on entities leave the scene alone while the menu of a folder is open, and once it has "
			  "made something")
	{
		FTestClipboard Clipboard;
		FContentBrowserTest Test;
		Test.Ui->SetClipboard(&Clipboard);
		std::filesystem::create_directories(Test.Content / "Models");
		Test.Refresh();
		const int64 PlayerId =
			RunCommand(Test, "Entity.Create", R"({"Name": "Player"})").FindMember("Id")->GetInteger();
		Test.DrawFrames(3);
		const auto CheckSceneAlone = [&Test, &Clipboard, PlayerId]()
		{
			Test.PressKey(EKey::Delete);
			Test.PressKey(EKey::F2);
			Test.PressKey(EKey::D, {EKey::LeftControl});
			Test.PressKey(EKey::C, {EKey::LeftControl});
			CHECK(Clipboard.WriteCount == 0);
			// Entities that wait on the clipboard are not pasted either.
			Clipboard.Text =
				FJsonWriter::Write(FSceneSerializer::SaveEntitiesToJson(Test.Editor.GetScene(), {PlayerId}));
			Test.PressKey(EKey::V, {EKey::LeftControl});
			CHECK(Test.Editor.GetScene().FindEntityById(PlayerId) != nullptr);
			CHECK(Test.Editor.GetScene().GetRootEntities().size() == 1);
			CHECK_FALSE(Test.HasItem("Outliner/Rename"));
		};

		SUBCASE("With the menu open, after a click into the tree")
		{
			Test.Editor.SetSelection({PlayerId});
			Test.Click("ContentBrowser/Tree/Content/Models");
			Test.Click("ContentBrowser/Tree/Content/Models", EMouseButton::Right);
			REQUIRE(IsFolderMenuOpen(Test));
			CheckSceneAlone();
		}
		SUBCASE("Once the menu has made a folder, after a click on the entity in the outliner")
		{
			Test.Click(std::format("Outliner/{}", PlayerId));
			Test.Click("ContentBrowser/Tree/Content/Models", EMouseButton::Right);
			Test.Click("ContentBrowser/Menu/New Folder...");
			Test.PressKey(EKey::Enter);
			REQUIRE(Test.IsTileSelected("ContentBrowser/Folder/Models/NewFolder"));
			CheckSceneAlone();
		}
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("What a window made is gone to also while the browser is behind the Output Log")
	{
		FContentBrowserTest Test;
		Test.Click("Tab/Output Log");
		std::filesystem::path Content = Test.Content;
		SUBCASE("In the same project")
		{
			// Nothing more: the browser is behind the Output Log.
			CHECK_FALSE(Test.HasItem("ContentBrowser/Tiles"));
		}
		SUBCASE("In a project opened while the browser was behind")
		{
			Content = CreateTestProject(Test.Editor, Test.Directory.GetPath(), "Second");
			Test.DrawFrames(3);
		}

		Test.Click("Menu/File");
		Test.Click("Menu/File/New Material...");
		Test.PressKey(EKey::Enter);
		REQUIRE(std::filesystem::is_regular_file(Content / "Materials" / "NewMaterial.wwmaterial"));
		Test.Click("Tab/Content Browser");

		CHECK(Test.IsTileSelected("ContentBrowser/Tile/Materials/NewMaterial.wwmaterial"));
	}

	TEST_CASE("What a window made is shown whole from wherever the browser was, and whatever narrowed it")
	{
		FContentBrowserTest Test;
		SUBCASE("A search")
		{
			Test.Click("ContentBrowser/Search");
			Test.Type("nothing like it");
			REQUIRE(Test.HasItem("ContentBrowser/NothingFound"));
		}
		SUBCASE("Kinds")
		{
			Test.Click("ContentBrowser/Filters");
			Test.Click("ContentBrowser/Filters/Pictures");
			Test.PressKey(EKey::Escape);
			REQUIRE(Test.HasItem("ContentBrowser/NothingFound"));
		}
		SUBCASE("A file that the engine has built in, opened")
		{
			Test.Click("ContentBrowser/Tree/Engine/Shapes");
			REQUIRE(Test.HasItem("ContentBrowser/Tile/Engine/Shapes#Cube"));
		}

		Test.Click("Menu/File");
		Test.Click("Menu/File/New Material...");
		Test.PressKey(EKey::Enter);

		CHECK(Test.IsTileSelected("ContentBrowser/Tile/Materials/NewMaterial.wwmaterial"));
		CHECK_FALSE(Test.HasItem("ContentBrowser/NothingFound"));
		// The narrowing has ended: the folder above shows its folders.
		Test.Click("ContentBrowser/Tree/Content");
		CHECK(Test.HasItem("ContentBrowser/Folder/Materials"));
	}

	TEST_CASE("Folders and materials are made with the menu while a game plays, which goes on")
	{
		FContentBrowserTest Test;
		RunCommand(Test, "Play.Start");

		Test.Click("ContentBrowser/Tree/Content", EMouseButton::Right);
		Test.Click("ContentBrowser/Menu/New Folder...");
		Test.PressKey(EKey::Enter);
		Test.Click("ContentBrowser/Tree/Content", EMouseButton::Right);
		Test.Click("ContentBrowser/Menu/New Material...");
		Test.PressKey(EKey::Enter);

		CHECK(std::filesystem::is_directory(Test.Content / "NewFolder"));
		CHECK(std::filesystem::is_regular_file(Test.Content / "NewMaterial.wwmaterial"));
		CHECK(Test.IsTileSelected("ContentBrowser/Tile/NewMaterial.wwmaterial"));
		CHECK(Test.Editor.IsPlaying());
	}
}
