#include "Assets/TestAssets.h"
#include "Commands/CommandResult.h"
#include "Editor.h"
#include "Json/JsonValue.h"
#include "Math/Color.h"
#include "Math/Vector.h"
#include "Rendering/Image.h"
#include "Scene/SceneSerializer.h"
#include "TestEditorObjects.h"
#include "Ui/TestEditorUi.h"
#include "Ui/UiRectangle.h"

#include <doctest/doctest.h>

#include <ostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The tabs of the panels, as a person sees them: above what each panel shows, there to be clicked.

namespace
{
	/** The tab of each panel of the default layout, and an item that the panel shows below it once it is in front. */
	const std::vector<std::pair<std::string, std::string>> TabsAndItems = {
		{"Tab/Viewport", "Viewport"},
		{"Tab/Outliner", "Outliner/Search"},
		{"Tab/Details", "Details/NothingSelected"},
		{"Tab/Output Log", "OutputLog/Verbosity"},
		{"Tab/Content Browser", "ContentBrowser/Tiles"},
	};

	/**
	 * How far from an edge of a square the pixels are read that tell inside from outside: more than half a pixel, so
	 * that how the edge falls on the pixels does not matter, and less than the padding around the button on a tab.
	 */
	constexpr double EdgeDistance = 1.5;

	/**
	 * Checks that the button on a tab that closes its panel is named as the square that Dear ImGui fills when the mouse
	 * is on the button, which is as wide and as high as the letters: the pixels just inside each of its edges have the
	 * colour of a button under the mouse, and those just outside have not. The cross in the middle of the button
	 * reaches none of them.
	 */
	void CheckFilledUnderMouse(FEditorUiTest& Test, std::string_view CloseName)
	{
		const FUiRectangle Close = Test.RequireItem(CloseName);
		Test.MoveMouse(Close.GetCenter());
		Test.DrawFrames(2);
		REQUIRE(Test.RequireItem(CloseName) == Close);

		const FImage Picture = Test.ReadPicture();
		const auto PixelAt = [&Picture](double X, double Y)
		{
			return Picture.GetPixel(static_cast<int32>(X), static_cast<int32>(Y));
		};
		const FVector2D Middle = Close.GetCenter();
		const FColor Filled = PixelAt(Close.Left + EdgeDistance, Middle.y);
		CHECK(PixelAt(Close.Right - EdgeDistance, Middle.y) == Filled);
		CHECK(PixelAt(Middle.x, Close.Top + EdgeDistance) == Filled);
		CHECK(PixelAt(Middle.x, Close.Bottom - EdgeDistance) == Filled);
		CHECK(PixelAt(Close.Left - EdgeDistance, Middle.y) != Filled);
		CHECK(PixelAt(Close.Right + EdgeDistance, Middle.y) != Filled);
		CHECK(PixelAt(Middle.x, Close.Top - EdgeDistance) != Filled);
		CHECK(PixelAt(Middle.x, Close.Bottom + EdgeDistance) != Filled);
	}
}

TEST_SUITE("FUiPanel")
{
	TEST_CASE("The tab of every panel of the default layout is named, above what the panel shows")
	{
		FEditorUiTest Test;

		for (const auto& [TabName, ItemName] : TabsAndItems)
		{
			CAPTURE(TabName);
			// The Output Log and the Content Browser share a place, and one of them is behind the other.
			Test.Click(TabName);
			const FUiRectangle Tab = Test.RequireItem(TabName);
			const FUiRectangle Item = Test.RequireItem(ItemName);
			CHECK(Tab.GetWidth() > 0.0f);
			CHECK(Tab.GetHeight() > 0.0f);
			// Above the panel, and over it.
			CHECK(Tab.Bottom <= Item.Top);
			CHECK(Tab.Left < Item.Right);
			CHECK(Tab.Right > Item.Left);
		}
	}

	TEST_CASE("A panel that is closed has no tab, and has it again when it is opened")
	{
		FEditorUiTest Test;
		REQUIRE(Test.HasItem("Tab/Output Log"));

		Test.Click("Menu/Window");
		Test.Click("Menu/Window/Output Log");

		CHECK_FALSE(Test.HasItem("Tab/Output Log"));
		Test.Click("Menu/Window");
		Test.Click("Menu/Window/Output Log");
		CHECK(Test.HasItem("Tab/Output Log"));
	}

	TEST_CASE("A click on a tab changes neither the scene, its history nor what is selected")
	{
		FEditorUiTest Test;
		const FCommandResult Created = Test.Editor.ExecuteCommand("Entity.Create", ParseTestJson(R"({"Name": "A"})"));
		REQUIRE(Created.HasSucceeded());
		Test.Editor.SetSelection({Created.GetValue().FindMember("Id")->GetInteger()});
		Test.DrawFrames(3);
		const std::string SceneText = FSceneSerializer::SaveToText(Test.Editor.GetScene());
		const std::vector<std::string> UndoSteps = Test.Editor.GetHistory().GetUndoStepNames();
		const std::vector<int64> Selection = Test.Editor.GetSelection();

		for (const auto& [TabName, ItemName] : TabsAndItems)
		{
			CAPTURE(TabName);
			Test.Click(TabName);
		}

		CHECK(FSceneSerializer::SaveToText(Test.Editor.GetScene()) == SceneText);
		CHECK(Test.Editor.GetHistory().GetUndoStepNames() == UndoSteps);
		CHECK(Test.Editor.GetSelection() == Selection);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("At twice the scale the tabs are named still, and twice as high")
	{
		FEditorUiTest Test;
		const float HeightBefore = Test.RequireItem("Tab/Outliner").GetHeight();

		Test.Ui->SetScale(2.0f);
		Test.DrawFrames(3);

		for (const auto& [TabName, ItemName] : TabsAndItems)
		{
			CAPTURE(TabName);
			CHECK(Test.HasItem(TabName));
		}
		// Letters are drawn anew for their size and not stretched, so twice is not exact to the pixel.
		CHECK(Test.RequireItem("Tab/Outliner").GetHeight() == doctest::Approx(2.0f * HeightBefore).epsilon(0.1));
	}

	TEST_CASE("The button on the tab of a panel closes the panel, which the Window menu opens again")
	{
		FEditorUiTest Test;
		// The Content Browser is in front of the Output Log, with which it shares its place.
		REQUIRE(Test.HasItem("ContentBrowser/Tiles"));
		REQUIRE_FALSE(Test.HasItem("OutputLog/Verbosity"));

		Test.Click("Tab/Content Browser/Close");

		CHECK_FALSE(Test.HasItem("Tab/Content Browser"));
		CHECK_FALSE(Test.HasItem("Tab/Content Browser/Close"));
		CHECK_FALSE(Test.HasItem("ContentBrowser/Tiles"));
		CHECK(Test.HasItem("OutputLog/Verbosity"));
		// The Window menu opens the panel only if the button closed it: for an open panel, its entry closes it.
		Test.Click("Menu/Window");
		Test.Click("Menu/Window/Content Browser");
		CHECK(Test.HasItem("Tab/Content Browser"));
		CHECK(Test.HasItem("ContentBrowser/Tiles"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The button that closes a panel lies at the end of its tab, inside it")
	{
		FEditorUiTest Test;
		const FUiRectangle Tab = Test.RequireItem("Tab/Viewport");
		const FUiRectangle Close = Test.RequireItem("Tab/Viewport/Close");

		CHECK(Close.GetWidth() > 0.0f);
		CHECK(Close.GetWidth() == Close.GetHeight());
		CHECK(Close.Left > Tab.Left);
		CHECK(Close.Right < Tab.Right);
		CHECK(Close.Top > Tab.Top);
		CHECK(Close.Bottom < Tab.Bottom);
		CheckFilledUnderMouse(Test, "Tab/Viewport/Close");

		// It grows with the letters.
		Test.Ui->SetScale(2.0f);
		Test.DrawFrames(3);
		const FUiRectangle Larger = Test.RequireItem("Tab/Viewport/Close");
		CHECK(Larger.GetWidth() == doctest::Approx(2.0f * Close.GetWidth()).epsilon(0.1));
		CheckFilledUnderMouse(Test, "Tab/Viewport/Close");
	}
}
