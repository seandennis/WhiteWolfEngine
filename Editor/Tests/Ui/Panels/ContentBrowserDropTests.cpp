#include "Assets/TestAssets.h"
#include "Core/FileHelper.h"
#include "Editor.h"
#include "Input/InputEvent.h"
#include "Input/Key.h"
#include "Input/MouseButton.h"
#include "Json/JsonValue.h"
#include "Logging/LogMessage.h"
#include "Logging/LogVerbosity.h"
#include "Math/Color.h"
#include "Math/Vector.h"
#include "Rendering/Image.h"
#include "Rendering/ImageFile.h"
#include "Rendering/TestGltfFiles.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "TestSupport/ScopedLogCapture.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "TestSupport/TestDirectoryListing.h"
#include "Ui/EditorUi.h"
#include "Ui/Panels/TestContentBrowser.h"
#include "Ui/Panels/TestViewport.h"
#include "Ui/TestEditorUi.h"
#include "Ui/UiRectangle.h"
#include "Viewport/ViewportCamera.h"

#include <doctest/doctest.h>

#include <cstdlib>
#include <filesystem>
#include <format>
#include <initializer_list>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

// Files dropped on the Content Browser from another program, as Explorer drops them: the window is told where the mouse
// is and what was dropped, in one frame. The window's own part, the system telling it, cannot be driven in the test
// run.

namespace
{
	/**
	 * How many pixels the parts of the bar of the progress that are done and that are not may differ by when half of
	 * the files are done: the one pixel where they meet, which is of neither colour, and the rounding of the bar.
	 */
	constexpr int32 MaxHalfDifference = 4;

	/** How many files a test drops that does something else while they are imported. */
	constexpr int32 LongDropFileCount = 20;

	/** Returns how many warnings have been logged that have a text in them. */
	int32 CountWarningsWith(const FScopedLogCapture& Capture, std::string_view Text)
	{
		int32 Count = 0;
		for (const FLogMessage& Message : Capture.GetMessages())
		{
			if (Message.Verbosity == ELogVerbosity::Warning && Message.Text.find(Text) != std::string::npos)
			{
				++Count;
			}
		}
		return Count;
	}

	/** The accent, which the part of the bar of the progress that is done is in: a blue, as what is selected is. */
	bool IsAccent(FColor Pixel)
	{
		return Pixel.B > 150 && Pixel.R < 60;
	}

	/** As dark as the recess of a field, which the part of the bar of the progress that is not done is. */
	bool IsRecess(FColor Pixel)
	{
		return Pixel.R < 25 && Pixel.G < 25 && Pixel.B < 25;
	}

	/**
	 * Returns how many pixels of the row across the middle of the progress in the status bar, which goes through its
	 * bar, are of a colour that a test of pixels says. The test fails if the status bar shows no progress.
	 */
	template <typename PixelTestType>
	int32 CountProgressPixels(const FEditorUiTest& Test, PixelTestType IsWanted)
	{
		const FUiRectangle Tasks = Test.RequireItem("StatusBar/Tasks/Importing");
		const FImage Picture = Test.ReadPicture();
		const int32 Row = static_cast<int32>((Tasks.Top + Tasks.Bottom) / 2.0f);
		int32 Count = 0;
		for (int32 X = static_cast<int32>(Tasks.Left); X < static_cast<int32>(Tasks.Right); ++X)
		{
			Count += IsWanted(Picture.GetPixel(X, Row)) ? 1 : 0;
		}
		return Count;
	}

	/**
	 * Draws frames until no file that was dropped waits to be imported, which the status bar then no longer says: at
	 * most one for each file and one in which they are shown waiting.
	 */
	void DrawUntilImported(FEditorUiTest& Test, int32 FileCount)
	{
		for (int32 Index = 0; Index <= FileCount && Test.HasItem("StatusBar/Tasks/Importing"); ++Index)
		{
			Test.DrawFrame();
		}
		REQUIRE_FALSE(Test.HasItem("StatusBar/Tasks/Importing"));
	}

	/**
	 * Writes a model beside the project that keeps its data in two files beside it, and returns the three: the model,
	 * its buffer and its picture.
	 *
	 * @param Folder The folder below the downloads that the model is in; "" for the downloads themselves.
	 * @param Picture Where the picture is, from the model's folder, as the model names it.
	 */
	std::vector<std::filesystem::path> WriteDownloadedModel(
		const FContentBrowserTest& Test, const std::string& Folder, const std::string& Picture)
	{
		const std::filesystem::path Directory =
			Test.Directory.GetPath() / "Downloads" / FFileHelper::PathFromUtf8(Folder);
		const FTestGltfBuffer Buffer = MakeTestSquareBuffer();
		WriteTestGltfFile(Directory / "Square.bin",
			std::string_view(reinterpret_cast<const char*>(Buffer.Bytes.data()), Buffer.Bytes.size()));
		const std::filesystem::path PicturePath =
			Test.WriteDownload(Folder.empty() ? Picture : std::format("{}/{}", Folder, Picture));

		FTestGltf Gltf;
		Gltf.More = std::format(R"("images": [{{"uri": "{}"}}], "textures": [{{"source": 0}}], )", Picture);
		Gltf.Materials = R"([{"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}}])";
		WriteTestGltfFile(Directory / "Square.gltf",
			Gltf.Build(std::format(R"({{"byteLength": {}, "uri": "Square.bin"}})", Buffer.Bytes.size())));
		return {Directory / "Square.gltf", Directory / "Square.bin", PicturePath};
	}

	/** Makes the folders that the tests of where files go drop them on, and has the browser show them. */
	void MakeFolders(FContentBrowserTest& Test)
	{
		for (const char* const Folder : {"Materials", "Models", "Textures"})
		{
			std::filesystem::create_directories(Test.Content / Folder);
		}
		Test.Refresh();
	}

	/**
	 * Leaves the view in the middle of something, one thing in each subcase, and goes to another program, as the user
	 * does who then drags files from Explorer: Explorer has the keyboard then. Returns the folder that the view shows.
	 */
	std::filesystem::path LeaveViewForExplorer(FContentBrowserTest& Test)
	{
		std::filesystem::path Shown = Test.Content;
		SUBCASE("While the list of kinds is open")
		{
			Test.Click("ContentBrowser/Filters");
			REQUIRE(Test.HasItem("ContentBrowser/Filters/Pictures"));
		}
		SUBCASE("While the field to search with has the keyboard")
		{
			Test.Click("ContentBrowser/Search");
		}
		SUBCASE("While the keyboard's mark is on another folder")
		{
			// The click shows Materials, and the arrow takes the mark to the row of Models.
			Test.Click("ContentBrowser/Tree/Content/Materials");
			Test.PressKey(EKey::Down);
			Shown /= "Materials";
		}
		Test.Input.HandleFocusLost();
		Test.DrawFrame();
		return Shown;
	}
}

TEST_SUITE("FContentBrowserPanel drops")
{
	TEST_CASE(
		"Files dropped beside the tiles are imported into the folder shown, one in each frame, and the last selected")
	{
		FContentBrowserTest Test;
		Test.WritePicture("Textures/Wood.png");
		Test.Refresh();
		Test.DoubleClick("ContentBrowser/Folder/Textures");
		const std::filesystem::path Oak = Test.WriteDownload("Oak.png");
		const std::filesystem::path Pine = Test.WriteDownload("Pine.png");

		Test.DropFiles("ContentBrowser/Tiles", {Pine, Oak});

		// Nothing is imported in the frame of the drop, nor in the next, in which the status bar says that they wait,
		// with nothing of its bar filled.
		Test.DrawFrame();
		CHECK_FALSE(std::filesystem::exists(Test.Content / "Textures" / "Oak.png"));
		CHECK(CountProgressPixels(Test, IsAccent) == 0);
		CHECK(CountProgressPixels(Test, IsRecess) > 0);

		// Then one file in each frame, in the order of their paths, with the bar filled for those that are done.
		Test.DrawFrame();
		CHECK(std::filesystem::is_regular_file(Test.Content / "Textures" / "Oak.png"));
		CHECK_FALSE(std::filesystem::exists(Test.Content / "Textures" / "Pine.png"));
		const int32 DonePixelCount = CountProgressPixels(Test, IsAccent);
		CHECK(DonePixelCount > 0);
		CHECK(std::abs(DonePixelCount - CountProgressPixels(Test, IsRecess)) <= MaxHalfDifference);
		Test.DrawFrame();
		CHECK(std::filesystem::is_regular_file(Test.Content / "Textures" / "Pine.png"));
		CHECK_FALSE(Test.HasItem("StatusBar/Tasks/Importing"));

		CHECK(Test.IsTileSelected("ContentBrowser/Tile/Textures/Pine.png"));
		CHECK_FALSE(Test.Editor.GetHistory().CanUndo());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Files dropped on the row or the tile of a folder are imported into that folder")
	{
		FContentBrowserTest Test;
		std::filesystem::create_directories(Test.Content / "Models");
		std::filesystem::create_directories(Test.Content / "Textures");
		Test.Refresh();

		SUBCASE("A row of the tree")
		{
			Test.DropFiles("ContentBrowser/Tree/Content/Textures", {Test.WriteDownload("Oak.png")});
			Test.DrawFrames(3);
			CHECK(std::filesystem::is_regular_file(Test.Content / "Textures" / "Oak.png"));
		}
		SUBCASE("The row of the top")
		{
			Test.DoubleClick("ContentBrowser/Folder/Models");
			Test.DropFiles("ContentBrowser/Tree/Content", {Test.WriteDownload("Oak.png")});
			Test.DrawFrames(3);
			CHECK(std::filesystem::is_regular_file(Test.Content / "Oak.png"));
		}
		SUBCASE("The tile of a folder")
		{
			Test.DropFiles("ContentBrowser/Folder/Models", {Test.WriteDownload("Oak.png")});
			Test.DrawFrames(3);
			CHECK(std::filesystem::is_regular_file(Test.Content / "Models" / "Oak.png"));
		}
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Files dropped on the buttons and the field above the tiles are imported into the folder shown")
	{
		FContentBrowserTest Test;
		std::filesystem::create_directories(Test.Content / "Textures");
		Test.Refresh();
		Test.DoubleClick("ContentBrowser/Folder/Textures");
		const std::filesystem::path Oak = Test.WriteDownload("Oak.png");

		SUBCASE("The field to search with")
		{
			Test.DropFiles("ContentBrowser/Search", {Oak});
		}
		SUBCASE("A button")
		{
			Test.DropFiles("ContentBrowser/Import", {Oak});
		}
		Test.DrawFrames(3);

		CHECK(std::filesystem::is_regular_file(Test.Content / "Textures" / "Oak.png"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Files dropped on the row of a folder go into it, whatever the user was in the middle of")
	{
		FContentBrowserTest Test;
		MakeFolders(Test);
		const std::filesystem::path Oak = Test.WriteDownload("Oak.png");
		const std::filesystem::path Shown = LeaveViewForExplorer(Test);

		Test.DropFiles("ContentBrowser/Tree/Content/Textures", {Oak});
		Test.DrawFrames(3);

		CHECK(std::filesystem::is_regular_file(Test.Content / "Textures" / "Oak.png"));
		CHECK_FALSE(std::filesystem::exists(Shown / "Oak.png"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Files dropped beside the tiles go into the folder shown, whatever the user was in the middle of")
	{
		FContentBrowserTest Test;
		MakeFolders(Test);
		const std::filesystem::path Oak = Test.WriteDownload("Oak.png");
		const std::filesystem::path Shown = LeaveViewForExplorer(Test);

		Test.DropFiles("ContentBrowser/Tiles", {Oak});
		Test.DrawFrames(3);

		CHECK(std::filesystem::is_regular_file(Shown / "Oak.png"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Files dropped elsewhere on the window are not imported, and one warning says where to drop them")
	{
		FContentBrowserTest Test;
		const std::filesystem::path Oak = Test.WriteDownload("Oak.png");

		Test.DropFiles("Viewport", {Oak});
		Test.DrawFrames(3);
		Test.DropFiles("Outliner/Search", {Oak});
		Test.DrawFrames(3);

		CHECK(ListTestDirectory(Test.Content) == std::vector<std::string>());
		CHECK(CountWarningsWith(Test.Capture, "on the Content Browser, on a folder or beside its tiles") == 2);
		CHECK(CountLoggedProblems(Test.Capture) == 2);
	}

	TEST_CASE("Files dropped while no project is open are not imported, and a warning says why")
	{
		const FScopedTempDirectory Directory;
		FEditorUiTest Test;

		Test.DropFiles("ContentBrowser/Tiles", {Directory.GetPath() / "Oak.png"});
		Test.DrawFrames(3);

		CHECK(CountWarningsWith(Test.Capture, "no project is open") == 1);
		CHECK(CountLoggedProblems(Test.Capture) == 1);
	}

	TEST_CASE("Files dropped where there is no folder of the project are not imported, and a warning says why")
	{
		FContentBrowserTest Test;
		const std::filesystem::path Oak = Test.WriteDownload("Oak.png");
		std::string Reason = "not into what the engine has built in or into a file";
		SUBCASE("The top of Engine")
		{
			Test.Click("ContentBrowser/Tree/Engine");
			Test.DropFiles("ContentBrowser/Tiles", {Oak});
		}
		SUBCASE("The row of the top of Engine, while a folder is shown")
		{
			Test.DropFiles("ContentBrowser/Tree/Engine", {Oak});
		}
		SUBCASE("The row of a file that the engine has built in, while a folder is shown")
		{
			Test.DropFiles("ContentBrowser/Tree/Engine/Shapes", {Oak});
		}
		SUBCASE("A model that is opened")
		{
			Test.WriteSquare("Crate.gltf");
			Test.Refresh();
			Test.DoubleClick("ContentBrowser/Tile/Crate.gltf");
			REQUIRE(Test.HasItem("ContentBrowser/Tile/Crate.gltf#Materials/0"));
			Test.DropFiles("ContentBrowser/Tiles", {Oak});
		}
		SUBCASE("A folder with a # in its path")
		{
			std::filesystem::create_directories(Test.Content / "A#B");
			Test.Refresh();
			Test.DropFiles("ContentBrowser/Folder/A#B", {Oak});
			Reason = "no asset path can name what is in \"A#B\"";
		}
		Test.DrawFrames(3);

		CHECK(CountWarningsWith(Test.Capture, Reason) == 1);
		CHECK(CountLoggedProblems(Test.Capture) == 1);
		CHECK_FALSE(std::filesystem::exists(Test.Content / "Oak.png"));
		CHECK_FALSE(std::filesystem::exists(Test.Content / "A#B" / "Oak.png"));
	}

	TEST_CASE("A folder that is dropped is not imported, and the files beside it are")
	{
		FContentBrowserTest Test;
		const std::filesystem::path Pack = Test.Directory.GetPath() / "Downloads" / "Pack";
		std::filesystem::create_directories(Pack);
		const std::filesystem::path Oak = Test.WriteDownload("Oak.png");

		Test.DropFiles("ContentBrowser/Tiles", {Pack, Oak});
		Test.DrawFrames(3);

		CHECK(std::filesystem::is_regular_file(Test.Content / "Oak.png"));
		CHECK(CountWarningsWith(Test.Capture, "it is a folder") == 1);
		CHECK(CountLoggedProblems(Test.Capture) == 1);
	}

	TEST_CASE("A file that cannot be imported is said, and the others are imported")
	{
		FContentBrowserTest Test;
		const std::filesystem::path Notes = Test.Directory.GetPath() / "Downloads" / "Notes.txt";
		WriteTestGltfFile(Notes, "Not an asset");
		const std::filesystem::path Oak = Test.WriteDownload("Oak.png");

		Test.DropFiles("ContentBrowser/Tiles", {Oak, Notes});
		Test.DrawFrames(3);

		CHECK(std::filesystem::is_regular_file(Test.Content / "Oak.png"));
		CHECK(CountMessagesBeginningWith(Test.Capture, "LogEditor", "Command Asset.Import failed: ") == 1);
		CHECK(CountLoggedProblems(Test.Capture) == 1);
	}

	TEST_CASE("Models are imported first, and each kind in the order of their paths")
	{
		FContentBrowserTest Test;
		const std::filesystem::path Picture = Test.WriteDownload("A.png");
		const std::filesystem::path Downloads = Picture.parent_path();
		WriteTestGltfFile(Downloads / "A.gltf", FTestGltf().BuildWithEmbeddedBuffer(MakeTestSquareBuffer()));
		WriteTestGltfFile(Downloads / "B.gltf", FTestGltf().BuildWithEmbeddedBuffer(MakeTestSquareBuffer()));

		Test.DropFiles("ContentBrowser/Tiles", {Downloads / "B.gltf", Picture, Downloads / "A.gltf"});
		Test.DrawFrames(2);
		CHECK(std::filesystem::is_regular_file(Test.Content / "A.gltf"));
		CHECK_FALSE(std::filesystem::exists(Test.Content / "B.gltf"));
		CHECK_FALSE(std::filesystem::exists(Test.Content / "A.png"));
		Test.DrawFrame();
		CHECK(std::filesystem::is_regular_file(Test.Content / "B.gltf"));
		CHECK_FALSE(std::filesystem::exists(Test.Content / "A.png"));
		Test.DrawFrame();
		CHECK(std::filesystem::is_regular_file(Test.Content / "A.png"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A model dropped with the files it keeps its data in is imported once, and brings them")
	{
		FContentBrowserTest Test;
		const std::vector<std::filesystem::path> Files =
			WriteDownloadedModel(Test, std::string(), "Textures/Paint.png");
		const std::filesystem::path Oak = Test.WriteDownload("Oak.png");

		// Explorer gives the files in an order of its own.
		Test.DropFiles("ContentBrowser/Tiles", {Files[2], Oak, Files[1], Files[0]});
		Test.DrawFrames(2);

		CHECK(std::filesystem::is_regular_file(Test.Content / "Square.gltf"));
		CHECK(std::filesystem::is_regular_file(Test.Content / "Square.bin"));
		CHECK(std::filesystem::is_regular_file(Test.Content / "Textures" / "Paint.png"));
		// What the model brought along is done with it: three of the four files are.
		CHECK(CountProgressPixels(Test, IsAccent) > CountProgressPixels(Test, IsRecess));
		Test.DrawFrame();
		CHECK(std::filesystem::is_regular_file(Test.Content / "Oak.png"));
		CHECK_FALSE(Test.HasItem("StatusBar/Tasks/Importing"));

		CHECK(Test.IsTileSelected("ContentBrowser/Tile/Oak.png"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Models that keep their data in the same files are each imported, and share the files")
	{
		FContentBrowserTest Test;
		const std::vector<std::filesystem::path> Files = WriteDownloadedModel(Test, std::string(), "Paint.png");
		// Another model of the kit, which keeps its data in the same buffer and picture.
		const std::filesystem::path Table = Files[0].parent_path() / "Table.gltf";
		std::filesystem::copy_file(Files[0], Table);

		// The frame after a drop shows the files waiting, and the frames after it import them.
		const auto DropAndImport = [&Test](const std::vector<std::filesystem::path>& Dropped)
		{
			Test.DropFiles("ContentBrowser/Tiles", Dropped);
			Test.DrawFrame();
			REQUIRE(Test.HasItem("StatusBar/Tasks/Importing"));
			DrawUntilImported(Test, static_cast<int32>(Dropped.size()));
		};
		SUBCASE("Dropped together")
		{
			DropAndImport({Table, Files[0]});
		}
		SUBCASE("The picture first, and the models after it")
		{
			DropAndImport({Files[2]});
			DropAndImport({Table, Files[0]});
		}

		CHECK(std::filesystem::is_regular_file(Test.Content / "Square.gltf"));
		CHECK(std::filesystem::is_regular_file(Test.Content / "Table.gltf"));
		CHECK(std::filesystem::is_regular_file(Test.Content / "Square.bin"));
		CHECK(std::filesystem::is_regular_file(Test.Content / "Paint.png"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A file that a model brings along is imported by itself where it was dropped for another folder")
	{
		FContentBrowserTest Test;
		std::filesystem::create_directories(Test.Content / "Models");
		std::filesystem::create_directories(Test.Content / "Textures");
		Test.Refresh();
		const std::vector<std::filesystem::path> Files = WriteDownloadedModel(Test, std::string(), "Paint.png");
		const std::filesystem::path Oak = Test.WriteDownload("Oak.png");

		// The picture is dropped on another folder while the model, and another file for its folder, wait.
		Test.DropFiles("ContentBrowser/Folder/Models", {Files[0], Oak});
		Test.DropFiles("ContentBrowser/Folder/Textures", {Files[2]});
		Test.DrawFrames(4);

		CHECK(std::filesystem::is_regular_file(Test.Content / "Models" / "Square.gltf"));
		CHECK(std::filesystem::is_regular_file(Test.Content / "Models" / "Paint.png"));
		CHECK(std::filesystem::is_regular_file(Test.Content / "Models" / "Oak.png"));
		CHECK(std::filesystem::is_regular_file(Test.Content / "Textures" / "Paint.png"));
		CHECK_FALSE(Test.HasItem("StatusBar/Tasks/Importing"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The files dropped with a model that is not imported are imported by themselves")
	{
		FContentBrowserTest Test;
		std::vector<std::filesystem::path> Dropped;
		SUBCASE("A model that keeps data outside its folder, which no asset path can name")
		{
			const std::vector<std::filesystem::path> Model = WriteDownloadedModel(Test, "Kit", "../Paint.png");
			Dropped = {Model[0], Test.Directory.GetPath() / "Downloads" / "Paint.png"};
		}
		SUBCASE("A model that cannot be read, as its buffer is gone")
		{
			const std::vector<std::filesystem::path> Model = WriteDownloadedModel(Test, std::string(), "Paint.png");
			std::filesystem::remove(Model[1]);
			Dropped = {Model[0], Model[2]};
		}

		Test.DropFiles("ContentBrowser/Tiles", Dropped);
		Test.DrawFrames(3);

		CHECK_FALSE(std::filesystem::exists(Test.Content / "Square.gltf"));
		CHECK(std::filesystem::is_regular_file(Test.Content / "Paint.png"));
		CHECK(CountMessagesBeginningWith(Test.Capture, "LogEditor", "Command Asset.Import failed: ") == 1);
		CHECK(CountLoggedProblems(Test.Capture) == 1);
	}

	TEST_CASE("A model is imported before another file of the name of one that it brings along")
	{
		FContentBrowserTest Test;
		// The model brings a green picture beside it, and a red one of the same name comes first in the order of paths.
		const std::vector<std::filesystem::path> Model = WriteDownloadedModel(Test, "Kit", "Paint.png");
		const std::filesystem::path Other = Test.Directory.GetPath() / "Downloads" / "A" / "Paint.png";
		std::filesystem::create_directories(Other.parent_path());
		std::string Error;
		REQUIRE(FImageFile::SavePng(FImage(2, 2, FColor(255, 0, 0, 255)), Other, Error));

		Test.DropFiles("ContentBrowser/Tiles", {Other, Model[0]});
		Test.DrawFrames(3);

		CHECK(std::filesystem::is_regular_file(Test.Content / "Square.gltf"));
		FImage Imported;
		REQUIRE(FImageFile::Load(Test.Content / "Paint.png", Imported, Error));
		CHECK(Imported.GetPixel(0, 0) == FColor(0, 255, 0, 255));
		CHECK(CountWarningsWith(Test.Capture, "the project already has a file") == 1);
		CHECK(Test.IsTileSelected("ContentBrowser/Tile/Square.gltf"));
	}

	TEST_CASE("Files dropped while others wait are imported after them, each into the folder it was dropped on")
	{
		FContentBrowserTest Test;
		std::filesystem::create_directories(Test.Content / "Models");
		std::filesystem::create_directories(Test.Content / "Textures");
		Test.Refresh();
		std::vector<std::filesystem::path> Pictures;
		for (const char* const Name : {"B.png", "C.png", "D.png", "E.png"})
		{
			Pictures.push_back(Test.WriteDownload(Name));
		}
		const std::filesystem::path Model = Pictures[0].parent_path() / "A.gltf";
		WriteTestGltfFile(Model, FTestGltf().BuildWithEmbeddedBuffer(MakeTestSquareBuffer()));

		Test.DropFiles("ContentBrowser/Folder/Textures", {Pictures[3], Pictures[2], Pictures[1]});
		Test.DrawFrames(2);
		REQUIRE(std::filesystem::is_regular_file(Test.Content / "Textures" / "C.png"));
		const int32 OneOfThreePixelCount = CountProgressPixels(Test, IsAccent);

		// A model and a picture whose names come before those of the files that wait are dropped while two wait.
		// Neither the frame of the drop nor the one after it imports anything, and the second shows one of five done.
		Test.DropFiles("ContentBrowser/Folder/Models", {Pictures[0], Model});
		Test.DrawFrame();
		CHECK_FALSE(std::filesystem::exists(Test.Content / "Textures" / "D.png"));
		const int32 OneOfFivePixelCount = CountProgressPixels(Test, IsAccent);
		CHECK(OneOfFivePixelCount > 0);
		CHECK(OneOfFivePixelCount < OneOfThreePixelCount);

		// Those that waited come first, and then the new ones, the model first.
		Test.DrawFrames(2);
		CHECK(std::filesystem::is_regular_file(Test.Content / "Textures" / "D.png"));
		CHECK(std::filesystem::is_regular_file(Test.Content / "Textures" / "E.png"));
		CHECK_FALSE(std::filesystem::exists(Test.Content / "Models" / "A.gltf"));
		Test.DrawFrame();
		CHECK(std::filesystem::is_regular_file(Test.Content / "Models" / "A.gltf"));
		CHECK_FALSE(std::filesystem::exists(Test.Content / "Models" / "B.png"));
		Test.DrawFrame();
		CHECK(std::filesystem::is_regular_file(Test.Content / "Models" / "B.png"));
		CHECK_FALSE(Test.HasItem("StatusBar/Tasks/Importing"));

		// The view stays where it was: the files went where they were dropped.
		CHECK(Test.HasItem("ContentBrowser/Folder/Models"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("What is dropped or clicked while files are imported lands on what the frame before showed")
	{
		FContentBrowserTest Test;
		std::filesystem::create_directories(Test.Content / "Models");
		std::filesystem::create_directories(Test.Content / "Textures");
		Test.Refresh();
		// The model brings a picture in a folder of its own, whose tile comes before that of Models once it is there.
		const std::vector<std::filesystem::path> Model = WriteDownloadedModel(Test, "Kit", "Maps/Paint.png");
		Test.DropFiles("ContentBrowser/Tiles", {Model[0]});
		Test.DrawFrame();
		const FVector2D Models = Test.RequireItem("ContentBrowser/Folder/Models").GetCenter();
		const FVector2D ModelsRow = Test.RequireItem("ContentBrowser/Tree/Content/Models").GetCenter();

		// In the frame that would have imported the model.
		SUBCASE("A drop")
		{
			Test.DropFiles("ContentBrowser/Folder/Models", {Test.WriteDownload("Oak.png")});
			Test.DrawFrames(4);
			CHECK(std::filesystem::is_regular_file(Test.Content / "Models" / "Oak.png"));
			CHECK_FALSE(std::filesystem::exists(Test.Content / "Maps" / "Oak.png"));
		}
		SUBCASE("A drop in the frame in which the window loses the keyboard")
		{
			Test.Input.HandleFocusLost();
			Test.DropFiles("ContentBrowser/Folder/Models", {Test.WriteDownload("Oak.png")});
			Test.DrawFrames(5);
			CHECK(std::filesystem::is_regular_file(Test.Content / "Models" / "Oak.png"));
			CHECK_FALSE(std::filesystem::exists(Test.Content / "Maps" / "Oak.png"));
		}
		SUBCASE("A double click, whose first click is acted on when the button comes up")
		{
			Test.Input.HandleMouseMove(Models);
			for (int32 Index = 0; Index < 2; ++Index)
			{
				Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
				Test.DrawFrame();
				Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Released);
				Test.DrawFrame();
			}
			Test.DrawFrames(3);
			// The view went into Models, which is empty, and not into the folder that the model brought.
			CHECK(Test.HasItem("ContentBrowser/Empty"));
			CHECK_FALSE(Test.HasItem("ContentBrowser/Tile/Maps/Paint.png"));
		}
		SUBCASE("A click in the frame in which a key was tapped, which the library takes in a frame after the key")
		{
			// The library takes in where the mouse is and the key going down in one frame, and the key coming up and
			// the press of the click in the next.
			Test.Input.HandleMouseMove(ModelsRow);
			Test.Input.HandleKeyEvent(EKey::F9, EInputEvent::Pressed);
			Test.Input.HandleKeyEvent(EKey::F9, EInputEvent::Released);
			Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
			Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Released);
			Test.DrawFrames(4);
			// The view went into Models, which is empty, and not into the folder that the model brought.
			CHECK(Test.HasItem("ContentBrowser/Empty"));
			CHECK_FALSE(Test.HasItem("ContentBrowser/Tile/Maps/Paint.png"));
		}
		CHECK(std::filesystem::is_regular_file(Test.Content / "Maps" / "Paint.png"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Files go where they were dropped, wherever the mouse goes after before they are taken")
	{
		FContentBrowserTest Test;
		MakeFolders(Test);
		const std::filesystem::path Oak = Test.WriteDownload("Oak.png");
		const FVector2D Textures = Test.RequireItem("ContentBrowser/Tree/Content/Textures").GetCenter();
		const FVector2D Models = Test.RequireItem("ContentBrowser/Tree/Content/Models").GetCenter();

		SUBCASE("The mouse goes on within the frame of the drop")
		{
			Test.Input.HandleMouseMove(Textures);
			Test.Input.HandleFilesDropped({FFileHelper::PathToUtf8(Oak)});
			Test.Input.HandleMouseMove(Models);
			Test.DrawFrame();
		}
		SUBCASE("The window loses the keyboard in the frame of the drop, and the mouse goes on before the next")
		{
			Test.Input.HandleFocusLost();
			Test.Input.HandleMouseMove(Textures);
			Test.Input.HandleFilesDropped({FFileHelper::PathToUtf8(Oak)});
			Test.DrawFrame();
			Test.Input.HandleMouseMove(Models);
			Test.DrawFrame();
		}
		Test.DrawFrames(3);

		CHECK(std::filesystem::is_regular_file(Test.Content / "Textures" / "Oak.png"));
		CHECK_FALSE(std::filesystem::exists(Test.Content / "Models" / "Oak.png"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Files dropped while the mouse is not over the window are taken by nothing, which says so")
	{
		FContentBrowserTest Test;
		MakeFolders(Test);
		// The library's mouse is on the tile of Textures when the mouse leaves the window, and then files are dropped.
		Test.MoveMouse(Test.RequireItem("ContentBrowser/Folder/Textures").GetCenter());
		Test.Input.HandleMouseLeave();
		Test.Input.HandleFilesDropped({FFileHelper::PathToUtf8(Test.WriteDownload("Oak.png"))});
		Test.DrawFrames(4);

		CHECK(ListTestDirectory(Test.Content / "Textures").empty());
		CHECK_FALSE(std::filesystem::exists(Test.Content / "Oak.png"));
		CHECK(CountWarningsWith(Test.Capture, "What was dropped on the window was not imported") == 1);
	}

	TEST_CASE(
		"Drops that come together, or one after another, are taken one in a frame, in their order, each where it was "
		"dropped")
	{
		FContentBrowserTest Test;
		MakeFolders(Test);
		const std::filesystem::path Elm = Test.WriteDownload("Elm.png");
		const std::filesystem::path Oak = Test.WriteDownload("Oak.png");
		const std::filesystem::path Pine = Test.WriteDownload("Pine.png");
		const FVector2D Models = Test.RequireItem("ContentBrowser/Tree/Content/Models").GetCenter();
		const FVector2D Textures = Test.RequireItem("ContentBrowser/Tree/Content/Textures").GetCenter();
		const FVector2D Materials = Test.RequireItem("ContentBrowser/Tree/Content/Materials").GetCenter();
		// A picture dropped beside the tiles waits to be imported, past the frame that shows it waiting: it would be
		// imported in the next frame that may import.
		Test.DropFiles("ContentBrowser/Tiles", {Elm});
		Test.DrawFrame();
		REQUIRE_FALSE(std::filesystem::exists(Test.Content / "Elm.png"));

		SUBCASE("Two drops in one frame")
		{
			Test.Input.HandleMouseMove(Models);
			Test.Input.HandleFilesDropped({FFileHelper::PathToUtf8(Oak)});
			Test.Input.HandleMouseMove(Textures);
			Test.Input.HandleFilesDropped({FFileHelper::PathToUtf8(Pine)});
			Test.Input.HandleMouseMove(Materials);
			Test.DrawFrame();
		}
		SUBCASE("A drop in the frame in which the keyboard went, and another in the frame after")
		{
			Test.Input.HandleFocusLost();
			Test.Input.HandleMouseMove(Models);
			Test.Input.HandleFilesDropped({FFileHelper::PathToUtf8(Oak)});
			Test.DrawFrame();
			Test.Input.HandleMouseMove(Textures);
			Test.Input.HandleFilesDropped({FFileHelper::PathToUtf8(Pine)});
			Test.DrawFrame();
			Test.Input.HandleMouseMove(Materials);
		}
		// Nothing is imported in the frame after: in it, the second drop is taken, or the files of both are shown
		// waiting.
		Test.DrawFrame();
		CHECK_FALSE(std::filesystem::exists(Test.Content / "Elm.png"));

		// Then one in each frame, in the order in which they were dropped.
		for (int32 Frame = 0; Frame < 10 && !std::filesystem::exists(Test.Content / "Models" / "Oak.png"); ++Frame)
		{
			Test.DrawFrame();
		}
		REQUIRE(std::filesystem::is_regular_file(Test.Content / "Models" / "Oak.png"));
		CHECK(std::filesystem::is_regular_file(Test.Content / "Elm.png"));
		CHECK_FALSE(std::filesystem::exists(Test.Content / "Textures" / "Pine.png"));
		Test.DrawFrames(3);

		CHECK(std::filesystem::is_regular_file(Test.Content / "Textures" / "Pine.png"));
		CHECK_FALSE(std::filesystem::exists(Test.Content / "Textures" / "Oak.png"));
		CHECK_FALSE(std::filesystem::exists(Test.Content / "Models" / "Pine.png"));
		CHECK_FALSE(std::filesystem::exists(Test.Content / "Materials" / "Pine.png"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A click or a turn of the wheel in the frame of a drop is where the mouse is, after the files are taken "
			  "where they were dropped")
	{
		FContentBrowserTest Test;
		MakeFolders(Test);
		// Tiles enough beside the folders for the wheel to scroll them.
		for (int32 Index = 0; Index < 120; ++Index)
		{
			Test.WritePicture(std::format("P{:03}.png", Index));
		}
		// Of the folders, only Models is empty.
		Test.WritePicture("Materials/Bark.png");
		Test.Refresh();
		const std::filesystem::path Oak = Test.WriteDownload("Oak.png");
		// The tile of a folder, which both a click into another folder and a turn of the wheel move away.
		const FVector2D Textures = Test.RequireItem("ContentBrowser/Folder/Textures").GetCenter();
		const FVector2D MaterialsTile = Test.RequireItem("ContentBrowser/Folder/Materials").GetCenter();
		const FVector2D Models = Test.RequireItem("ContentBrowser/Tree/Content/Models").GetCenter();
		const FVector2D MaterialsRow = Test.RequireItem("ContentBrowser/Tree/Content/Materials").GetCenter();
		const float TilesTop = Test.RequireItem("ContentBrowser/Folder/Materials").Top;

		// The library's mouse is on the tile already, so that the frame of the drop moves it nowhere: what that frame
		// gave the library besides would be taken in before the drop is laid out.
		Test.MoveMouse(Textures);
		Test.Input.HandleFilesDropped({FFileHelper::PathToUtf8(Oak)});
		SUBCASE("A click on the row of another folder")
		{
			Test.Input.HandleMouseMove(Models);
			Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
			Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Released);
			Test.DrawFrames(6);
			// The click went into Models, which is empty.
			CHECK(Test.HasItem("ContentBrowser/Empty"));
		}
		SUBCASE("A click on the row of another folder, and files dropped on the tile of a third in the frame after")
		{
			Test.Input.HandleMouseMove(Models);
			Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
			Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Released);
			Test.DrawFrame();
			Test.Input.HandleMouseMove(MaterialsTile);
			Test.Input.HandleFilesDropped({FFileHelper::PathToUtf8(Test.WriteDownload("Pine.png"))});
			Test.DrawFrames(8);
			// Both drops landed on the picture that the user saw, and then the click went into Models, where it was
			// made, though the mouse was on the tile of Materials by then.
			CHECK(std::filesystem::is_regular_file(Test.Content / "Materials" / "Pine.png"));
			CHECK(Test.HasItem("ContentBrowser/Empty"));
		}
		SUBCASE("Clicks on the rows of two folders, each in the frame of a drop")
		{
			Test.Input.HandleMouseMove(Models);
			Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
			Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Released);
			Test.DrawFrame();
			Test.Input.HandleMouseMove(MaterialsTile);
			Test.Input.HandleFilesDropped({FFileHelper::PathToUtf8(Test.WriteDownload("Pine.png"))});
			Test.Input.HandleMouseMove(MaterialsRow);
			Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
			Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Released);
			// The next frame takes the second drop, the one after it the press of the first click, which takes the view
			// into Models, and the one after that its release: the second press comes in the frame after.
			Test.DrawFrames(3);
			CHECK(Test.HasItem("ContentBrowser/Empty"));
			Test.DrawFrames(9);
			// The clicks were taken in in the order they came, each where it was made: the view went into Models, and
			// then into Materials, where it shows the file dropped there.
			CHECK(Test.HasItem("ContentBrowser/Tile/Materials/Pine.png"));
		}
		SUBCASE("A turn of the wheel over the tiles")
		{
			Test.Input.HandleMouseMove(Test.RequireItem("ContentBrowser/Tiles").GetCenter());
			Test.Input.HandleScroll(FVector2D(0.0, -1.0));
			Test.DrawFrames(6);
			// The tiles were scrolled.
			const std::optional<FUiRectangle> Materials = Test.Ui->FindItem("ContentBrowser/Folder/Materials");
			CHECK((!Materials.has_value() || Materials->Top < TilesTop));
		}

		CHECK(std::filesystem::is_regular_file(Test.Content / "Textures" / "Oak.png"));
		CHECK_FALSE(std::filesystem::exists(Test.Content / "Models" / "Oak.png"));
		CHECK_FALSE(std::filesystem::exists(Test.Content / "Oak.png"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("What is typed in the frame after one that took dropped files goes to the field clicked in that frame")
	{
		FContentBrowserTest Test;
		MakeFolders(Test);
		const int64 First = AddBox(Test, "First", Test.Editor.GetViewportCamera().GetFocusPoint());
		const int64 Second = AddBox(Test, "Second", Test.Editor.GetViewportCamera().GetFocusPoint());
		Test.DrawFrame();
		const FVector2D Search = Test.RequireItem("Outliner/Search").GetCenter();
		const FVector2D Textures = Test.RequireItem("ContentBrowser/Folder/Textures").GetCenter();

		// In one frame, files are dropped twice on the tile of Textures, which takes two frames, and the outliner's
		// field to search with is clicked. In the frame after, which takes the second drop, text is typed. Both drops
		// are at one place, so that the frame of the second moves the library's mouse nowhere: a move would have the
		// library take in the text only a frame later, with whatever came then.
		Test.Input.HandleMouseMove(Textures);
		Test.Input.HandleFilesDropped({FFileHelper::PathToUtf8(Test.WriteDownload("Oak.png"))});
		Test.Input.HandleFilesDropped({FFileHelper::PathToUtf8(Test.WriteDownload("Pine.png"))});
		Test.Input.HandleMouseMove(Search);
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Released);
		Test.DrawFrame();
		for (const char32_t Character : std::u32string_view(U"Sec"))
		{
			Test.Input.HandleTypedCharacter(Character);
		}
		Test.DrawFrames(10);

		// The click gave the field the keyboard before the text was taken in: the field holds it, and only the second
		// entity is shown.
		CHECK(Test.HasItem(std::format("Outliner/{}", Second)));
		CHECK_FALSE(Test.HasItem(std::format("Outliner/{}", First)));
		CHECK(std::filesystem::is_regular_file(Test.Content / "Textures" / "Oak.png"));
		CHECK(std::filesystem::is_regular_file(Test.Content / "Textures" / "Pine.png"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE(
		"A click that came with dropped files is taken in before the window loses the keyboard in the frame after")
	{
		FContentBrowserTest Test;
		MakeFolders(Test);
		const FVector2D Textures = Test.RequireItem("ContentBrowser/Folder/Textures").GetCenter();

		// In one frame, files are dropped on the tile of Textures and something is clicked. Before the next, the window
		// loses the keyboard, as it does when the user goes back to Explorer for more.
		Test.Input.HandleMouseMove(Textures);
		Test.Input.HandleFilesDropped({FFileHelper::PathToUtf8(Test.WriteDownload("Oak.png"))});
		const auto ClickAndLeave = [&Test](std::string_view Name)
		{
			Test.Input.HandleMouseMove(Test.RequireItem(Name).GetCenter());
			Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
			Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Released);
			Test.DrawFrame();
			Test.Input.HandleFocusLost();
			Test.DrawFrames(6);
		};
		SUBCASE("The row of a folder, which acts when the button goes down")
		{
			ClickAndLeave("ContentBrowser/Tree/Content/Models");
			// The click went into Models, which is empty.
			CHECK(Test.HasItem("ContentBrowser/Empty"));
		}
		SUBCASE("A button, which acts when the button comes up")
		{
			ClickAndLeave("ContentBrowser/Import");
			CHECK(Test.HasItem("Import/Source"));
		}

		// The files went where they were dropped.
		CHECK(std::filesystem::is_regular_file(Test.Content / "Textures" / "Oak.png"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Input that came with dropped files holds the imports up while the window is minimised")
	{
		FContentBrowserTest Test;
		std::filesystem::create_directories(Test.Content / "Models");
		std::filesystem::create_directories(Test.Content / "Textures");
		Test.Refresh();
		// The model brings a picture in a folder of its own, whose row comes before that of Models once it is there.
		const std::vector<std::filesystem::path> Model = WriteDownloadedModel(Test, "Kit", "Maps/Paint.png");
		const FVector2D Tiles = Test.RequireItem("ContentBrowser/Tiles").GetCenter();
		const FVector2D Models = Test.RequireItem("ContentBrowser/Tree/Content/Models").GetCenter();

		// In one frame, the model is dropped beside the tiles and the row of Models is clicked.
		Test.Input.HandleMouseMove(Tiles);
		Test.Input.HandleFilesDropped({FFileHelper::PathToUtf8(Model[0])});
		Test.Input.HandleMouseMove(Models);
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Released);
		Test.DrawFrame();
		// The window is minimised: frames that are not drawn, which import what was dropped while nothing waits.
		for (int32 Frame = 0; Frame < 4; ++Frame)
		{
			Test.Ui->WorkWhileHidden(Test.Input);
			Test.Input.BeginFrame();
		}
		CHECK_FALSE(std::filesystem::exists(Test.Content / "Square.gltf"));

		// Restored, the click goes into Models, which is empty, and not into the folder that the model brings.
		Test.DrawFrames(6);
		CHECK(Test.HasItem("ContentBrowser/Empty"));
		CHECK_FALSE(Test.HasItem("ContentBrowser/Tile/Maps/Paint.png"));
		CHECK(std::filesystem::is_regular_file(Test.Content / "Maps" / "Paint.png"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE(
		"Files dropped in the frame after a click go where they were dropped, once the library has taken the click in")
	{
		FContentBrowserTest Test;
		MakeFolders(Test);
		const std::filesystem::path Oak = Test.WriteDownload("Oak.png");
		const FVector2D Materials = Test.RequireItem("ContentBrowser/Tree/Content/Materials").GetCenter();
		const FVector2D Textures = Test.RequireItem("ContentBrowser/Tree/Content/Textures").GetCenter();

		// A click on the row of Materials, whose release the library takes in the frame after its press.
		Test.Input.HandleMouseMove(Materials);
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Released);
		Test.DrawFrame();
		// In that frame, files are dropped on the row of Textures.
		Test.Input.HandleMouseMove(Textures);
		Test.Input.HandleFilesDropped({FFileHelper::PathToUtf8(Oak)});
		Test.DrawFrames(8);

		CHECK(std::filesystem::is_regular_file(Test.Content / "Textures" / "Oak.png"));
		CHECK_FALSE(std::filesystem::exists(Test.Content / "Materials" / "Oak.png"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE(
		"Files dropped while a mouse button is held wait until it is up, and what the button does stays where it is")
	{
		FContentBrowserTest Test;
		MakeFolders(Test);
		const std::filesystem::path Oak = Test.WriteDownload("Oak.png");
		const FVector2D Textures = Test.RequireItem("ContentBrowser/Tree/Content/Textures").GetCenter();
		const int64 Crate = AddBox(Test, "Crate", Test.Editor.GetViewportCamera().GetFocusPoint());
		Test.DrawFrame();
		const FVector2D OnCrate = Test.RequireItem("Viewport").GetCenter();

		// The left button goes down on the crate and is down while files are dropped on the row of Textures.
		PressAt(Test, OnCrate, EMouseButton::Left);
		Test.Input.HandleMouseMove(Textures);
		Test.Input.HandleFilesDropped({FFileHelper::PathToUtf8(Oak)});
		Test.Input.HandleMouseMove(OnCrate);
		SUBCASE("It stays down through the frame of the drop")
		{
			Test.DrawFrame();
			Release(Test, EMouseButton::Left);
		}
		SUBCASE("It comes up in the frame of the drop")
		{
			Release(Test, EMouseButton::Left);
		}
		Test.DrawFrames(5);

		// The mouse never left the crate between down and up, which makes that a click on it.
		CHECK(Test.Editor.GetSelection() == std::vector<int64>{Crate});
		CHECK(std::filesystem::is_regular_file(Test.Content / "Textures" / "Oak.png"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Files dropped while the library still holds a button, whose release waits behind the keyboard, wait too")
	{
		FContentBrowserTest Test;
		MakeFolders(Test);
		// An entity that shows nothing, which the history writes down without a warning, has the gizmo all the same.
		WEntity* const Entity = Test.Editor.GetScene().CreateEntity("Crate");
		REQUIRE(Entity != nullptr);
		Entity->SetWorldLocation(Test.Editor.GetViewportCamera().GetFocusPoint());
		const int64 Crate = Entity->GetId();
		Test.Editor.SetSelection({Crate});
		Test.DrawFrames(2);
		const auto GetCrateLocation = [&Test, Crate]()
		{
			const WEntity* const CrateEntity = Test.Editor.GetScene().FindEntityById(Crate);
			REQUIRE(CrateEntity != nullptr);
			return CrateEntity->GetWorldLocation();
		};
		const FVector Before = GetCrateLocation();
		const FVector2D Handle = Test.RequireItem("Viewport/Gizmo/X").GetCenter();
		const FVector2D Textures = Test.RequireItem("ContentBrowser/Folder/Textures").GetCenter();

		// The left button goes down on the handle of X, and the frame after drags it and turns the wheel, which the
		// library takes in a frame after the mouse moved.
		PressAt(Test, Handle, EMouseButton::Left);
		Test.Input.HandleMouseMove(Handle + FVector2D(40.0, 0.0));
		Test.Input.HandleScroll(FVector2D(0.0, -1.0));
		Test.DrawFrame();
		// In the frame after, the button comes up, the window loses the keyboard and files are dropped on the tile of
		// Textures: that frame waits behind the turn of the wheel, and the library holds the button until it is given.
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Released);
		Test.Input.HandleFocusLost();
		Test.Input.HandleMouseMove(Textures);
		Test.Input.HandleFilesDropped({FFileHelper::PathToUtf8(Test.WriteDownload("Oak.png"))});
		Test.DrawFrame();
		const FVector Dragged = GetCrateLocation();
		REQUIRE(Dragged != Before);
		Test.DrawFrames(8);

		// The crate stays where the drag left it, and the files went where they were dropped.
		CHECK(GetCrateLocation() == Dragged);
		CHECK(std::filesystem::is_regular_file(Test.Content / "Textures" / "Oak.png"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Files dropped on the open menu of a folder are imported into that folder")
	{
		FContentBrowserTest Test;
		MakeFolders(Test);
		SUBCASE("The menu of a row of the tree")
		{
			Test.Click("ContentBrowser/Tree/Content/Models", EMouseButton::Right);
		}
		SUBCASE("The menu of the tile of a folder")
		{
			Test.Click("ContentBrowser/Folder/Models", EMouseButton::Right);
		}
		REQUIRE(Test.HasItem("ContentBrowser/Menu/Import..."));
		Test.Input.HandleFocusLost();
		Test.DrawFrame();

		Test.DropFiles("ContentBrowser/Menu/Import...", {Test.WriteDownload("Oak.png")});
		Test.DrawFrames(3);

		CHECK(std::filesystem::is_regular_file(Test.Content / "Models" / "Oak.png"));
		CHECK_FALSE(std::filesystem::exists(Test.Content / "Oak.png"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("When the last file that was dropped is imported, a view that shows another folder stays where it is")
	{
		FContentBrowserTest Test;
		MakeFolders(Test);
		Test.DoubleClick("ContentBrowser/Folder/Models");
		Test.WritePicture("Models/Wood.png");
		Test.Refresh();
		Test.Click("ContentBrowser/Tile/Models/Wood.png");

		Test.DropFiles("ContentBrowser/Tree/Content/Textures", {Test.WriteDownload("Oak.png")});
		Test.DrawFrames(3);

		REQUIRE(std::filesystem::is_regular_file(Test.Content / "Textures" / "Oak.png"));
		CHECK(Test.IsTileSelected("ContentBrowser/Tile/Models/Wood.png"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("When no file that was dropped is imported, what is selected stays")
	{
		FContentBrowserTest Test;
		Test.WritePicture("Wood.png");
		Test.Refresh();
		Test.Click("ContentBrowser/Tile/Wood.png");
		const std::filesystem::path Notes = Test.Directory.GetPath() / "Downloads" / "Notes.txt";
		WriteTestGltfFile(Notes, "Not an asset");

		Test.DropFiles("ContentBrowser/Tiles", {Notes});
		Test.DrawFrames(3);

		CHECK(CountMessagesBeginningWith(Test.Capture, "LogEditor", "Command Asset.Import failed: ") == 1);
		CHECK(Test.IsTileSelected("ContentBrowser/Tile/Wood.png"));
	}

	TEST_CASE("While files wait, the problem in the status bar has the room that their progress leaves")
	{
		FContentBrowserTest Test;
		WW_LOG(LogEditor, Warning, "{}", std::string(400, 'M'));
		Test.DropFiles("ContentBrowser/Tiles", {Test.WriteDownload("A.png"), Test.WriteDownload("B.png")});

		Test.DrawFrame();

		// The progress is at the right end of the bar, and the problem, cut short, fills the room before it: what is
		// left between them is the room between items and less than a letter.
		const FUiRectangle Bar = Test.RequireItem("StatusBar");
		const FUiRectangle Tasks = Test.RequireItem("StatusBar/Tasks/Importing");
		const FUiRectangle Problem = Test.RequireItem("StatusBar/Problem");
		CHECK(Problem.Right <= Tasks.Left);
		CHECK(Problem.Right > Tasks.Left - 2.0f * Bar.GetHeight());
		CHECK(Tasks.Right <= Bar.Right);
		CHECK(Tasks.Right > Bar.Right - Bar.GetHeight());
	}

	TEST_CASE("Of two files of one name, the first in the order of their paths is imported, and the other is said")
	{
		FContentBrowserTest Test;
		// A green picture, and a red one of the same name in a folder that comes later.
		const std::filesystem::path First = Test.WriteDownload("A/Crate.png");
		const std::filesystem::path Second = Test.Directory.GetPath() / "Downloads" / "B" / "Crate.png";
		std::filesystem::create_directories(Second.parent_path());
		std::string Error;
		REQUIRE(FImageFile::SavePng(FImage(2, 2, FColor(255, 0, 0, 255)), Second, Error));

		Test.DropFiles("ContentBrowser/Tiles", {Second, First});
		Test.DrawFrames(3);

		FImage Imported;
		REQUIRE(FImageFile::Load(Test.Content / "Crate.png", Imported, Error));
		CHECK(Imported.GetPixel(0, 0) == FColor(0, 255, 0, 255));
		CHECK(CountWarningsWith(Test.Capture, "the project already has a file") == 1);
		// The one imported last is selected, though another came after it.
		CHECK(Test.IsTileSelected("ContentBrowser/Tile/Crate.png"));
	}

	TEST_CASE("Files dropped from another program, which has the keyboard, are imported")
	{
		FContentBrowserTest Test;
		const std::filesystem::path Oak = Test.WriteDownload("Oak.png");

		SUBCASE("The keyboard went to the other program frames before")
		{
			// As a drag from Explorer ends: Explorer had the keyboard while the files were dragged.
			Test.Input.HandleFocusLost();
			Test.DrawFrame();
		}
		SUBCASE("The keyboard goes in the frame of the drop, as a slow frame gets both")
		{
			Test.Input.HandleFocusLost();
		}
		Test.DropFiles("ContentBrowser/Tiles", {Oak});
		Test.DrawFrames(4);

		CHECK(std::filesystem::is_regular_file(Test.Content / "Oak.png"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Files are imported where they are dropped also while the keyboard holds a number of another panel")
	{
		FContentBrowserTest Test;
		std::filesystem::create_directories(Test.Content / "Textures");
		Test.Refresh();
		const std::filesystem::path Oak = Test.WriteDownload("Oak.png");
		const int64 Player = RunCommand(Test, "Entity.Create", R"({"Name": "Player"})").FindMember("Id")->GetInteger();
		Test.Editor.SetSelection({Player});
		Test.DrawFrames(3);
		// A click on a number and the arrow to the one beside it show the keyboard's mark there, and Space begins to
		// change that number with the keyboard, which holds it active without a mouse button.
		Test.Click(std::format("Details/{}/RelativeTransform/Location/X", Player));
		Test.PressKey(EKey::Right);
		Test.PressKey(EKey::Space);

		std::filesystem::path Imported;
		SUBCASE("Beside the tiles")
		{
			Test.DropFiles("ContentBrowser/Tiles", {Oak});
			Imported = Test.Content / "Oak.png";
		}
		SUBCASE("On the row of a folder")
		{
			Test.DropFiles("ContentBrowser/Tree/Content/Textures", {Oak});
			Imported = Test.Content / "Textures" / "Oak.png";
		}
		Test.DrawFrames(3);

		CHECK(std::filesystem::is_regular_file(Imported));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("While a window waits for an answer, what is dropped is not imported")
	{
		FContentBrowserTest Test;
		const std::filesystem::path Oak = Test.WriteDownload("Oak.png");
		Test.Click("ContentBrowser/Tree/Content", EMouseButton::Right);
		Test.Click("ContentBrowser/Menu/New Folder...");
		REQUIRE(Test.HasItem("NewFolder/Path"));

		Test.DropFiles("ContentBrowser/Tiles", {Oak});
		Test.DrawFrames(3);

		CHECK(CountWarningsWith(Test.Capture, "a window waits for an answer") == 1);
		CHECK_FALSE(std::filesystem::exists(Test.Content / "Oak.png"));
	}

	TEST_CASE("When the last file that was dropped is imported, the keyboard stays where the user is")
	{
		FContentBrowserTest Test;
		std::vector<std::filesystem::path> Files;
		for (int32 Index = 0; Index < LongDropFileCount; ++Index)
		{
			Files.push_back(Test.WriteDownload(std::format("Picture{:02}.png", Index)));
		}

		SUBCASE("A window that waits for an answer stays open, with what is typed into it")
		{
			Test.DropFiles("ContentBrowser/Tiles", Files);
			Test.Click("ContentBrowser/Tree/Content", EMouseButton::Right);
			Test.Click("ContentBrowser/Menu/New Folder...");
			REQUIRE(Test.HasItem("NewFolder/Path"));
			Test.Type("Pro");
			REQUIRE(Test.HasItem("StatusBar/Tasks/Importing"));

			DrawUntilImported(Test, LongDropFileCount);
			Test.Type("ps");
			Test.PressKey(EKey::Enter);

			CHECK(std::filesystem::is_directory(Test.Content / "Props"));
		}
		SUBCASE("A name that is being typed goes on being typed")
		{
			const int64 EntityId =
				RunCommand(Test, "Entity.Create", R"({"Name": "Player"})").FindMember("Id")->GetInteger();
			Test.Editor.SetSelection({EntityId});
			Test.DrawFrames(3);
			Test.DropFiles("ContentBrowser/Tiles", Files);
			Test.PressKey(EKey::F2);
			REQUIRE(Test.HasItem("Outliner/Rename"));
			Test.Type("Lamp");
			REQUIRE(Test.HasItem("StatusBar/Tasks/Importing"));

			DrawUntilImported(Test, LongDropFileCount);
			Test.Type("Post");
			Test.PressKey(EKey::Enter);

			CHECK(Test.Editor.GetScene().FindEntityById(EntityId)->GetName() == "LampPost");
		}
		CHECK(std::filesystem::is_regular_file(Test.Content / "Picture19.png"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Files that wait are given up with a warning when another project is opened")
	{
		FContentBrowserTest Test;
		const std::filesystem::path First = Test.WriteDownload("A.png");
		const std::filesystem::path Second = Test.WriteDownload("B.png");
		const std::filesystem::path Third = Test.WriteDownload("C.png");
		Test.DropFiles("ContentBrowser/Tiles", {First, Second, Third});
		Test.DrawFrames(2);
		REQUIRE(std::filesystem::is_regular_file(Test.Content / "A.png"));
		REQUIRE_FALSE(std::filesystem::exists(Test.Content / "B.png"));

		const std::filesystem::path OtherContent = CreateTestProject(Test.Editor, Test.Directory.GetPath(), "Other");
		Test.DrawFrames(3);

		CHECK_FALSE(std::filesystem::exists(Test.Content / "B.png"));
		CHECK(ListTestDirectory(OtherContent) == std::vector<std::string>());
		CHECK(CountWarningsWith(Test.Capture, "2 of the files that were dropped were not imported") == 1);
		CHECK_FALSE(Test.HasItem("StatusBar/Tasks/Importing"));
	}
}
