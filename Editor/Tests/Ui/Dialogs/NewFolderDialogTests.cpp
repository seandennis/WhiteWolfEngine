#include "Assets/TestAssets.h"
#include "Input/InputEvent.h"
#include "Input/Key.h"
#include "Input/MouseButton.h"
#include "Math/Vector.h"
#include "TestSupport/TestDirectoryListing.h"
#include "Ui/Panels/TestContentBrowser.h"
#include "Ui/TestEditorUi.h"
#include "Ui/UiRectangle.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

// Making a folder is tested as a person does it: with the menu that a right click on a folder of the Content Browser
// opens, and by typing into the window that its entry opens.

namespace
{
	/** Opens the menu of an item of the Content Browser and chooses New Folder..., which the test expects to open. */
	void OpenNewFolderWindow(FContentBrowserTest& Test, std::string_view Item)
	{
		Test.Click(Item, EMouseButton::Right);
		Test.Click("ContentBrowser/Menu/New Folder...");
		REQUIRE(Test.HasItem("NewFolder/Path"));
	}
}

TEST_SUITE("FNewFolderDialog")
{
	TEST_CASE(
		"New Folder in the menu of a folder makes a folder in it under the name it suggests when Enter is pressed")
	{
		FContentBrowserTest Test;
		std::filesystem::create_directories(Test.Content / "Models");
		Test.Refresh();

		OpenNewFolderWindow(Test, "ContentBrowser/Tree/Content/Models");
		// Nothing is made until the user says so.
		CHECK_FALSE(std::filesystem::exists(Test.Content / "Models" / "NewFolder"));
		Test.PressKey(EKey::Enter);

		CHECK_FALSE(Test.HasItem("NewFolder/Path"));
		CHECK(std::filesystem::is_directory(Test.Content / "Models" / "NewFolder"));
		// The browser shows the folder it is in, with it selected.
		CHECK(Test.IsTileSelected("ContentBrowser/Folder/Models/NewFolder"));
		// It is no change to the scene, and no step of the history.
		CHECK_FALSE(Test.Editor.GetHistory().CanUndo());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The name that the window suggests is one that no file or folder of the project has")
	{
		FContentBrowserTest Test;
		std::filesystem::create_directories(Test.Content / "Models" / "NewFolder");
		Test.WriteText("Models/NewFolder2", "A file without an ending");
		Test.Refresh();

		OpenNewFolderWindow(Test, "ContentBrowser/Tree/Content/Models");
		Test.Click("NewFolder/Create");

		CHECK_FALSE(Test.HasItem("NewFolder/Path"));
		CHECK(std::filesystem::is_directory(Test.Content / "Models" / "NewFolder3"));
	}

	TEST_CASE("The folder is made where the menu was opened: at the top, on a tile, and beside the tiles")
	{
		FContentBrowserTest Test;
		std::filesystem::create_directories(Test.Content / "Models");
		Test.Refresh();

		SUBCASE("The row of the top of Content")
		{
			OpenNewFolderWindow(Test, "ContentBrowser/Tree/Content");
			Test.PressKey(EKey::Enter);
			CHECK(std::filesystem::is_directory(Test.Content / "NewFolder"));
			CHECK(Test.IsTileSelected("ContentBrowser/Folder/NewFolder"));
		}
		SUBCASE("The tile of a folder")
		{
			OpenNewFolderWindow(Test, "ContentBrowser/Folder/Models");
			Test.PressKey(EKey::Enter);
			CHECK(std::filesystem::is_directory(Test.Content / "Models" / "NewFolder"));
		}
		SUBCASE("Beside the tiles of a folder, which has none")
		{
			Test.DoubleClick("ContentBrowser/Folder/Models");
			const FUiRectangle Tiles = Test.RequireItem("ContentBrowser/Tiles");
			Test.ClickAt(FVector2D(Tiles.Right - 20.0f, Tiles.Bottom - 20.0f), EMouseButton::Right);
			Test.Click("ContentBrowser/Menu/New Folder...");
			Test.PressKey(EKey::Enter);
			CHECK(std::filesystem::is_directory(Test.Content / "Models" / "NewFolder"));
		}
		CHECK_FALSE(Test.HasItem("NewFolder/Path"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("What is typed in one frame is taken in the order it was typed: a letter before Enter, Backspace first")
	{
		FContentBrowserTest Test;
		Test.Refresh();
		OpenNewFolderWindow(Test, "ContentBrowser/Tree/Content");
		Test.Type("Gol");

		SUBCASE("A letter and then Enter, as a slow frame gets them")
		{
			Test.Input.HandleTypedCharacter(U'd');
			Test.Input.HandleKeyEvent(EKey::Enter, EInputEvent::Pressed);
			Test.DrawFrame();
			Test.Input.HandleKeyEvent(EKey::Enter, EInputEvent::Released);
			Test.DrawFrames(3);

			CHECK(std::filesystem::is_directory(Test.Content / "Gold"));
			CHECK_FALSE(std::filesystem::exists(Test.Content / "Gol"));
		}
		SUBCASE("Backspace and then a letter")
		{
			Test.Input.HandleKeyEvent(EKey::Backspace, EInputEvent::Pressed);
			Test.Input.HandleTypedCharacter(U'x');
			Test.DrawFrame();
			Test.Input.HandleKeyEvent(EKey::Backspace, EInputEvent::Released);
			Test.DrawFrames(3);
			Test.PressKey(EKey::Enter);

			CHECK(std::filesystem::is_directory(Test.Content / "Gox"));
		}
		CHECK_FALSE(Test.HasItem("NewFolder/Path"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A folder that cannot be made keeps the window open, and the log has the reason")
	{
		FContentBrowserTest Test;
		std::filesystem::create_directories(Test.Content / "Models");
		Test.Refresh();

		OpenNewFolderWindow(Test, "ContentBrowser/Tree/Content");
		Test.Type("Models");
		Test.Click("NewFolder/Create");

		CHECK(Test.HasItem("NewFolder/Path"));
		CHECK(CountMessagesBeginningWith(Test.Capture,
				  "LogEditor",
				  "Command Asset.CreateFolder failed: The folder was not made: the project already has a folder") == 1);

		// Another name is made, and closes the window.
		Test.Click("NewFolder/Path");
		Test.Type("Textures");
		Test.PressKey(EKey::Enter);
		CHECK_FALSE(Test.HasItem("NewFolder/Path"));
		CHECK(std::filesystem::is_directory(Test.Content / "Textures"));
	}

	TEST_CASE("With nothing in its field, the window gives no command")
	{
		FContentBrowserTest Test;
		OpenNewFolderWindow(Test, "ContentBrowser/Tree/Content");

		Test.PressKey(EKey::A, {EKey::LeftControl});
		Test.PressKey(EKey::Backspace);
		Test.PressKey(EKey::Enter);
		Test.Click("NewFolder/Create");

		CHECK(Test.HasItem("NewFolder/Path"));
		CHECK(ListTestDirectory(Test.Content) == std::vector<std::string>());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The window opens again without the last reason")
	{
		FContentBrowserTest Test;
		std::filesystem::create_directories(Test.Content / "Models");
		Test.Refresh();
		OpenNewFolderWindow(Test, "ContentBrowser/Tree/Content");
		const float FreshTop = Test.RequireItem("NewFolder/Create").Top;
		Test.Type("Models");
		Test.PressKey(EKey::Enter);
		REQUIRE(Test.RequireItem("NewFolder/Create").Top > FreshTop);
		Test.Click("NewFolder/Cancel");

		OpenNewFolderWindow(Test, "ContentBrowser/Tree/Content");

		CHECK(Test.RequireItem("NewFolder/Create").Top == FreshTop);
	}

	TEST_CASE("Cancel and Escape close the window, and make nothing")
	{
		FContentBrowserTest Test;
		OpenNewFolderWindow(Test, "ContentBrowser/Tree/Content");

		SUBCASE("Cancel")
		{
			Test.Click("NewFolder/Cancel");
		}
		SUBCASE("Escape")
		{
			Test.PressKey(EKey::Escape);
		}

		CHECK_FALSE(Test.HasItem("NewFolder/Path"));
		CHECK(ListTestDirectory(Test.Content) == std::vector<std::string>());
	}
}
