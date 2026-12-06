#include "Assets/TestAssets.h"
#include "Core/FileHelper.h"
#include "Input/Key.h"
#include "TestSupport/TestDirectoryListing.h"
#include "Ui/EditorUi.h"
#include "Ui/Panels/TestContentBrowser.h"
#include "Ui/TestClipboard.h"
#include "Ui/TestEditorUi.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <string>
#include <vector>

// Importing is tested as a person does it: with the Content Browser's Import button, and by typing into the window that
// it opens. The file comes from beside the project, where a download would be.

namespace
{
	/** Opens the window with the Content Browser's Import button, which the test expects to open it. */
	void OpenImportWindow(FContentBrowserTest& Test)
	{
		Test.Click("ContentBrowser/Import");
		REQUIRE(Test.HasItem("Import/Source"));
	}
}

TEST_SUITE("FImportDialog")
{
	TEST_CASE("Import opens the window for the folder that is shown, and Enter imports the file there and selects it")
	{
		FContentBrowserTest Test;
		Test.WritePicture("Textures/Wood.png");
		Test.Refresh();
		Test.DoubleClick("ContentBrowser/Folder/Textures");
		const std::filesystem::path Source = Test.WriteDownload("Oak.png");

		OpenImportWindow(Test);
		Test.Type(FFileHelper::PathToUtf8(Source));
		// Nothing is imported until the user says so.
		CHECK_FALSE(std::filesystem::exists(Test.Content / "Textures" / "Oak.png"));
		Test.PressKey(EKey::Enter);

		CHECK_FALSE(Test.HasItem("Import/Source"));
		CHECK(std::filesystem::is_regular_file(Test.Content / "Textures" / "Oak.png"));
		CHECK(Test.IsTileSelected("ContentBrowser/Tile/Textures/Oak.png"));
		// It is no change to the scene, and no step of the history.
		CHECK_FALSE(Test.Editor.GetHistory().CanUndo());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The path of a file that was copied in another program is pasted into the window with Ctrl+V")
	{
		FTestClipboard Clipboard;
		FContentBrowserTest Test;
		Test.Ui->SetClipboard(&Clipboard);
		const std::filesystem::path Source = Test.WriteDownload("Oak.png");
		Clipboard.Text = FFileHelper::PathToUtf8(Source);

		OpenImportWindow(Test);
		Test.PressKey(EKey::V, {EKey::LeftControl});
		Test.PressKey(EKey::Enter);

		CHECK_FALSE(Test.HasItem("Import/Source"));
		CHECK(std::filesystem::is_regular_file(Test.Content / "Oak.png"));
		// The field read the clipboard and left it as it was.
		CHECK(Clipboard.WriteCount == 0);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A folder typed into the window that is not there is made, and the browser goes to it")
	{
		FContentBrowserTest Test;
		const std::filesystem::path Source = Test.WriteDownload("Oak.png");

		OpenImportWindow(Test);
		Test.Type(FFileHelper::PathToUtf8(Source));
		Test.Click("Import/Folder");
		Test.Type("Textures/Bark");
		Test.Click("Import/Import");

		CHECK_FALSE(Test.HasItem("Import/Source"));
		CHECK(std::filesystem::is_regular_file(Test.Content / "Textures" / "Bark" / "Oak.png"));
		CHECK(Test.IsTileSelected("ContentBrowser/Tile/Textures/Bark/Oak.png"));
		// The tree is open down to the folder.
		CHECK(Test.HasItem("ContentBrowser/Tree/Content/Textures/Bark"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A folder typed over the one that the window opened with is the one, also when Enter is pressed in it")
	{
		FContentBrowserTest Test;
		Test.WritePicture("Textures/Wood.png");
		Test.Refresh();
		Test.DoubleClick("ContentBrowser/Folder/Textures");
		const std::filesystem::path Source = Test.WriteDownload("Oak.png");

		OpenImportWindow(Test);
		Test.Type(FFileHelper::PathToUtf8(Source));
		// A click into the field selects what it holds, and what is typed takes its place.
		Test.Click("Import/Folder");
		Test.Type("Bark");
		Test.PressKey(EKey::Enter);

		CHECK_FALSE(Test.HasItem("Import/Source"));
		CHECK(std::filesystem::is_regular_file(Test.Content / "Bark" / "Oak.png"));
		CHECK_FALSE(std::filesystem::exists(Test.Content / "TexturesBark"));
		CHECK(Test.IsTileSelected("ContentBrowser/Tile/Bark/Oak.png"));
	}

	TEST_CASE("With no file in its field, the window gives no command")
	{
		FContentBrowserTest Test;
		OpenImportWindow(Test);

		Test.PressKey(EKey::Enter);
		Test.Click("Import/Import");

		CHECK(Test.HasItem("Import/Source"));
		CHECK(ListTestDirectory(Test.Content) == std::vector<std::string>());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The window opens again with nothing in the field for the file, and without the last reason")
	{
		FContentBrowserTest Test;
		OpenImportWindow(Test);
		const float FreshTop = Test.RequireItem("Import/Import").Top;
		Test.Type(FFileHelper::PathToUtf8(Test.Directory.GetPath() / "Downloads" / "Nowhere.png"));
		Test.PressKey(EKey::Enter);
		REQUIRE(Test.RequireItem("Import/Import").Top > FreshTop);
		Test.Click("Import/Cancel");

		OpenImportWindow(Test);

		CHECK(Test.RequireItem("Import/Import").Top == FreshTop);
		Test.PressKey(EKey::Enter);
		CHECK(Test.HasItem("Import/Source"));
		CHECK(CountLoggedProblems(Test.Capture) == 1);
	}

	TEST_CASE("A file that cannot be imported keeps the window open, and the log has the reason")
	{
		FContentBrowserTest Test;
		const std::filesystem::path Missing = Test.Directory.GetPath() / "Downloads" / "Nowhere.png";

		OpenImportWindow(Test);
		Test.Type(FFileHelper::PathToUtf8(Missing));
		Test.PressKey(EKey::Enter);

		CHECK(Test.HasItem("Import/Source"));
		CHECK(CountMessagesBeginningWith(Test.Capture, "LogEditor", "Command Asset.Import failed: There is no file") ==
			1);

		// A file that is there is imported from the same window, which then closes.
		const std::filesystem::path Source = Test.WriteDownload("Oak.png");
		Test.Click("Import/Source");
		Test.PressKey(EKey::A, {EKey::LeftControl});
		Test.Type(FFileHelper::PathToUtf8(Source));
		Test.Click("Import/Import");
		CHECK_FALSE(Test.HasItem("Import/Source"));
		CHECK(std::filesystem::is_regular_file(Test.Content / "Oak.png"));
	}

	TEST_CASE("Cancel and Escape close the window, and import nothing")
	{
		FContentBrowserTest Test;
		const std::filesystem::path Source = Test.WriteDownload("Oak.png");
		OpenImportWindow(Test);
		Test.Type(FFileHelper::PathToUtf8(Source));

		SUBCASE("Cancel")
		{
			Test.Click("Import/Cancel");
		}
		SUBCASE("Escape")
		{
			Test.PressKey(EKey::Escape);
		}

		CHECK_FALSE(Test.HasItem("Import/Source"));
		CHECK(ListTestDirectory(Test.Content) == std::vector<std::string>());
	}

	TEST_CASE("Import does nothing where the place is no folder of a project")
	{
		SUBCASE("Without a project")
		{
			FEditorUiTest Test;
			Test.Click("ContentBrowser/Import");
			CHECK_FALSE(Test.HasItem("Import/Source"));
		}
		SUBCASE("At the top of Engine")
		{
			FContentBrowserTest Test;
			Test.Click("ContentBrowser/Tree/Engine");
			Test.Click("ContentBrowser/Import");
			CHECK_FALSE(Test.HasItem("Import/Source"));
		}
		SUBCASE("In a model that is opened")
		{
			FContentBrowserTest Test;
			Test.WriteSquare("Crate.gltf");
			Test.Refresh();
			Test.DoubleClick("ContentBrowser/Tile/Crate.gltf");
			REQUIRE(Test.HasItem("ContentBrowser/Tile/Crate.gltf#Materials/0"));
			Test.Click("ContentBrowser/Import");
			CHECK_FALSE(Test.HasItem("Import/Source"));
		}
	}

	TEST_CASE("A file is imported while a game plays, which goes on")
	{
		FContentBrowserTest Test;
		const std::filesystem::path Source = Test.WriteDownload("Oak.png");
		RunCommand(Test, "Play.Start");

		OpenImportWindow(Test);
		Test.Type(FFileHelper::PathToUtf8(Source));
		Test.PressKey(EKey::Enter);

		CHECK(std::filesystem::is_regular_file(Test.Content / "Oak.png"));
		CHECK(Test.IsTileSelected("ContentBrowser/Tile/Oak.png"));
		CHECK(Test.Editor.IsPlaying());
	}
}
