#include "Assets/TestAssets.h"
#include "Editor.h"
#include "Input/Key.h"
#include "Math/Color.h"
#include "Math/Vector.h"
#include "Rendering/Image.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Ui/TestEditorUi.h"
#include "Ui/UiRectangle.h"

#include <doctest/doctest.h>

#include <format>
#include <ostream>
#include <string>
#include <vector>

// The eyes at the ends of the rows of the outliner, used as a person uses them: with the mouse, through FEditorUi.
// What hiding does to the viewport's picture, to a click and to a drop is for the tests of the viewport.

namespace
{
	std::string Row(int64 EntityId)
	{
		return std::format("Outliner/{}", EntityId);
	}

	std::string Eye(int64 EntityId)
	{
		return std::format("Outliner/{}/Eye", EntityId);
	}

	/**
	 * Returns how many pixels of the name of a row, between its left end and its eye, are as light as the letters of
	 * text that is not dimmed: the theme writes text in a grey of 192 and dimmed text in one of 109. The mouse is
	 * taken away first, as a row that it is over is lighter.
	 */
	int32 CountLightPixelsOfName(FEditorUiTest& Test, int64 EntityId)
	{
		Test.MoveMouse(Test.RequireItem("Viewport").GetCenter());
		const FUiRectangle Name = Test.RequireItem(Row(EntityId));
		const float NameRight = Test.RequireItem(Eye(EntityId)).Left;
		const FImage Picture = Test.ReadPicture();
		int32 Count = 0;
		for (int32 Y = static_cast<int32>(Name.Top); Y < static_cast<int32>(Name.Bottom); ++Y)
		{
			for (int32 X = static_cast<int32>(Name.Left); X < static_cast<int32>(NameRight); ++X)
			{
				Count += Picture.GetPixel(X, Y).R > 150 ? 1 : 0;
			}
		}
		return Count;
	}
}

TEST_SUITE("FOutlinerPanel eyes")
{
	TEST_CASE("Each row has an eye at its end, which hides the entity in the viewport and shows it again")
	{
		FEditorUiTest Test;
		const int64 Wall = Test.Editor.GetScene().CreateEntity("Wall")->GetId();
		const int64 Roof = Test.Editor.GetScene().CreateEntity("Roof")->GetId();
		Test.DrawFrame();

		// At the end of the row, and no higher than it.
		const FUiRectangle WallRow = Test.RequireItem(Row(Wall));
		const FUiRectangle WallEye = Test.RequireItem(Eye(Wall));
		CHECK(WallEye.Right == doctest::Approx(WallRow.Right).epsilon(0.01));
		CHECK(WallEye.Top >= WallRow.Top - 1.0f);
		CHECK(WallEye.Bottom <= WallRow.Bottom + 1.0f);

		Test.Click(Eye(Wall));
		CHECK(Test.Editor.GetHiddenEntities() == std::vector<int64>{Wall});
		Test.Click(Eye(Roof));
		CHECK(Test.Editor.GetHiddenEntities() == std::vector<int64>{Wall, Roof});
		Test.Click(Eye(Wall));
		CHECK(Test.Editor.GetHiddenEntities() == std::vector<int64>{Roof});

		// A click on an eye is none on its row.
		CHECK(Test.Editor.GetSelection().empty());
		CHECK_FALSE(Test.Editor.GetHistory().CanUndo());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The name of what the viewport leaves out, and of what is below it, is dimmed, and the rest is not")
	{
		FEditorUiTest Test;
		WScene& Scene = Test.Editor.GetScene();
		WEntity* const House = Scene.CreateEntity("House");
		const int64 Door = Scene.CreateEntity("Door", House)->GetId();
		const int64 Tree = Scene.CreateEntity("Tree")->GetId();
		Test.DrawFrame();
		REQUIRE(CountLightPixelsOfName(Test, House->GetId()) > 0);
		REQUIRE(CountLightPixelsOfName(Test, Door) > 0);

		Test.Click(Eye(House->GetId()));

		CHECK(CountLightPixelsOfName(Test, House->GetId()) == 0);
		CHECK(CountLightPixelsOfName(Test, Door) == 0);
		CHECK(CountLightPixelsOfName(Test, Tree) > 0);
		// The door is not hidden itself, and its eye says so.
		CHECK(Test.Editor.GetHiddenEntities() == std::vector<int64>{House->GetId()});
		CHECK_FALSE(Test.Editor.IsHidden(Door));
	}

	TEST_CASE("The field that a name is typed into stops short of the row's eye")
	{
		FEditorUiTest Test;
		const int64 Wall = Test.Editor.GetScene().CreateEntity("Wall")->GetId();
		Test.DrawFrame();
		Test.Click(Row(Wall));

		Test.PressKey(EKey::F2);

		REQUIRE(Test.HasItem("Outliner/Rename"));
		CHECK(Test.RequireItem("Outliner/Rename").Right <= Test.RequireItem(Eye(Wall)).Left);
		Test.Click(Eye(Wall));
		CHECK(Test.Editor.GetHiddenEntities() == std::vector<int64>{Wall});
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("While a game plays the rows have no eyes, and once it stops, what was hidden is hidden still")
	{
		FEditorUiTest Test;
		const int64 Wall = Test.Editor.GetScene().CreateEntity("Wall")->GetId();
		Test.Editor.SetHiddenEntities({Wall});
		Test.DrawFrame();
		REQUIRE(Test.HasItem(Eye(Wall)));

		Test.Editor.StartPlay();
		Test.DrawFrames(3);
		CHECK(Test.HasItem(Row(Wall)));
		CHECK_FALSE(Test.HasItem(Eye(Wall)));

		Test.Editor.StopPlay();
		Test.DrawFrames(3);
		CHECK(Test.HasItem(Eye(Wall)));
		CHECK(Test.Editor.IsHidden(Wall));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}
}
