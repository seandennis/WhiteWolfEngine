#include "Assets/TestAssets.h"
#include "Commands/CommandResult.h"
#include "Editor.h"
#include "Json/JsonValue.h"
#include "Scene/SceneSerializer.h"
#include "TestEditorObjects.h"
#include "Ui/TestEditorUi.h"
#include "Ui/UiRectangle.h"

#include <doctest/doctest.h>

#include <ostream>
#include <string>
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
}
