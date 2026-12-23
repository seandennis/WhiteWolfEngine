#include "Assets/AssetManager.h"
#include "Assets/AssetPackage.h"
#include "Assets/AssetPictureResult.h"
#include "Assets/AssetPictures.h"
#include "Assets/TestAssets.h"
#include "Core/FileHelper.h"
#include "Core/FileStamp.h"
#include "Editor.h"
#include "EditorGraphics.h"
#include "Input/InputEvent.h"
#include "Input/MouseButton.h"
#include "Json/JsonValue.h"
#include "Math/Color.h"
#include "Object/GarbageCollector.h"
#include "Object/ObjectGlobals.h"
#include "Object/WeakObjectPtr.h"
#include "Rendering/Image.h"
#include "Rendering/ImageFile.h"
#include "Rendering/Material.h"
#include "Rendering/TestGltfFiles.h"
#include "Rendering/TestRendering.h"
#include "Rendering/Texture.h"
#include "TestEditorObjects.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "Ui/EditorUi.h"
#include "Ui/Panels/TestContentBrowser.h"
#include "Ui/TestEditorUi.h"
#include "Ui/UiRectangle.h"

#include <doctest/doctest.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <initializer_list>
#include <ostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The pictures on the tiles of the Content Browser, as a person sees them: drawn one in each frame for the tiles in
// sight, and drawn again when what they show changes.

namespace
{
	/** The item that the status bar shows while pictures of tiles wait to be drawn. */
	constexpr std::string_view PicturesTask = "StatusBar/Tasks/Pictures";

	/** How many frames are longer than the time within which two clicks are one double click: half a second. */
	constexpr int32 DoubleClickPauseFrameCount = 30;

	/**
	 * Draws frames until no picture waits to be drawn. What the tiles ask for in a frame is drawn from the next frame
	 * on, and the status bar says that it waits from then on.
	 */
	void DrawUntilPicturesAreDrawn(FEditorUiTest& Test, int32 MaxFrameCount = 200)
	{
		Test.DrawFrames(2);
		for (int32 Frame = 0; Frame < MaxFrameCount && Test.HasItem(PicturesTask); ++Frame)
		{
			Test.DrawFrame();
		}
		Test.DrawFrame();
		REQUIRE_FALSE(Test.HasItem(PicturesTask));
	}

	/** Returns how many of the tiles show a picture. */
	int32 CountPictures(const FEditorUiTest& Test, const std::vector<std::string>& Tiles)
	{
		int32 Count = 0;
		for (const std::string& Tile : Tiles)
		{
			if (Test.HasItem(Tile + "/Picture"))
			{
				++Count;
			}
		}
		return Count;
	}

	/** Returns the colour in the middle of the picture of a tile, with the mouse away from the tiles. */
	FColor ReadPictureMiddle(FContentBrowserTest& Test, const std::string& Tile)
	{
		Test.MoveMouseAway();
		const FVector2D Middle = Test.RequireItem(Tile + "/Picture").GetCenter();
		return Test.ReadPicture().GetPixel(static_cast<int32>(Middle.x), static_cast<int32>(Middle.y));
	}

	bool IsReddish(const FColor& Color)
	{
		return Color.R > 2 * Color.G && Color.R > 2 * Color.B;
	}

	bool IsBluish(const FColor& Color)
	{
		return Color.B > 2 * Color.R && Color.B > 2 * Color.G;
	}

	/** Writes pictures with the names of a list into the content, and returns the names of their tiles. */
	std::vector<std::string> WritePictures(const FContentBrowserTest& Test, const std::vector<std::string>& Files)
	{
		std::vector<std::string> Tiles;
		for (const std::string& File : Files)
		{
			Test.WritePicture(File);
			Tiles.push_back("ContentBrowser/Tile/" + File);
		}
		return Tiles;
	}

	/** Writes a picture of one colour over a file of the content, later than the file was written before. */
	void WritePictureAgain(const FContentBrowserTest& Test, const std::string& File, FColor Color)
	{
		const std::filesystem::path Path = Test.Content / File;
		const std::filesystem::file_time_type Before = std::filesystem::last_write_time(Path);
		std::string Error;
		REQUIRE(FImageFile::SavePng(FImage(3, 3, Color), Path, Error));
		std::filesystem::last_write_time(Path, Before + std::chrono::seconds(2));
	}
}

TEST_SUITE("FContentBrowserPanel pictures")
{
	TEST_CASE("The tiles in sight show pictures, one more in each frame, in the order of the tiles")
	{
		FContentBrowserTest Test;
		const std::vector<std::string> Tiles =
			WritePictures(Test, {"A.png", "B.png", "C.png", "D.png", "E.png", "F.png"});
		Test.Refresh();

		// Until its picture is drawn, a tile says what it shows. The frames of the click drew some at most.
		int32 Shown = CountPictures(Test, Tiles);
		REQUIRE(Shown < static_cast<int32>(Tiles.size()));
		CHECK(Test.HasItem(PicturesTask));
		for (int32 Frame = 0; Frame < 20 && Shown < static_cast<int32>(Tiles.size()); ++Frame)
		{
			Test.DrawFrame();
			const int32 Now = CountPictures(Test, Tiles);
			CHECK(Now - Shown == 1);
			for (int32 Index = 0; Index < Now; ++Index)
			{
				CHECK(Test.HasItem(Tiles[static_cast<std::size_t>(Index)] + "/Picture"));
			}
			Shown = Now;
		}

		CHECK(Shown == static_cast<int32>(Tiles.size()));
		Test.DrawFrame();
		CHECK_FALSE(Test.HasItem(PicturesTask));
		// The picture is red all over, and as large as the place of the picture on the tile: the picture of two by two
		// pixels is enlarged there.
		CHECK(ReadPictureMiddle(Test, Tiles.front()) == FColor(255, 0, 0, 255));
		const FUiRectangle Area = Test.RequireItem(Tiles.front() + "/Picture");
		const FImage Picture = Test.ReadPicture();
		const int32 Top = static_cast<int32>(Area.Top) + 2;
		CHECK(Picture.GetPixel(static_cast<int32>(Area.Left) + 2, Top) == FColor(255, 0, 0, 255));
		CHECK(Picture.GetPixel(static_cast<int32>(Area.Right) - 3, Top) == FColor(255, 0, 0, 255));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A tile out of sight asks for no picture, and asks once it comes into sight")
	{
		FContentBrowserTest Test;
		std::vector<std::string> Files;
		for (int32 Index = 0; Index < 150; ++Index)
		{
			Files.push_back(std::format("Many/{:03}.png", Index));
		}
		const std::vector<std::string> Tiles = WritePictures(Test, Files);
		Test.Refresh();
		Test.DoubleClick("ContentBrowser/Folder/Many");

		DrawUntilPicturesAreDrawn(Test);
		CHECK(Test.HasItem(Tiles.front() + "/Picture"));
		REQUIRE_FALSE(Test.HasItem(Tiles.back()));

		Test.MoveMouse(Test.RequireItem("ContentBrowser/Tiles").GetCenter());
		for (int32 Notch = 0; Notch < 100 && !Test.HasItem(Tiles.back()); ++Notch)
		{
			Test.Input.HandleScroll(FVector2D(0.0, -1.0));
			Test.DrawFrame();
		}
		REQUIRE(Test.HasItem(Tiles.back()));
		Test.DrawFrame();
		CHECK(Test.HasItem(PicturesTask));

		DrawUntilPicturesAreDrawn(Test);
		CHECK(Test.HasItem(Tiles.back() + "/Picture"));

		// The files of the first row change while it is out of sight: their tiles ask for nothing until they are back.
		for (std::size_t Index = 0; Index < 6; ++Index)
		{
			WritePictureAgain(Test, Files[Index], FColor(0, 0, 255, 255));
		}
		Test.ReturnFromAnotherProgram();
		for (int32 Frame = 0; Frame < 5; ++Frame)
		{
			Test.DrawFrame();
			CHECK_FALSE(Test.HasItem(PicturesTask));
		}
		REQUIRE_FALSE(Test.HasItem(Tiles.front()));
		// Back at the top, where the first row is in sight whole.
		Test.MoveMouse(Test.RequireItem("ContentBrowser/Tiles").GetCenter());
		int32 ExtraNotchCount = 10;
		for (int32 Notch = 0; Notch < 100 && ExtraNotchCount > 0; ++Notch)
		{
			Test.Input.HandleScroll(FVector2D(0.0, 1.0));
			Test.DrawFrame();
			if (Test.HasItem(Tiles.front()))
			{
				--ExtraNotchCount;
			}
		}
		REQUIRE(Test.HasItem(Tiles.front()));
		DrawUntilPicturesAreDrawn(Test);
		CHECK(ReadPictureMiddle(Test, Tiles.front()) == FColor(0, 0, 255, 255));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A tile that the edge of the tiles cuts off is found as what can be seen of it, and so is its picture")
	{
		FContentBrowserTest Test;
		std::vector<std::string> Files;
		for (int32 Index = 0; Index < 150; ++Index)
		{
			Files.push_back(std::format("Many/{:03}.png", Index));
		}
		const std::vector<std::string> Tiles = WritePictures(Test, Files);
		Test.Refresh();
		Test.DoubleClick("ContentBrowser/Folder/Many");
		DrawUntilPicturesAreDrawn(Test);
		const FUiRectangle Whole = Test.RequireItem(Tiles.front());
		const FUiRectangle WholePicture = Test.RequireItem(Tiles.front() + "/Picture");

		// Half a notch of the wheel takes less than the picture of a tile out of sight.
		Test.MoveMouse(Test.RequireItem("ContentBrowser/Tiles").GetCenter());
		Test.Input.HandleScroll(FVector2D(0.0, -0.5));
		Test.DrawFrames(3);

		const FUiRectangle Area = Test.RequireItem("ContentBrowser/Tiles");
		const FUiRectangle Cut = Test.RequireItem(Tiles.front());
		const FUiRectangle CutPicture = Test.RequireItem(Tiles.front() + "/Picture");
		CHECK(Cut.Top >= Area.Top);
		CHECK(Cut.GetHeight() < Whole.GetHeight());
		CHECK(CutPicture.Top >= Area.Top);
		CHECK(CutPicture.GetHeight() > 0.0f);
		CHECK(CutPicture.GetHeight() < WholePicture.GetHeight());
		CHECK(CutPicture.GetWidth() == WholePicture.GetWidth());
	}

	TEST_CASE("A file of another project is not shown the picture of one of the same name, size and time")
	{
		FContentBrowserTest Test;
		Test.WritePicture("Paint.png");
		Test.Refresh();
		DrawUntilPicturesAreDrawn(Test);
		const std::string Tile = "ContentBrowser/Tile/Paint.png";
		REQUIRE(ReadPictureMiddle(Test, Tile) == FColor(255, 0, 0, 255));
		const FFileStamp Stamp = FFileStamp::Read(Test.Content / "Paint.png");

		// Another project has a file of that name, as large and as old, which shows something else.
		const FScopedTempDirectory Other;
		const std::filesystem::path OtherFile = CreateTestProject(Test.Editor, Other.GetPath()) / "Paint.png";
		std::string Error;
		REQUIRE(FImageFile::SavePng(FImage(2, 2, FColor(0, 0, 255, 255)), OtherFile, Error));
		std::filesystem::last_write_time(OtherFile, Stamp.WriteTime);
		REQUIRE(FFileStamp::Read(OtherFile) == Stamp);
		Test.Refresh();
		DrawUntilPicturesAreDrawn(Test);

		CHECK(ReadPictureMiddle(Test, Tile) == FColor(0, 0, 255, 255));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("No picture is drawn while a mouse button is held, nor in the frame in which it comes up")
	{
		FContentBrowserTest Test;
		const std::vector<std::string> Tiles =
			WritePictures(Test, {"A.png", "B.png", "C.png", "D.png", "E.png", "F.png", "G.png", "H.png"});
		Test.Refresh();
		REQUIRE(Test.HasItem(PicturesTask));

		// The right button down on the viewport flies its camera.
		Test.MoveMouse(Test.RequireItem("Viewport").GetCenter());
		Test.Input.HandleMouseButtonEvent(EMouseButton::Right, EInputEvent::Pressed);
		Test.DrawFrame();
		const int32 Held = CountPictures(Test, Tiles);
		REQUIRE(Held < static_cast<int32>(Tiles.size()));
		Test.DrawFrames(5);
		CHECK(CountPictures(Test, Tiles) == Held);

		Test.Input.HandleMouseButtonEvent(EMouseButton::Right, EInputEvent::Released);
		Test.DrawFrame();
		CHECK(CountPictures(Test, Tiles) == Held);
		Test.DrawFrame();
		CHECK(CountPictures(Test, Tiles) == Held + 1);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Files that were dropped are imported first, and pictures are drawn again once they are")
	{
		FContentBrowserTest Test;
		const std::vector<std::string> Tiles =
			WritePictures(Test, {"A.png", "B.png", "C.png", "D.png", "E.png", "F.png", "G.png", "H.png"});
		Test.Refresh();
		REQUIRE(Test.HasItem(PicturesTask));
		const std::vector<std::filesystem::path> Dropped = {
			Test.WriteDownload("Oak.png"), Test.WriteDownload("Pine.png")};

		// No picture is drawn in the frame in which files are dropped.
		const int32 Shown = CountPictures(Test, Tiles);
		REQUIRE(Shown < static_cast<int32>(Tiles.size()));
		Test.DropFiles("ContentBrowser/Tiles", Dropped);
		CHECK(CountPictures(Test, Tiles) == Shown);
		for (int32 Frame = 0; Frame < 10 && !std::filesystem::exists(Test.Content / "Pine.png"); ++Frame)
		{
			Test.DrawFrame();
			// Nor while a file waits to be imported, nor in the frame in which the last is.
			CHECK(CountPictures(Test, Tiles) == Shown);
			if (!std::filesystem::exists(Test.Content / "Pine.png"))
			{
				CHECK(Test.HasItem("StatusBar/Tasks/Importing"));
				CHECK_FALSE(Test.HasItem(PicturesTask));
			}
		}
		REQUIRE(std::filesystem::exists(Test.Content / "Pine.png"));

		DrawUntilPicturesAreDrawn(Test);
		CHECK(CountPictures(Test, Tiles) == static_cast<int32>(Tiles.size()));
		CHECK(Test.HasItem("ContentBrowser/Tile/Oak.png/Picture"));
		CHECK(Test.HasItem("ContentBrowser/Tile/Pine.png/Picture"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A file that cannot be read says so on its tile and why in its tooltip, and is tried once")
	{
		FContentBrowserTest Test;
		Test.WriteText("Broken.png", "This is no picture");
		Test.Refresh();
		DrawUntilPicturesAreDrawn(Test);
		const std::string Tile = "ContentBrowser/Tile/Broken.png";

		CHECK(Test.HasItem(Tile + "/Unreadable"));
		CHECK_FALSE(Test.HasItem(Tile + "/Picture"));
		Test.MoveMouse(Test.RequireItem(Tile).GetCenter());
		Test.DrawFrames(TileRestingFrameCount);
		CHECK(Test.HasItem(Tile + "/Tooltip/Unreadable"));
		const std::string Warning = "The tile of \"Broken.png\" shows no picture. The asset could not be loaded: ";
		CHECK(CountMessagesBeginningWith(Test.Capture, "LogEditor", Warning) == 1);

		// Read again, the file is as it was, and is not tried again.
		Test.Refresh();
		DrawUntilPicturesAreDrawn(Test);
		CHECK(Test.HasItem(Tile + "/Unreadable"));
		CHECK(CountMessagesBeginningWith(Test.Capture, "LogEditor", Warning) == 1);
	}

	TEST_CASE("A picture that another program writes again is drawn again once the window is back")
	{
		FContentBrowserTest Test;
		Test.WritePicture("Paint.png");
		Test.Refresh();
		DrawUntilPicturesAreDrawn(Test);
		const std::string Tile = "ContentBrowser/Tile/Paint.png";
		REQUIRE(ReadPictureMiddle(Test, Tile) == FColor(255, 0, 0, 255));

		WritePictureAgain(Test, "Paint.png", FColor(0, 0, 255, 255));
		DrawUntilPicturesAreDrawn(Test);
		CHECK(ReadPictureMiddle(Test, Tile) == FColor(255, 0, 0, 255));

		Test.ReturnFromAnotherProgram();
		DrawUntilPicturesAreDrawn(Test);
		CHECK(ReadPictureMiddle(Test, Tile) == FColor(0, 0, 255, 255));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A picture whose other key is loaded shows the pixels read for that, until they are let go of")
	{
		FContentBrowserTest Test;
		Test.WritePicture("Paint.png");
		Test.Refresh();
		// The picture is used as data, as a material's normal texture is.
		std::string Error;
		WTexture* const Data = FAssetManager::Load<WTexture>("Paint.png#Linear", Error);
		REQUIRE(Data != nullptr);
		Data->AddToRoot();
		DrawUntilPicturesAreDrawn(Test);
		const std::string Tile = "ContentBrowser/Tile/Paint.png";
		REQUIRE(ReadPictureMiddle(Test, Tile) == FColor(255, 0, 0, 255));

		// Another program paints it blue, and the content is read again: the tile shows what the colour texture would
		// be made of, once loaded.
		WritePictureAgain(Test, "Paint.png", FColor(0, 0, 255, 255));
		Test.ReturnFromAnotherProgram();
		DrawUntilPicturesAreDrawn(Test);
		CHECK(ReadPictureMiddle(Test, Tile) == FColor(255, 0, 0, 255));

		// Loaded, the colour texture is made of those pixels, and its picture stays.
		REQUIRE(FAssetManager::Load<WTexture>("Paint.png", Error) != nullptr);
		DrawUntilPicturesAreDrawn(Test);
		CHECK(ReadPictureMiddle(Test, Tile) == FColor(255, 0, 0, 255));

		// Once what was read is let go of, the tile shows the file as it is.
		Data->RemoveFromRoot();
		CollectGarbage();
		REQUIRE(FAssetManager::FindLoadedPackage("Paint.png") == nullptr);
		DrawUntilPicturesAreDrawn(Test);
		CHECK(ReadPictureMiddle(Test, Tile) == FColor(0, 0, 255, 255));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A file written again is drawn again for a new time alone, and for a new size alone")
	{
		FContentBrowserTest Test;
		const std::vector<std::string> Files = {"A.png", "B.png", "C.png", "D.png", "E.png", "F.png"};
		WritePictures(Test, Files);
		Test.Refresh();
		DrawUntilPicturesAreDrawn(Test);

		SUBCASE("The same pictures, written later")
		{
			for (const std::string& File : Files)
			{
				const std::filesystem::path Path = Test.Content / File;
				const std::uintmax_t SizeBefore = std::filesystem::file_size(Path);
				const std::filesystem::file_time_type TimeBefore = std::filesystem::last_write_time(Path);
				Test.WritePicture(File);
				REQUIRE(std::filesystem::file_size(Path) == SizeBefore);
				std::filesystem::last_write_time(Path, TimeBefore + std::chrono::seconds(2));
			}
		}
		SUBCASE("Larger pictures, at the times of those before")
		{
			for (const std::string& File : Files)
			{
				const std::filesystem::path Path = Test.Content / File;
				const std::uintmax_t SizeBefore = std::filesystem::file_size(Path);
				const std::filesystem::file_time_type TimeBefore = std::filesystem::last_write_time(Path);
				std::string Error;
				REQUIRE(FImageFile::SavePng(FImage(5, 5, FColor(255, 0, 0, 255)), Path, Error));
				REQUIRE(std::filesystem::file_size(Path) != SizeBefore);
				std::filesystem::last_write_time(Path, TimeBefore);
			}
		}
		Test.ReturnFromAnotherProgram();

		CHECK(Test.HasItem(PicturesTask));
		DrawUntilPicturesAreDrawn(Test);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A change to a material draws its picture again, and no other")
	{
		FContentBrowserTest Test;
		WritePictures(Test, {"A.png", "B.png", "C.png", "D.png", "E.png", "F.png"});
		RunCommand(Test, "Asset.CreateMaterial", R"({"Path": "Paint.wwmaterial"})");
		RunCommand(Test,
			"Asset.SetProperty",
			R"({"Asset": "Paint.wwmaterial", "Property": "BaseColor", "Value": [1, 0, 0, 1]})");
		Test.Refresh();
		DrawUntilPicturesAreDrawn(Test);
		const std::string Tile = "ContentBrowser/Tile/Paint.wwmaterial";
		REQUIRE(IsReddish(ReadPictureMiddle(Test, Tile)));

		// One picture to draw is drawn in the frame after it is asked for, before the status bar says that it waits.
		RunCommand(Test,
			"Asset.SetProperty",
			R"({"Asset": "Paint.wwmaterial", "Property": "BaseColor", "Value": [0, 0, 1, 1]})");
		for (int32 Frame = 0; Frame < 5; ++Frame)
		{
			Test.DrawFrame();
			CHECK_FALSE(Test.HasItem(PicturesTask));
		}
		CHECK(IsBluish(ReadPictureMiddle(Test, Tile)));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The assets of a model that another program wrote again are drawn again when it is opened again")
	{
		FContentBrowserTest Test;
		const auto WriteModel = [&Test](std::string_view BaseColor)
		{
			FTestGltf Gltf;
			Gltf.Materials =
				std::format(R"([{{"name": "Paint", "pbrMetallicRoughness": {{"baseColorFactor": {}}}}}])", BaseColor);
			WriteTestGltfFile(
				Test.MakeFilePath("Models/Crate.gltf"), Gltf.BuildWithEmbeddedBuffer(MakeTestSquareBuffer()));
		};
		WriteModel("[1, 0, 0, 1]");
		Test.Refresh();
		Test.DoubleClick("ContentBrowser/Folder/Models");
		const std::string Model = "ContentBrowser/Tile/Models/Crate.gltf";
		const std::string Material = Model + "#Materials/0";
		Test.DoubleClick(Model);
		DrawUntilPicturesAreDrawn(Test);
		REQUIRE(IsReddish(ReadPictureMiddle(Test, Material)));

		// Once the view has left it, the model is let go of, and another program writes it again, a little later.
		Test.Click("ContentBrowser/Tree/Content/Models");
		Test.DrawFrames(3);
		CollectGarbage();
		REQUIRE(FAssetManager::FindLoaded("Models/Crate.gltf#Materials/0") == nullptr);
		const std::filesystem::path File = Test.Content / "Models" / "Crate.gltf";
		const std::filesystem::file_time_type Before = std::filesystem::last_write_time(File);
		WriteModel("[0, 0, 1, 1]");
		std::filesystem::last_write_time(File, Before + std::chrono::seconds(2));
		Test.ReturnFromAnotherProgram();

		Test.DoubleClick(Model);
		DrawUntilPicturesAreDrawn(Test);
		CHECK(IsBluish(ReadPictureMiddle(Test, Material)));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A model shown opened is held again as the asset manager has it when the project is opened again")
	{
		FContentBrowserTest Test;
		Test.WriteSquare("Models/Crate.gltf");
		Test.Refresh();
		Test.DoubleClick("ContentBrowser/Folder/Models");
		const std::string Model = "ContentBrowser/Tile/Models/Crate.gltf";
		Test.DoubleClick(Model);
		DrawUntilPicturesAreDrawn(Test);

		// Opening a project has the asset manager forget what it loaded, also when it is the same project.
		RunCommand(Test,
			"Project.Open",
			std::format(
				R"({{"Path": {}}})", WriteTestJson(FJsonValue(FFileHelper::PathToUtf8(Test.Content.parent_path())))));
		Test.DrawFrames(3);

		REQUIRE(Test.HasItem(Model + "#Materials/0"));
		CollectGarbage();
		CHECK(FAssetManager::FindLoaded("Models/Crate.gltf#Materials/0") != nullptr);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A material is shown on a ball, drawn again when it changes and when the change is undone")
	{
		FContentBrowserTest Test;
		RunCommand(Test, "Asset.CreateMaterial", R"({"Path": "Paint.wwmaterial"})");
		RunCommand(Test,
			"Asset.SetProperty",
			R"({"Asset": "Paint.wwmaterial", "Property": "BaseColor", "Value": [1, 0, 0, 1]})");
		DrawUntilPicturesAreDrawn(Test);
		const std::string Tile = "ContentBrowser/Tile/Paint.wwmaterial";
		CHECK(IsReddish(ReadPictureMiddle(Test, Tile)));

		RunCommand(Test,
			"Asset.SetProperty",
			R"({"Asset": "Paint.wwmaterial", "Property": "BaseColor", "Value": [0, 0, 1, 1]})");
		DrawUntilPicturesAreDrawn(Test);
		CHECK(IsBluish(ReadPictureMiddle(Test, Tile)));

		RunCommand(Test, "Edit.Undo");
		DrawUntilPicturesAreDrawn(Test);
		CHECK(IsReddish(ReadPictureMiddle(Test, Tile)));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A prefab is shown as a copy of its tree, drawn again when it is written over")
	{
		FContentBrowserTest Test;
		for (const auto& [File, Colour] :
			{std::pair{"Red.wwmaterial", "[1, 0, 0, 1]"}, std::pair{"Blue.wwmaterial", "[0, 0, 1, 1]"}})
		{
			RunCommand(Test, "Asset.CreateMaterial", std::format(R"({{"Path": "{}"}})", File));
			RunCommand(Test,
				"Asset.SetProperty",
				std::format(R"({{"Asset": "{}", "Property": "BaseColor", "Value": {}}})", File, Colour));
			RunCommand(Test, "Asset.Save", std::format(R"({{"Asset": "{}"}})", File));
		}
		const int64 Crate = RunCommand(Test, "Entity.Create", R"({"Name": "Crate"})").FindMember("Id")->GetInteger();
		const int64 Shown = RunCommand(
			Test, "Component.Add", std::format(R"({{"Entity": {}, "Class": "WStaticMeshComponent"}})", Crate))
								.FindMember("Id")
								->GetInteger();
		const auto SetShown = [&Test, Shown](std::string_view Property, std::string_view Value)
		{
			RunCommand(Test,
				"Object.SetProperty",
				std::format(R"({{"Object": {}, "Property": "{}", "Value": "{}"}})", Shown, Property, Value));
		};
		SetShown("Mesh", "Engine/Shapes#Cube");
		SetShown("Material", "Red.wwmaterial");
		RunCommand(Test, "Asset.CreatePrefab", std::format(R"({{"Entity": {}, "Path": "Crate.wwprefab"}})", Crate));
		DrawUntilPicturesAreDrawn(Test);
		const std::string Tile = "ContentBrowser/Tile/Crate.wwprefab";
		CHECK(IsReddish(ReadPictureMiddle(Test, Tile)));

		SetShown("Material", "Blue.wwmaterial");
		RunCommand(Test,
			"Asset.CreatePrefab",
			std::format(R"({{"Entity": {}, "Path": "Crate.wwprefab", "Overwrite": true}})", Crate));
		DrawUntilPicturesAreDrawn(Test);
		CHECK(IsBluish(ReadPictureMiddle(Test, Tile)));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The picture of a prefab whose copy warns logs the warning once, and not in the frames after")
	{
		FContentBrowserTest Test;
		Test.WriteText("Odd.wwprefab", R"({"Format": "WhiteWolfPrefab", "Version": 2, "Entities": [
			{"Id": 1, "Properties": {"Name": "Odd"}, "Components": [
				{"Id": 2, "Class": "WStaticMeshComponent", "Properties": {"Mesh": "Engine/Shapes#Cube"}},
				{"Id": 3, "Class": "WNoSuchComponent", "Properties": {"Speed": 2.5}}]}]})");
		Test.ReturnFromAnotherProgram();

		DrawUntilPicturesAreDrawn(Test);

		CHECK(Test.HasItem("ContentBrowser/Tile/Odd.wwprefab/Picture"));
		CHECK(CountMessagesBeginningWith(Test.Capture, "LogScene", "Spawning prefab: ") == 1);
		Test.DrawFrames(30);
		CHECK(CountMessagesBeginningWith(Test.Capture, "LogScene", "Spawning prefab: ") == 1);
	}

	TEST_CASE(
		"A prefab that shows nothing has a tile as before its picture, says why in its tooltip, and warns of nothing")
	{
		FContentBrowserTest Test;
		Test.WriteText("Lamp.wwprefab", R"({"Format": "WhiteWolfPrefab", "Version": 2, "Entities": [
			{"Id": 1, "Properties": {"Name": "Lamp"}, "Components": [{"Id": 2, "Class": "WPointLightComponent"}]}]})");
		Test.ReturnFromAnotherProgram();
		const std::string Tile = "ContentBrowser/Tile/Lamp.wwprefab";

		// The count of the pictures ends: what shows nothing is made once, as a picture is.
		DrawUntilPicturesAreDrawn(Test);

		CHECK_FALSE(Test.HasItem(Tile + "/Picture"));
		CHECK_FALSE(Test.HasItem(Tile + "/Unreadable"));
		Test.MoveMouse(Test.RequireItem(Tile).GetCenter());
		Test.DrawFrames(TileRestingFrameCount);
		CHECK(Test.HasItem(Tile + "/Tooltip/NothingToShow"));
		CHECK_FALSE(Test.HasItem(Tile + "/Tooltip/Unreadable"));
		for (int32 Frame = 0; Frame < 30; ++Frame)
		{
			Test.DrawFrame();
			CHECK_FALSE(Test.HasItem(PicturesTask));
		}
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The tooltip of a prefab that shows nothing says so in the colour of what is disabled")
	{
		FContentBrowserTest Test;
		Test.WriteText("Lamp.wwprefab", R"({"Format": "WhiteWolfPrefab", "Version": 2, "Entities": [
			{"Id": 1, "Properties": {"Name": "Lamp"}, "Components": [{"Id": 2, "Class": "WPointLightComponent"}]}]})");
		Test.ReturnFromAnotherProgram();
		const std::string Tile = "ContentBrowser/Tile/Lamp.wwprefab";
		DrawUntilPicturesAreDrawn(Test);
		Test.MoveMouse(Test.RequireItem(Tile).GetCenter());
		Test.DrawFrames(TileRestingFrameCount);
		REQUIRE(Test.HasItem(Tile + "/Tooltip/NothingToShow"));

		// The word of the kind is written in the colour of what is disabled, and the name of the file in that of text.
		const FColor DisabledColor = ReadTextColor(Test, Tile + "/Tooltip/Kind");
		REQUIRE_FALSE(IsWithinOne(DisabledColor, ReadTextColor(Test, Tile + "/Tooltip")));
		CHECK(IsWithinOne(ReadTextColor(Test, Tile + "/Tooltip/NothingToShow"), DisabledColor));
	}

	TEST_CASE("Materials that are changed over many frames are drawn again once, when the change is done")
	{
		FContentBrowserTest Test;
		const std::vector<std::string> Materials = {"A.wwmaterial", "B.wwmaterial", "C.wwmaterial"};
		const auto SetBaseColors = [&Test, &Materials](std::string_view Value)
		{
			for (const std::string& Material : Materials)
			{
				RunCommand(Test,
					"Asset.SetProperty",
					std::format(R"({{"Asset": "{}", "Property": "BaseColor", "Value": {}}})", Material, Value));
			}
		};
		for (const std::string& Material : Materials)
		{
			RunCommand(Test, "Asset.CreateMaterial", std::format(R"({{"Path": "{}"}})", Material));
		}
		SetBaseColors("[1, 0, 0, 1]");
		DrawUntilPicturesAreDrawn(Test);
		const std::string Tile = "ContentBrowser/Tile/A.wwmaterial";

		// As values are dragged in the Details panel: one step of the history, commands in every frame. Were the
		// pictures drawn again for each, two of the three would wait behind the first, and the status bar say so.
		Test.Editor.BeginStep("Set Base Color");
		for (const char* const Value : {"[0.5, 0, 0.5, 1]", "[0.25, 0, 0.75, 1]", "[0, 0, 1, 1]"})
		{
			SetBaseColors(Value);
			for (int32 Frame = 0; Frame < 3; ++Frame)
			{
				Test.DrawFrame();
				CHECK_FALSE(Test.HasItem(PicturesTask));
			}
			CHECK(IsReddish(ReadPictureMiddle(Test, Tile)));
		}
		Test.Editor.EndStep();

		DrawUntilPicturesAreDrawn(Test);
		for (const std::string& Material : Materials)
		{
			CAPTURE(Material);
			CHECK(IsBluish(ReadPictureMiddle(Test, "ContentBrowser/Tile/" + Material)));
		}
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("At another scale the pictures are drawn again for their size, and the tiles keep showing them till then")
	{
		FContentBrowserTest Test;
		const std::vector<std::string> Tiles =
			WritePictures(Test, {"A.png", "B.png", "C.png", "D.png", "E.png", "F.png", "G.png", "H.png"});
		Test.Refresh();
		DrawUntilPicturesAreDrawn(Test);

		Test.Ui->SetScale(1.5f);
		bool bWereDrawnAgain = false;
		for (int32 Frame = 0; Frame < 30; ++Frame)
		{
			Test.DrawFrame();
			bWereDrawnAgain = bWereDrawnAgain || Test.HasItem(PicturesTask);
			for (const std::string& Tile : Tiles)
			{
				if (Test.HasItem(Tile))
				{
					CAPTURE(Tile);
					CHECK(Test.HasItem(Tile + "/Picture"));
				}
			}
		}

		CHECK(bWereDrawnAgain);
		CHECK_FALSE(Test.HasItem(PicturesTask));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A model's tile has no picture, and the assets of an opened model have theirs, from the model held open")
	{
		FContentBrowserTest Test;
		Test.WriteSquare("Models/Crate.gltf");
		Test.Refresh();
		Test.DoubleClick("ContentBrowser/Folder/Models");
		DrawUntilPicturesAreDrawn(Test);
		const std::string Model = "ContentBrowser/Tile/Models/Crate.gltf";
		CHECK_FALSE(Test.HasItem(Model + "/Picture"));
		CHECK(CountMessagesBeginningWith(Test.Capture, "LogAssets", "Loaded 'Models/") == 0);

		Test.DoubleClick(Model);
		DrawUntilPicturesAreDrawn(Test);
		CHECK(Test.HasItem(Model + "#Meshes/0/Primitives/0/Picture"));
		CHECK(Test.HasItem(Model + "#Materials/0/Picture"));
		// The model is read once for all its pictures, and stays loaded while it is shown: the collections that the
		// pictures on the stage asked for do not take it.
		CHECK(CountMessagesBeginningWith(Test.Capture, "LogAssets", "Loaded 'Models/Crate.gltf'") == 1);
		RunRequestedCollection();
		CHECK(FAssetManager::FindLoaded("Models/Crate.gltf#Materials/0") != nullptr);

		// While it is only shown, nothing asks for a collection: what nothing refers to stays until one is due.
		const TWeakObjectPtr<WMaterial> Unreferenced(NewObject<WMaterial>());
		Test.DrawFrames(6);
		RunRequestedCollection();
		CHECK(Unreferenced.IsValid());

		// Once the view leaves it, it is let go of, and a collection is asked for, which takes it.
		Test.Click("ContentBrowser/Tree/Content/Models");
		Test.DrawFrames(3);
		RunRequestedCollection();
		CHECK(FAssetManager::FindLoaded("Models/Crate.gltf#Materials/0") == nullptr);
		CHECK_FALSE(Unreferenced.IsValid());

		// Opened again, it is not read: the pictures that were drawn of its assets are there in the first frame that
		// shows the assets, while the button of the double click is still down, when no picture is drawn.
		Test.DrawFrames(DoubleClickPauseFrameCount);
		Test.MoveMouse(Test.RequireItem(Model).GetCenter());
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Released);
		Test.DrawFrame();
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
		for (int32 Frame = 0; Frame < 5 && !Test.HasItem(Model + "#Materials/0"); ++Frame)
		{
			Test.DrawFrame();
		}
		REQUIRE(Test.HasItem(Model + "#Materials/0"));
		CHECK(Test.HasItem(Model + "#Materials/0/Picture"));
		CHECK(Test.HasItem(Model + "#Meshes/0/Primitives/0/Picture"));
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Released);
		Test.DrawFrames(3);
		CHECK_FALSE(Test.HasItem(PicturesTask));
		CHECK(CountMessagesBeginningWith(Test.Capture, "LogAssets", "Loaded 'Models/Crate.gltf'") == 1);
		CHECK(FAssetManager::FindLoaded("Models/Crate.gltf#Materials/0") == nullptr);

		// A picture that has to be drawn anew, as at another scale, has the model read once more, for all of them, and
		// held while it is shown.
		Test.Ui->SetScale(1.5f);
		DrawUntilPicturesAreDrawn(Test);
		CHECK(Test.HasItem(Model + "#Materials/0/Picture"));
		CHECK(CountMessagesBeginningWith(Test.Capture, "LogAssets", "Loaded 'Models/Crate.gltf'") == 2);
		RunRequestedCollection();
		CHECK(FAssetManager::FindLoaded("Models/Crate.gltf#Materials/0") != nullptr);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The model that a view holds open is let go of at once for the content of another project")
	{
		FContentBrowserTest Test;
		Test.WriteSquare("Models/Crate.gltf");
		Test.Refresh();
		Test.DoubleClick("ContentBrowser/Folder/Models");
		Test.DoubleClick("ContentBrowser/Tile/Models/Crate.gltf");
		DrawUntilPicturesAreDrawn(Test);
		const TWeakObjectPtr<WAssetPackage> Held(FAssetManager::FindLoadedPackage("Models/Crate.gltf"));
		REQUIRE(Held.IsValid());

		const FScopedTempDirectory Other;
		CreateTestProject(Test.Editor, Other.GetPath());
		Test.DrawFrame();
		CollectGarbage();

		CHECK_FALSE(Held.IsValid());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A model that another program writes while it is shown opened is read again once what was read is gone")
	{
		FContentBrowserTest Test;
		// Writes the test square as a model with the materials given, as the JSON of glTF's "materials".
		const auto WriteModel = [&Test](std::string_view Materials)
		{
			FTestGltf Gltf;
			Gltf.Materials = Materials;
			WriteTestGltfFile(
				Test.MakeFilePath("Models/Crate.gltf"), Gltf.BuildWithEmbeddedBuffer(MakeTestSquareBuffer()));
		};
		constexpr std::string_view RedPaint =
			R"([{"name": "Paint", "pbrMetallicRoughness": {"baseColorFactor": [1, 0, 0, 1]}}])";
		constexpr std::string_view BluePaintAndMore =
			R"([{"name": "Paint", "pbrMetallicRoughness": {"baseColorFactor": [0, 0, 1, 1]}}, {"name": "More"}])";
		WriteModel(RedPaint);
		Test.Refresh();
		Test.DoubleClick("ContentBrowser/Folder/Models");
		const std::string Model = "ContentBrowser/Tile/Models/Crate.gltf";
		const std::string Material = Model + "#Materials/0";
		const std::string SecondMaterial = Model + "#Materials/1";
		Test.DoubleClick(Model);
		DrawUntilPicturesAreDrawn(Test);
		REQUIRE(IsReddish(ReadPictureMiddle(Test, Material)));
		REQUIRE_FALSE(Test.HasItem(SecondMaterial));
		// The collections that the pictures asked for are run, so that what follows is collected only if asked again.
		RunRequestedCollection();
		const std::filesystem::path File = Test.Content / "Models" / "Crate.gltf";
		const std::filesystem::file_time_type Before = std::filesystem::last_write_time(File);

		SUBCASE("Nothing else uses the model: it is collected, read again and held as it is now")
		{
			WriteModel(BluePaintAndMore);
			std::filesystem::last_write_time(File, Before + std::chrono::seconds(2));
			Test.ReturnFromAnotherProgram();
			// What the editor has loaded of the model is the file as it was, and so are the tiles, until it is gone.
			DrawUntilPicturesAreDrawn(Test);
			CHECK(IsReddish(ReadPictureMiddle(Test, Material)));
			CHECK_FALSE(Test.HasItem(SecondMaterial));

			// The browser holds it no longer and has asked for a collection, which takes it: the file is then looked
			// into again, and shown as it is, with the material that it has now.
			RunRequestedCollection();
			DrawUntilPicturesAreDrawn(Test);
			CHECK(IsBluish(ReadPictureMiddle(Test, Material)));
			CHECK(Test.HasItem(SecondMaterial + "/Picture"));
			CollectGarbage();
			CHECK(FAssetManager::FindLoaded("Models/Crate.gltf#Materials/0") != nullptr);
			CHECK(CountMessagesBeginningWith(Test.Capture, "LogAssets", "Loaded 'Models/Crate.gltf'") == 2);
		}
		SUBCASE("Written once more before what was read is gone, it is read as it is then, and once")
		{
			WriteModel(BluePaintAndMore);
			std::filesystem::last_write_time(File, Before + std::chrono::seconds(2));
			Test.ReturnFromAnotherProgram();
			// Again, while the editor has the keyboard, so that nothing reads the content again.
			WriteModel(R"([{"name": "Paint", "pbrMetallicRoughness": {"baseColorFactor": [0, 1, 0, 1]}}])");
			std::filesystem::last_write_time(File, Before + std::chrono::seconds(4));

			for (int32 Round = 0; Round < 4; ++Round)
			{
				RunRequestedCollection();
				DrawUntilPicturesAreDrawn(Test);
			}

			const FColor Middle = ReadPictureMiddle(Test, Material);
			CHECK(Middle.G > 2 * Middle.R);
			CHECK(Middle.G > 2 * Middle.B);
			CHECK_FALSE(Test.HasItem(SecondMaterial));
			CHECK(CountMessagesBeginningWith(Test.Capture, "LogAssets", "Loaded 'Models/Crate.gltf'") == 2);
		}
		SUBCASE("The scene uses the model: it stays as the editor has it, and so do its tiles")
		{
			RunCommand(Test, "Asset.Place", R"({"Asset": "Models/Crate.gltf"})");
			WriteModel(BluePaintAndMore);
			std::filesystem::last_write_time(File, Before + std::chrono::seconds(2));
			Test.ReturnFromAnotherProgram();

			RunRequestedCollection();
			DrawUntilPicturesAreDrawn(Test);
			CHECK(IsReddish(ReadPictureMiddle(Test, Material)));
			CHECK_FALSE(Test.HasItem(SecondMaterial));
			CHECK(CountMessagesBeginningWith(Test.Capture, "LogAssets", "Loaded 'Models/Crate.gltf'") == 1);

			// The browser asked once for the collection that would take what was read. The scene keeps it, and nothing
			// asks again in the frames that follow: what nothing refers to stays until a collection is due.
			const TWeakObjectPtr<WMaterial> Unreferenced(NewObject<WMaterial>());
			Test.DrawFrames(6);
			RunRequestedCollection();
			CHECK(Unreferenced.IsValid());
		}
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A model written anew while the scene uses it is looked into again once the scene lets it go")
	{
		FContentBrowserTest Test;
		// Writes the test square as a model with the materials given, as the JSON of glTF's "materials".
		const auto WriteModel = [&Test](std::string_view Materials)
		{
			FTestGltf Gltf;
			Gltf.Materials = Materials;
			WriteTestGltfFile(
				Test.MakeFilePath("Models/Crate.gltf"), Gltf.BuildWithEmbeddedBuffer(MakeTestSquareBuffer()));
		};
		WriteModel(R"([{"name": "Paint", "pbrMetallicRoughness": {"baseColorFactor": [1, 0, 0, 1]}}])");
		Test.Refresh();
		Test.DoubleClick("ContentBrowser/Folder/Models");
		const std::string Model = "ContentBrowser/Tile/Models/Crate.gltf";
		const std::string Material = Model + "#Materials/0";
		const std::string SecondMaterial = Model + "#Materials/1";
		Test.DoubleClick(Model);
		DrawUntilPicturesAreDrawn(Test);
		const int64 Placed =
			RunCommand(Test, "Asset.Place", R"({"Asset": "Models/Crate.gltf"})").FindMember("Id")->GetInteger();

		// Another program writes the model while the view shows it, and the view shows what the scene uses of it.
		const std::filesystem::path File = Test.Content / "Models" / "Crate.gltf";
		const std::filesystem::file_time_type Before = std::filesystem::last_write_time(File);
		WriteModel(
			R"([{"name": "Paint", "pbrMetallicRoughness": {"baseColorFactor": [0, 0, 1, 1]}}, {"name": "More"}])");
		std::filesystem::last_write_time(File, Before + std::chrono::seconds(2));
		Test.ReturnFromAnotherProgram();
		RunRequestedCollection();
		DrawUntilPicturesAreDrawn(Test);
		REQUIRE(IsReddish(ReadPictureMiddle(Test, Material)));
		REQUIRE_FALSE(Test.HasItem(SecondMaterial));

		// Once the view no longer shows the model, the scene lets go of it, and what was read is collected.
		const auto LetGoOfModel = [&Test, Placed]
		{
			Test.DrawFrames(3);
			RunCommand(Test, "Entity.Delete", std::format(R"({{"Entity": {}}})", Placed));
			CollectGarbage();
			REQUIRE(FAssetManager::FindLoadedPackage("Models/Crate.gltf") == nullptr);
		};
		SUBCASE("The view leaves the model, and goes back into it")
		{
			Test.Click("ContentBrowser/Tree/Content/Models");
			LetGoOfModel();
			Test.DoubleClick(Model);
		}
		SUBCASE("The Content Browser goes behind the Output Log, and comes back in front")
		{
			Test.Click("Tab/Output Log");
			LetGoOfModel();
			Test.Click("Tab/Content Browser");
		}

		// The model is looked into as it is now, and shown so, with the material that it has since.
		DrawUntilPicturesAreDrawn(Test);
		CHECK(IsBluish(ReadPictureMiddle(Test, Material)));
		CHECK(Test.HasItem(SecondMaterial + "/Picture"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A model that cannot be read has no pictures to draw, and is shown and held once it is mended")
	{
		FContentBrowserTest Test;
		Test.WriteText("Broken.gltf", "This is no glTF");
		Test.Refresh();

		Test.DoubleClick("ContentBrowser/Tile/Broken.gltf");
		DrawUntilPicturesAreDrawn(Test);

		CHECK(Test.HasItem("ContentBrowser/Error"));
		CHECK(CountMessagesBeginningWith(Test.Capture, "LogEditor", "Command Asset.Describe failed") == 1);
		CHECK(CountLoggedProblems(Test.Capture) == 1);

		// Another program writes a model that can be read: the view, which is still in it, shows its assets.
		Test.WriteSquare("Broken.gltf");
		Test.ReturnFromAnotherProgram();
		DrawUntilPicturesAreDrawn(Test);
		CHECK_FALSE(Test.HasItem("ContentBrowser/Error"));
		CHECK(Test.HasItem("ContentBrowser/Tile/Broken.gltf#Materials/0/Picture"));
		CollectGarbage();
		CHECK(FAssetManager::FindLoaded("Broken.gltf#Materials/0") != nullptr);
		CHECK(CountLoggedProblems(Test.Capture) == 1);
	}

	TEST_CASE("An environment has its picture, as wide as the tile and half as high, in the middle of its square")
	{
		FContentBrowserTest Test;
		Test.WriteEnvironment("Sky.hdr");
		Test.Refresh();
		DrawUntilPicturesAreDrawn(Test);
		const std::string Tile = "ContentBrowser/Tile/Sky.hdr";

		// White all over, which the square around it is not.
		const FColor White(255, 255, 255, 255);
		CHECK(ReadPictureMiddle(Test, Tile) == White);
		const FUiRectangle Area = Test.RequireItem(Tile + "/Picture");
		const FImage Picture = Test.ReadPicture();
		const int32 Left = static_cast<int32>(Area.Left) + 2;
		const int32 Right = static_cast<int32>(Area.Right) - 3;
		const int32 Middle = static_cast<int32>(Area.GetCenter().y);
		const int32 Eighth = static_cast<int32>(Area.GetHeight() / 8.0f);
		CHECK(Picture.GetPixel(Left, Middle) == White);
		CHECK(Picture.GetPixel(Right, Middle) == White);
		CHECK(Picture.GetPixel(Left, static_cast<int32>(Area.Top) + Eighth) != White);
		CHECK(Picture.GetPixel(Left, static_cast<int32>(Area.Bottom) - 1 - Eighth) != White);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A sound has its waveform as its picture, and a band in a colour that no other kind has")
	{
		FContentBrowserTest Test;
		// Eight tiles: a folder, a model, a material, a scene, a picture, an environment and two sounds; and the mesh
		// of the model once it is opened.
		Test.WriteSquare("Models/Crate.gltf");
		Test.WriteSquare("Crate.gltf");
		Test.WriteText("Brick.wwmaterial", EmptyMaterialText);
		Test.WriteText("Level.wwscene", "A scene is not read to be shown");
		Test.WritePicture("Paint.png");
		Test.WriteEnvironment("Sky.hdr");
		Test.WriteLoudSound("Loud.wav");
		Test.WriteSound("Silence.wav", 2, 48000, std::vector<int16>(2000, 0));
		Test.Refresh();
		DrawUntilPicturesAreDrawn(Test);
		const std::string Loud = "ContentBrowser/Tile/Loud.wav";
		const std::string Silence = "ContentBrowser/Tile/Silence.wav";
		REQUIRE(Test.HasItem(Loud + "/Picture"));
		REQUIRE(Test.HasItem(Silence + "/Picture"));

		// The loud sound fills its waveform, as wide as the tile and half as high, from the highest to the lowest in
		// every column; the square is filled above and below it in a colour of its own.
		const FColor LoudMiddle = ReadPictureMiddle(Test, Loud);
		CHECK(LoudMiddle.R + LoudMiddle.G + LoudMiddle.B > 600);
		const FUiRectangle Area = Test.RequireItem(Loud + "/Picture");
		const FImage Picture = Test.ReadPicture();
		const int32 Middle = static_cast<int32>(Area.GetCenter().y);
		const int32 Eighth = static_cast<int32>(Area.GetHeight() / 8.0f);
		CHECK(Picture.GetPixel(static_cast<int32>(Area.Left) + 2, Middle) == LoudMiddle);
		CHECK(Picture.GetPixel(static_cast<int32>(Area.Right) - 3, Middle) == LoudMiddle);
		CHECK(Picture.GetPixel(static_cast<int32>(Area.Left) + 2, static_cast<int32>(Area.Top) + Eighth) != LoudMiddle);
		CHECK(Picture.GetPixel(static_cast<int32>(Area.Left) + 2, static_cast<int32>(Area.Bottom) - 1 - Eighth) !=
			LoudMiddle);
		// Silence is a line across the middle, with the ground of the waveform above and below it.
		const FUiRectangle SilenceArea = Test.RequireItem(Silence + "/Picture");
		const int32 SilenceX = static_cast<int32>(SilenceArea.GetCenter().x);
		const int32 SilenceMiddle = static_cast<int32>(SilenceArea.GetCenter().y);
		const int32 Sixteenth = static_cast<int32>(SilenceArea.GetHeight() / 16.0f);
		bool bHasLine = false;
		for (int32 Y = SilenceMiddle - 1; Y <= SilenceMiddle + 1; ++Y)
		{
			bHasLine = bHasLine || Picture.GetPixel(SilenceX, Y) == LoudMiddle;
		}
		CHECK(bHasLine);
		const FColor Ground = Picture.GetPixel(SilenceX, SilenceMiddle - Sixteenth);
		CHECK(Ground != LoudMiddle);
		CHECK(Picture.GetPixel(SilenceX, SilenceMiddle + Sixteenth) == Ground);

		// The band along the bottom of the square of each tile, found where it is on the sound's.
		const FUiRectangle LoudTile = Test.RequireItem(Loud);
		const auto ReadBand = [&](const FImage& Surface, const std::string& Tile)
		{
			const FUiRectangle Rectangle = Test.RequireItem(Tile);
			return Surface.GetPixel(static_cast<int32>(Rectangle.Left + (Area.GetCenter().x - LoudTile.Left)),
				static_cast<int32>(Rectangle.Top + (Area.Bottom - LoudTile.Top)) - 2);
		};
		const FColor SoundBand = ReadBand(Picture, Loud);
		CHECK(ReadBand(Picture, Silence) == SoundBand);
		for (const char* const Other : {"ContentBrowser/Folder/Models",
				 "ContentBrowser/Tile/Crate.gltf",
				 "ContentBrowser/Tile/Brick.wwmaterial",
				 "ContentBrowser/Tile/Level.wwscene",
				 "ContentBrowser/Tile/Paint.png",
				 "ContentBrowser/Tile/Sky.hdr"})
		{
			CAPTURE(Other);
			CHECK(ReadBand(Picture, Other) != SoundBand);
		}
		CHECK(SoundBand != LoudMiddle);

		Test.DoubleClick("ContentBrowser/Tile/Crate.gltf");
		DrawUntilPicturesAreDrawn(Test);
		const std::string Mesh = "ContentBrowser/Tile/Crate.gltf#Meshes/0/Primitives/0";
		REQUIRE(Test.HasItem(Mesh + "/Picture"));
		CHECK(ReadBand(Test.ReadPicture(), Mesh) != SoundBand);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The shapes that the engine has built in have pictures, also without a project")
	{
		FEditorUiTest Test;
		Test.Click("ContentBrowser/Tree/Engine");
		Test.DoubleClick("ContentBrowser/Tile/Engine/Shapes");
		DrawUntilPicturesAreDrawn(Test);

		for (const char* const Shape : {"Cube", "Plane", "Sphere"})
		{
			CAPTURE(Shape);
			CHECK(Test.HasItem(std::format("ContentBrowser/Tile/Engine/Shapes#{}/Picture", Shape)));
		}
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The pictures, and the model that the browser holds open, go with the user interface")
	{
		FContentBrowserTest Test;
		Test.WritePicture("Paint.png");
		Test.WriteSquare("Models/Crate.gltf");
		// The stage on which pictures are drawn is the editor's, and stays with it.
		FImage Stage;
		std::string Error;
		REQUIRE(
			Test.Editor.GetAssetPictures().Draw(
				Test.Editor.GetGraphics(), FAssetManager::CubeShape, 16, Stage, Error) == EAssetPictureResult::Drawn);
		Test.Ui.reset();
		CollectGarbage();
		const int32 ObjectCount = FGarbageCollector::GetObjectCount();

		Test.Ui = FEditorUi::Create(Test.Editor, *Test.Device, Error);
		REQUIRE(Test.Ui != nullptr);
		Test.DrawFrames(3);
		DrawUntilPicturesAreDrawn(Test);
		REQUIRE(Test.HasItem("ContentBrowser/Tile/Paint.png/Picture"));
		Test.DoubleClick("ContentBrowser/Folder/Models");
		Test.DoubleClick("ContentBrowser/Tile/Models/Crate.gltf");
		DrawUntilPicturesAreDrawn(Test);
		REQUIRE(Test.HasItem("ContentBrowser/Tile/Models/Crate.gltf#Materials/0/Picture"));
		Test.Ui.reset();
		CollectGarbage();

		CHECK(FGarbageCollector::GetObjectCount() == ObjectCount);
		CHECK(FAssetManager::FindLoaded("Models/Crate.gltf#Materials/0") == nullptr);
	}
}
