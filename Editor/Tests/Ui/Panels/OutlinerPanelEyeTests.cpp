#include "Assets/TestAssets.h"
#include "Editor.h"
#include "Input/InputEvent.h"
#include "Input/Key.h"
#include "Input/MouseButton.h"
#include "Math/Color.h"
#include "Math/Vector.h"
#include "Rendering/Image.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Ui/TestEditorUi.h"
#include "Ui/UiRectangle.h"

#include <doctest/doctest.h>

#include <cmath>
#include <cstddef>
#include <format>
#include <initializer_list>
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

	/** Returns true if two places on the surface are no more than a pixel apart. */
	bool IsWithinAPixel(float First, float Second)
	{
		return std::abs(First - Second) <= 1.0f;
	}

	/** Takes the mouse off the outliner, whose rows and eyes are lighter under it, and returns the picture then. */
	FImage ReadPictureWithoutMouse(FEditorUiTest& Test)
	{
		Test.MoveMouse(Test.RequireItem("Viewport").GetCenter());
		return Test.ReadPicture();
	}

	/**
	 * Returns how many pixels of the name of a row, between its left end and its eye, are as light as the letters of
	 * text that is not dimmed: the theme writes text in a grey of 192 and dimmed text in one of 109.
	 */
	int32 CountLightPixelsOfName(FEditorUiTest& Test, int64 EntityId)
	{
		const FImage Picture = ReadPictureWithoutMouse(Test);
		const FUiRectangle Name = Test.RequireItem(Row(EntityId));
		const float NameRight = Test.RequireItem(Eye(EntityId)).Left;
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

	/** Returns the pixels that a rectangle of a picture holds, row by row. */
	std::vector<FColor> ReadPixels(const FImage& Picture, const FUiRectangle& Rectangle)
	{
		std::vector<FColor> Pixels;
		for (int32 Y = static_cast<int32>(Rectangle.Top); Y < static_cast<int32>(Rectangle.Bottom); ++Y)
		{
			for (int32 X = static_cast<int32>(Rectangle.Left); X < static_cast<int32>(Rectangle.Right); ++X)
			{
				Pixels.push_back(Picture.GetPixel(X, Y));
			}
		}
		return Pixels;
	}

	/** Returns true if a pixel is drawn on with the grey of a sign: clearly lighter than what is behind it. */
	bool IsInk(FColor Pixel, FColor Background)
	{
		return Pixel.R > Background.R + 25;
	}

	/**
	 * Returns how many pixels in the top left corner of an eye are drawn on. The stroke through an eye that is struck
	 * through begins there, and an open eye, an almond that is widest in the middle, has nothing there.
	 */
	int32 CountInkInCorner(const FImage& Picture, const FUiRectangle& EyeRectangle)
	{
		// Neither sign reaches the top right corner: what is behind the eye shows there.
		const FColor Background =
			Picture.GetPixel(static_cast<int32>(EyeRectangle.Right) - 2, static_cast<int32>(EyeRectangle.Top) + 1);
		// From a fifteenth of the eye's size in from its corner to four of them: where only the stroke is.
		const float Size = EyeRectangle.GetWidth();
		const int32 Begin = static_cast<int32>(Size * 1.05f / 15.0f);
		const int32 End = static_cast<int32>(Size * 4.05f / 15.0f);
		int32 Count = 0;
		for (int32 Y = Begin; Y < End; ++Y)
		{
			for (int32 X = Begin; X < End; ++X)
			{
				const FColor Pixel = Picture.GetPixel(
					static_cast<int32>(EyeRectangle.Left) + X, static_cast<int32>(EyeRectangle.Top) + Y);
				Count += IsInk(Pixel, Background) ? 1 : 0;
			}
		}
		return Count;
	}

	/** Returns true if the pupil of an eye is drawn, in its middle, which both signs have. */
	bool HasPupil(const FImage& Picture, const FUiRectangle& EyeRectangle)
	{
		const FColor Background =
			Picture.GetPixel(static_cast<int32>(EyeRectangle.Right) - 2, static_cast<int32>(EyeRectangle.Top) + 1);
		const FVector2D Center = EyeRectangle.GetCenter();
		return IsInk(Picture.GetPixel(static_cast<int32>(Center.x), static_cast<int32>(Center.y)), Background);
	}

	/** How many frames the mouse rests on a row for its tooltip: half a second, longer than any delay of the library.
	 */
	constexpr int32 RestingFrameCount = 30;

	/** Returns the identifier of the entity that an entity is below, or zero for one at the root. */
	int64 GetParentId(const FEditor& Editor, int64 EntityId)
	{
		const WEntity* const Entity = Editor.GetScene().FindEntityById(EntityId);
		REQUIRE(Entity != nullptr);
		return Entity->GetParent() != nullptr ? Entity->GetParent()->GetId() : 0;
	}
}

TEST_SUITE("FOutlinerPanel eyes")
{
	TEST_CASE("Each row ends in an eye, which hides the entity in the viewport and shows it again")
	{
		FEditorUiTest Test;
		const int64 Wall = Test.Editor.GetScene().CreateEntity("Wall")->GetId();
		const int64 Roof = Test.Editor.GetScene().CreateEntity("Roof")->GetId();
		Test.DrawFrame();

		// The row ends where its eye begins, the eye is as high as the row, a square, and ends where the panel's
		// rows do, which the room below them reaches the end of.
		const FUiRectangle WallRow = Test.RequireItem(Row(Wall));
		const FUiRectangle WallEye = Test.RequireItem(Eye(Wall));
		CHECK(IsWithinAPixel(WallEye.Left, WallRow.Right));
		CHECK(IsWithinAPixel(WallEye.Right, Test.RequireItem("Outliner/Empty").Right));
		CHECK(IsWithinAPixel(WallEye.Top, WallRow.Top));
		CHECK(IsWithinAPixel(WallEye.Bottom, WallRow.Bottom));
		CHECK(WallEye.GetWidth() == WallEye.GetHeight());
		CHECK(WallEye.GetWidth() >= 8.0f);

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

	TEST_CASE("The eye of an entity that is hidden is struck through, and that of one that is not is open")
	{
		FEditorUiTest Test;
		WScene& Scene = Test.Editor.GetScene();
		WEntity* const House = Scene.CreateEntity("House");
		const int64 Door = Scene.CreateEntity("Door", House)->GetId();
		const int64 Tree = Scene.CreateEntity("Tree")->GetId();
		Test.DrawFrame();
		const FImage AllShown = ReadPictureWithoutMouse(Test);
		REQUIRE(HasPupil(AllShown, Test.RequireItem(Eye(House->GetId()))));
		REQUIRE(CountInkInCorner(AllShown, Test.RequireItem(Eye(House->GetId()))) == 0);

		Test.Click(Eye(House->GetId()));

		const FImage Picture = ReadPictureWithoutMouse(Test);
		CHECK(CountInkInCorner(Picture, Test.RequireItem(Eye(House->GetId()))) > 0);
		CHECK(HasPupil(Picture, Test.RequireItem(Eye(House->GetId()))));
		CHECK(CountInkInCorner(Picture, Test.RequireItem(Eye(Tree))) == 0);
		CHECK(HasPupil(Picture, Test.RequireItem(Eye(Tree))));
		// The door is left out with the house and is not hidden itself: its eye is its own, and open.
		CHECK(CountInkInCorner(Picture, Test.RequireItem(Eye(Door))) == 0);
		CHECK(HasPupil(Picture, Test.RequireItem(Eye(Door))));

		// Shown again, the house has the eye that it had.
		Test.Click(Eye(House->GetId()));
		const FImage ShownAgain = ReadPictureWithoutMouse(Test);
		CHECK(ReadPixels(ShownAgain, Test.RequireItem(Eye(House->GetId()))) ==
			ReadPixels(AllShown, Test.RequireItem(Eye(House->GetId()))));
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
		// The door is not hidden itself.
		CHECK(Test.Editor.GetHiddenEntities() == std::vector<int64>{House->GetId()});
		CHECK_FALSE(Test.Editor.IsHidden(Door));
	}

	TEST_CASE("Among what was searched for, the name of what is below a hidden entity is dimmed as in the tree")
	{
		FEditorUiTest Test;
		WScene& Scene = Test.Editor.GetScene();
		WEntity* const House = Scene.CreateEntity("House");
		const int64 Door = Scene.CreateEntity("Door", House)->GetId();
		const int64 Doorstep = Scene.CreateEntity("Doorstep")->GetId();
		Test.DrawFrame();
		Test.Click(Eye(House->GetId()));

		Test.Click("Outliner/Search");
		Test.Type("door");

		// The house, whose row would say why, is not listed.
		REQUIRE_FALSE(Test.HasItem(Row(House->GetId())));
		CHECK(CountLightPixelsOfName(Test, Door) == 0);
		CHECK(CountLightPixelsOfName(Test, Doorstep) > 0);
		// The eyes are those of the tree, each its entity's own. The door is not hidden itself, so its eye is open,
		// and a click on it hides the door too: showing the house would then no longer show the door.
		Test.Click(Eye(Door));
		CHECK(Test.Editor.GetHiddenEntities() == std::vector<int64>{House->GetId(), Door});
	}

	TEST_CASE("A name that is longer than its row ends where the eye begins, and so does the bar of a selected row")
	{
		FEditorUiTest Test;
		WScene& Scene = Test.Editor.GetScene();
		const int64 Short = Scene.CreateEntity("I")->GetId();
		const int64 Long = Scene.CreateEntity(std::string(200, 'W'))->GetId();
		Test.DrawFrame();

		// The long name reaches the eye: there are letters in the last pixels of its row, and none in the other's.
		const auto CountLettersBeforeEye = [&Test](const FImage& Picture, int64 EntityId)
		{
			FUiRectangle Last = Test.RequireItem(Row(EntityId));
			Last.Left = Last.Right - Last.GetHeight();
			int32 Count = 0;
			for (const FColor Pixel : ReadPixels(Picture, Last))
			{
				Count += Pixel.R > 150 ? 1 : 0;
			}
			return Count;
		};
		const FImage Picture = ReadPictureWithoutMouse(Test);
		REQUIRE(CountLettersBeforeEye(Picture, Long) > 0);
		REQUIRE(CountLettersBeforeEye(Picture, Short) == 0);

		// Its eye is drawn as the other's is, pixel for pixel: no letter lies under it.
		CHECK(ReadPixels(Picture, Test.RequireItem(Eye(Long))) == ReadPixels(Picture, Test.RequireItem(Eye(Short))));

		// Nor does the bar that is behind a row that is selected.
		Test.Click(Row(Long));
		REQUIRE(Test.Editor.GetSelection() == std::vector<int64>{Long});
		const FImage Selected = ReadPictureWithoutMouse(Test);
		CHECK(ReadPixels(Selected, Test.RequireItem(Eye(Long))) == ReadPixels(Selected, Test.RequireItem(Eye(Short))));
	}

	TEST_CASE("The eye of a row whose name has a line break is as high as the row, and all of it takes the mouse")
	{
		FEditorUiTest Test;
		WScene& Scene = Test.Editor.GetScene();
		const int64 Wall = Scene.CreateEntity("Wall")->GetId();
		const int64 Gate = Scene.CreateEntity("Gate\nNorth")->GetId();
		const int64 Crate = Scene.CreateEntity("Crate")->GetId();
		Test.DrawFrame();
		Test.Click(Row(Wall));
		REQUIRE(Test.Editor.GetSelection() == std::vector<int64>{Wall});

		// Two lines high, and its eye with it: a square that begins where the row ends.
		const FUiRectangle WallRow = Test.RequireItem(Row(Wall));
		const FUiRectangle GateRow = Test.RequireItem(Row(Gate));
		const FUiRectangle GateEye = Test.RequireItem(Eye(Gate));
		CHECK(GateRow.GetHeight() == doctest::Approx(WallRow.GetHeight() * 2.0f));
		CHECK(IsWithinAPixel(GateEye.Top, GateRow.Top));
		CHECK(IsWithinAPixel(GateEye.Bottom, GateRow.Bottom));
		CHECK(IsWithinAPixel(GateEye.Left, GateRow.Right));
		CHECK(IsWithinAPixel(GateEye.GetWidth(), GateEye.GetHeight()));

		// At the end of the row's second line, below where the eye of a row of one line would end: a click there hides
		// the gate and selects nothing else, and a row let go of there goes below the gate.
		const FVector2D LowOnEye(GateEye.GetCenter().x, static_cast<double>(GateRow.Bottom) - 3.0);
		Test.ClickAt(LowOnEye);
		CHECK(Test.Editor.GetHiddenEntities() == std::vector<int64>{Gate});
		CHECK(Test.Editor.GetSelection() == std::vector<int64>{Wall});
		Test.DragBetween(Test.RequireItem(Row(Crate)).GetCenter(), LowOnEye);
		CHECK(GetParentId(Test.Editor, Crate) == Gate);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The outliner does not scroll sideways, however long a name in it is")
	{
		FEditorUiTest Test;
		const int64 Long = Test.Editor.GetScene().CreateEntity(std::string(200, 'W'))->GetId();
		Test.DrawFrame();
		const FUiRectangle RowBefore = Test.RequireItem(Row(Long));
		const FUiRectangle EyeBefore = Test.RequireItem(Eye(Long));
		Test.MoveMouse(RowBefore.GetCenter());

		// A wheel that turns sideways, or a touchpad, either way; and the usual wheel with Shift held, which the
		// library turns sideways.
		for (const bool bWithShift : {false, true})
		{
			for (const double Turn : {-3.0, 3.0})
			{
				CAPTURE(bWithShift);
				CAPTURE(Turn);
				if (bWithShift)
				{
					Test.SetKeyDown(EKey::LeftShift, true);
				}
				Test.Input.HandleScroll(bWithShift ? FVector2D(0.0, Turn) : FVector2D(Turn, 0.0));
				Test.DrawFrames(3);
				if (bWithShift)
				{
					Test.SetKeyDown(EKey::LeftShift, false);
				}
				CHECK(Test.RequireItem(Row(Long)) == RowBefore);
				CHECK(Test.RequireItem(Eye(Long)) == EyeBefore);
			}
		}
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The outliner scrolls up and down as before, when it has more rows than it has room for")
	{
		FEditorUiTest Test;
		WScene& Scene = Test.Editor.GetScene();
		const int64 First = Scene.CreateEntity("First")->GetId();
		int64 Last = First;
		constexpr int32 FurtherRowCount = 60;
		for (int32 Index = 0; Index < FurtherRowCount; ++Index)
		{
			Last = Scene.CreateEntity("Thing")->GetId();
		}
		// The bar to scroll with comes a frame after the rows.
		Test.DrawFrames(3);
		const FUiRectangle FirstRow = Test.RequireItem(Row(First));
		REQUIRE_FALSE(Test.HasItem(Row(Last)));

		Test.MoveMouse(FirstRow.GetCenter());
		constexpr int32 MaxNotchCount = 100;
		for (int32 Notch = 0; Notch < MaxNotchCount && !Test.HasItem(Row(Last)); ++Notch)
		{
			Test.Input.HandleScroll(FVector2D(0.0, -1.0));
			Test.DrawFrame();
		}

		CHECK(Test.HasItem(Row(Last)));
		CHECK_FALSE(Test.HasItem(Row(First)));
		// The rows have gone up and not to the side.
		CHECK(Test.RequireItem(Row(Last)).Left == FirstRow.Left);
		CHECK(IsWithinAPixel(Test.RequireItem(Eye(Last)).Left, Test.RequireItem(Row(Last)).Right));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A name that its row cuts off is shown whole while the mouse rests on the row, and one that fits is not")
	{
		FEditorUiTest Test;
		WScene& Scene = Test.Editor.GetScene();
		const int64 Short = Scene.CreateEntity("Wall")->GetId();
		const int64 Long = Scene.CreateEntity(std::string(200, 'W'))->GetId();
		Test.DrawFrame();
		const std::string WholeOfShort = std::format("Outliner/{}/Whole", Short);
		const std::string WholeOfLong = std::format("Outliner/{}/Whole", Long);
		const FUiRectangle LongRow = Test.RequireItem(Row(Long));

		Test.MoveMouse(LongRow.GetCenter());
		Test.DrawFrames(RestingFrameCount);

		// In lines of its own, each longer than what the row shows of the name.
		REQUIRE(Test.HasItem(WholeOfLong));
		const FUiRectangle Whole = Test.RequireItem(WholeOfLong);
		CHECK(Whole.GetWidth() > LongRow.GetWidth());
		CHECK(Whole.GetHeight() > LongRow.GetHeight() * 2.0f);

		Test.MoveMouse(Test.RequireItem(Row(Short)).GetCenter());
		Test.DrawFrames(RestingFrameCount);
		CHECK_FALSE(Test.HasItem(WholeOfShort));
		CHECK_FALSE(Test.HasItem(WholeOfLong));

		// Not while the row is dragged, when what is dragged is named beside the mouse.
		Test.HoldDragBetween(LongRow.GetCenter(), LongRow.GetCenter() + FVector2D(20.0, 0.0));
		Test.DrawFrames(RestingFrameCount);
		CHECK_FALSE(Test.HasItem(WholeOfLong));
		Test.ReleaseMouseButton();
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A name is cut off from where its eye begins, and while a game plays only from where its row ends")
	{
		FEditorUiTest Test;
		const int64 Probe = Test.Editor.GetScene().CreateEntity("I")->GetId();
		const std::string Whole = std::format("Outliner/{}/Whole", Probe);
		Test.DrawFrame();
		Test.MoveMouse(Test.RequireItem(Row(Probe)).GetCenter());

		// Gives the entity a name of so many letters, and says whether it is shown whole once the mouse has rested.
		const auto IsShownWhole = [&Test, &Whole, Probe](std::size_t LetterCount)
		{
			Test.Editor.GetScene().FindEntityById(Probe)->SetName(std::string(LetterCount, 'I'));
			Test.DrawFrames(RestingFrameCount);
			return Test.HasItem(Whole);
		};

		// The shortest name that the row cuts off: a letter fits, and so many letters are wider than the panel.
		constexpr std::size_t LongLetterCount = 200;
		std::size_t FittingCount = 1;
		std::size_t CutCount = LongLetterCount;
		REQUIRE_FALSE(IsShownWhole(FittingCount));
		REQUIRE(IsShownWhole(CutCount));
		while (CutCount - FittingCount > 1)
		{
			const std::size_t MiddleCount = (FittingCount + CutCount) / 2;
			if (IsShownWhole(MiddleCount))
			{
				CutCount = MiddleCount;
			}
			else
			{
				FittingCount = MiddleCount;
			}
		}

		// That name ends less than a letter past where the eye begins. The line that shows it whole is as wide as the
		// name is: by itself the name would end before the eye, and less than two eyes before it. It is the room of
		// the arrow before a name, which is narrower than that, that takes it under the eye.
		REQUIRE(IsShownWhole(CutCount));
		const float NameWidth = Test.RequireItem(Whole).GetWidth();
		const float LetterWidth = NameWidth / static_cast<float>(CutCount);
		const FUiRectangle RowWithEye = Test.RequireItem(Row(Probe));
		const FUiRectangle ProbeEye = Test.RequireItem(Eye(Probe));
		CHECK(RowWithEye.Left + NameWidth < ProbeEye.Left);
		CHECK(RowWithEye.Left + NameWidth + ProbeEye.GetWidth() * 2.0f > ProbeEye.Left);
		REQUIRE(LetterWidth < ProbeEye.GetWidth());

		// The row of a game has no eye and the room of one more, which is more than a letter: there the name fits, and
		// one that is longer than the row is cut off as before.
		Test.Editor.StartPlay();
		Test.DrawFrames(3);
		Test.MoveMouse(Test.RequireItem(Row(Probe)).GetCenter());
		CHECK_FALSE(IsShownWhole(CutCount));
		CHECK(IsShownWhole(LongLetterCount));

		Test.Editor.StopPlay();
		Test.DrawFrames(3);
		Test.MoveMouse(Test.RequireItem(Row(Probe)).GetCenter());
		CHECK(IsShownWhole(CutCount));
		CHECK_FALSE(IsShownWhole(FittingCount));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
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

	TEST_CASE("A press in the frame in which the mouse comes onto an eye from its row is the eye's, and back the row's")
	{
		FEditorUiTest Test;
		const int64 Wall = Test.Editor.GetScene().CreateEntity("Wall")->GetId();
		Test.DrawFrame();
		const FVector2D OnName = Test.RequireItem(Row(Wall)).GetCenter();
		const FVector2D OnEye = Test.RequireItem(Eye(Wall)).GetCenter();

		// The mouse rests on the name, and goes onto the eye in the frame in which its button goes down.
		Test.MoveMouse(OnName);
		Test.DrawFrame();
		Test.Input.HandleMouseMove(OnEye);
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.ReleaseMouseButton();

		CHECK(Test.Editor.GetHiddenEntities() == std::vector<int64>{Wall});
		CHECK(Test.Editor.GetSelection().empty());

		// And from the eye onto the name.
		Test.Input.HandleMouseMove(OnName);
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.ReleaseMouseButton();

		CHECK(Test.Editor.GetSelection() == std::vector<int64>{Wall});
		CHECK(Test.Editor.GetHiddenEntities() == std::vector<int64>{Wall});
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A right click on a row that the mouse has only just come onto selects it before its menu opens")
	{
		FEditorUiTest Test;
		const int64 Crate = Test.Editor.GetScene().CreateEntity("Crate")->GetId();
		const int64 Wall = Test.Editor.GetScene().CreateEntity("Wall")->GetId();
		Test.DrawFrame();
		Test.Click(Row(Crate));
		REQUIRE(Test.Editor.GetSelection() == std::vector<int64>{Crate});

		// Onto the row of the wall, with the right button down in the same frame.
		Test.Input.HandleMouseMove(Test.RequireItem(Row(Wall)).GetCenter());
		Test.Input.HandleMouseButtonEvent(EMouseButton::Right, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.ReleaseMouseButton(EMouseButton::Right);

		// The menu is about what is selected, which is the row that it was opened on.
		CHECK(Test.Editor.GetSelection() == std::vector<int64>{Wall});
		REQUIRE(Test.HasItem("Outliner/Menu/Delete"));
		Test.Click("Outliner/Menu/Delete");
		CHECK(Test.Editor.GetScene().FindEntityById(Wall) == nullptr);
		CHECK(Test.Editor.GetScene().FindEntityById(Crate) != nullptr);
	}

	TEST_CASE("A right click on an eye is none on its row: nothing is selected or hidden, and no menu opens")
	{
		FEditorUiTest Test;
		const int64 Crate = Test.Editor.GetScene().CreateEntity("Crate")->GetId();
		const int64 Wall = Test.Editor.GetScene().CreateEntity("Wall")->GetId();
		Test.DrawFrame();
		Test.Click(Row(Crate));

		Test.Click(Eye(Wall), EMouseButton::Right);

		CHECK(Test.Editor.GetSelection() == std::vector<int64>{Crate});
		CHECK(Test.Editor.GetHiddenEntities().empty());
		CHECK_FALSE(Test.HasItem("Outliner/Menu/Delete"));
		CHECK_FALSE(Test.HasItem("Outliner/Menu/Create Entity"));
	}

	TEST_CASE("A row that is dragged and held over a closed row opens it, and can be let go of on what was below it")
	{
		FEditorUiTest Test;
		WScene& Scene = Test.Editor.GetScene();
		WEntity* const Group = Scene.CreateEntity("Group");
		const int64 Slot = Scene.CreateEntity("Slot", Group)->GetId();
		const int64 Crate = Scene.CreateEntity("Crate")->GetId();
		Test.DrawFrame();
		const FUiRectangle GroupRow = Test.RequireItem(Row(Group->GetId()));
		Test.ClickAt(FVector2D(GroupRow.Left + 8.0, GroupRow.GetCenter().y));
		REQUIRE_FALSE(Test.HasItem(Row(Slot)));

		Test.HoldDragBetween(
			Test.RequireItem(Row(Crate)).GetCenter(), Test.RequireItem(Row(Group->GetId())).GetCenter());
		// A second: longer than the library waits before it opens what something is held over.
		Test.DrawFrames(60);

		REQUIRE(Test.HasItem(Row(Slot)));
		Test.MoveMouse(Test.RequireItem(Row(Slot)).GetCenter());
		Test.DrawFrame();
		Test.ReleaseMouseButton();
		CHECK(GetParentId(Test.Editor, Crate) == Slot);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A row let go of on the eye of another goes below that one, as anywhere along its row")
	{
		FEditorUiTest Test;
		const int64 Group = Test.Editor.GetScene().CreateEntity("Group")->GetId();
		const int64 Crate = Test.Editor.GetScene().CreateEntity("Crate")->GetId();
		Test.DrawFrame();

		Test.Drag(Row(Crate), Eye(Group));

		CHECK(GetParentId(Test.Editor, Crate) == Group);
		// The drag was no click: neither eye did anything.
		CHECK(Test.Editor.GetHiddenEntities().empty());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A row let go of on the eye of a row below it goes below that one, and the eye takes no click")
	{
		FEditorUiTest Test;
		const int64 Crate = Test.Editor.GetScene().CreateEntity("Crate")->GetId();
		const int64 Group = Test.Editor.GetScene().CreateEntity("Group")->GetId();
		Test.DrawFrame();

		// The dragged row is laid out first and has let go of the mouse when the eye is laid out in the frame in which
		// the button comes up: the eye is under the mouse then.
		Test.Drag(Row(Crate), Eye(Group));

		CHECK(GetParentId(Test.Editor, Crate) == Group);
		CHECK(Test.Editor.GetHiddenEntities().empty());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A row let go of on its own eye, or on the eye of what is below it, stays where it is")
	{
		FEditorUiTest Test;
		WScene& Scene = Test.Editor.GetScene();
		WEntity* const Group = Scene.CreateEntity("Group");
		const int64 GroupId = Group->GetId();
		const int64 Slot = Scene.CreateEntity("Slot", Group)->GetId();
		const int64 Crate = Scene.CreateEntity("Crate")->GetId();
		Test.DrawFrame();
		const std::vector<std::string> Steps = Test.Editor.GetHistory().GetUndoStepNames();

		// To the library the eye is another item than its row, so the library does not refuse the row there, as it
		// refuses a row on itself: the editor does, and gives no command that would fail.
		Test.Drag(Row(Crate), Eye(Crate));
		CHECK(GetParentId(Test.Editor, Crate) == 0);

		// The eye of what is below the dragged row.
		Test.Drag(Row(GroupId), Eye(Slot));
		CHECK(GetParentId(Test.Editor, GroupId) == 0);
		CHECK(GetParentId(Test.Editor, Slot) == GroupId);

		CHECK(Test.Editor.GetHistory().GetUndoStepNames() == Steps);
		CHECK(Test.Editor.GetHiddenEntities().empty());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A click in the field that a name is typed into is the field's, and the typing goes on from there")
	{
		FEditorUiTest Test;
		const int64 Wall = Test.Editor.GetScene().CreateEntity("Wall")->GetId();
		// Selected without a click, so that the click below is not the second of a double click.
		Test.Editor.SetSelection({Wall});
		Test.DrawFrame();
		Test.PressKey(EKey::F2);
		REQUIRE(Test.HasItem("Outliner/Rename"));

		// Past the last letter, at the height of the row that the field lies on: the caret goes behind the name, which
		// is selected no longer, and the row below the field takes nothing of the click.
		const FUiRectangle Field = Test.RequireItem("Outliner/Rename");
		Test.ClickAt(FVector2D(static_cast<double>(Field.Right) - 3.0, Test.RequireItem(Row(Wall)).GetCenter().y));

		REQUIRE(Test.HasItem("Outliner/Rename"));
		Test.Type(" 2");
		Test.PressKey(EKey::Enter);
		CHECK_FALSE(Test.HasItem("Outliner/Rename"));
		CHECK(Test.Editor.GetScene().FindEntityById(Wall)->GetName() == "Wall 2");
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("An eye clicked while a hidden entity is deleted leaves that one hidden for the undo that brings it back")
	{
		FEditorUiTest Test;
		const int64 Wall = Test.Editor.GetScene().CreateEntity("Wall")->GetId();
		const int64 Roof = Test.Editor.GetScene().CreateEntity("Roof")->GetId();
		Test.DrawFrame();
		Test.Click(Eye(Wall));
		Test.Click(Row(Wall));
		Test.PressKey(EKey::Delete);
		REQUIRE(Test.Editor.GetScene().FindEntityById(Wall) == nullptr);

		Test.Click(Eye(Roof));
		CHECK(Test.Editor.GetHiddenEntities() == std::vector<int64>{Roof});
		Test.PressKey(EKey::Z, {EKey::LeftControl});

		REQUIRE(Test.Editor.GetScene().FindEntityById(Wall) != nullptr);
		CHECK(Test.Editor.GetHiddenEntities() == std::vector<int64>{Wall, Roof});
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("While a game plays the rows have no eyes, and once it stops, what was hidden is hidden still")
	{
		FEditorUiTest Test;
		const int64 Wall = Test.Editor.GetScene().CreateEntity("Wall")->GetId();
		Test.Editor.SetHiddenEntities({Wall});
		Test.DrawFrame();
		REQUIRE(Test.HasItem(Eye(Wall)));
		const float RowRightWithEye = Test.RequireItem(Row(Wall)).Right;

		Test.Editor.StartPlay();
		Test.DrawFrames(3);
		CHECK(Test.HasItem(Row(Wall)));
		CHECK_FALSE(Test.HasItem(Eye(Wall)));
		// Without an eye, the row has the room that the eye had: it ends where the panel's rows do, which the room
		// below them reaches the end of.
		const float RowRightWithoutEye = Test.RequireItem(Row(Wall)).Right;
		CHECK(RowRightWithoutEye > RowRightWithEye);
		CHECK(IsWithinAPixel(RowRightWithoutEye, Test.RequireItem("Outliner/Empty").Right));

		Test.Editor.StopPlay();
		Test.DrawFrames(3);
		CHECK(Test.HasItem(Eye(Wall)));
		CHECK(Test.Editor.IsHidden(Wall));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}
}
