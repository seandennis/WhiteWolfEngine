#include "Assets/TestAssets.h"
#include "Math/Vector.h"
#include "Ui/Panels/TestContentBrowser.h"
#include "Ui/TestEditorUi.h"
#include "Ui/UiRectangle.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <ostream>
#include <string>
#include <vector>

// What the tab of a sound says of it, and the tab of no other asset.

TEST_SUITE("FAssetEditors sounds")
{
	TEST_CASE("The tab of a sound says how long it is, its channels and its rate below its path")
	{
		FContentBrowserTest Test;
		// 24000 frames of two samples each.
		Test.WriteSound("Click.wav", 2, 48000, std::vector<int16>(48000, 100));
		// What the line says cannot be read off the surface. A folder that is called the same has a tooltip as wide.
		const std::string Facts = "0.5 seconds, 2 channels, 48000 Hz";
		std::filesystem::create_directories(Test.Content / Facts);
		Test.Refresh();

		Test.DoubleClick("ContentBrowser/Tile/Click.wav");
		// The tab is laid out in the frame after the double click, and has its whole width two frames later.
		Test.DrawFrames(3);

		const FUiRectangle Line = Test.RequireItem("AssetEditor/Click.wav/Facts");
		CHECK(Line.Top >= Test.RequireItem("AssetEditor/Click.wav/Path").Bottom);
		CHECK(Line.Bottom <= Test.RequireItem("AssetEditor/Click.wav/Picture").Top);

		const std::string FolderTile = "ContentBrowser/Folder/" + Facts;
		Test.MoveMouse(Test.RequireItem(FolderTile).GetCenter());
		Test.DrawFrames(TileRestingFrameCount);
		CHECK(Line.GetWidth() == doctest::Approx(Test.RequireItem(FolderTile + "/Tooltip").GetWidth()));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The tab of a picture has no such line")
	{
		FContentBrowserTest Test;
		Test.WritePicture("Wood.png");
		Test.Refresh();

		Test.DoubleClick("ContentBrowser/Tile/Wood.png");
		Test.DrawFrames(3);

		CHECK(Test.HasItem("AssetEditor/Wood.png/Path"));
		CHECK(Test.HasItem("AssetEditor/Wood.png/Picture"));
		CHECK_FALSE(Test.HasItem("AssetEditor/Wood.png/Facts"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}
}
