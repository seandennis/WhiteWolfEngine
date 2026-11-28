#include "Assets/TestAssets.h"
#include "Editor.h"
#include "Logging/Log.h"
#include "Logging/LogVerbosity.h"
#include "Math/Color.h"
#include "Math/Vector.h"
#include "Rendering/Image.h"
#include "Rendering/RenderTarget.h"
#include "Rendering/TestRendering.h"
#include "Ui/TestEditorUi.h"
#include "Ui/UiRectangle.h"

#include <doctest/doctest.h>

#include <memory>
#include <string>

// The status bar is used here as a person uses it, through FEditorUi. Which message it shows is the newest warning or
// error that the log keeps (FMemoryLogSink::FindNewest, tested with the log). What a line says cannot be read off the
// surface, so the tests look at where the bar and its problem are, how wide the problem is, at its colours, and at
// where it has ink.

namespace
{
	/** How many frames the mouse rests on an item before its tooltip is shown. */
	constexpr int32 RestingFrameCount = 30;

	/**
	 * How far right of the last capital of a line that is cut short the last dot of its ellipsis is at least, in pixels
	 * at a scale of one: there are three dots, each as wide as a letter.
	 */
	constexpr int32 MinEllipsisReach = 10;

	/** Returns how many pixels of a part of a picture are of a colour that a test of pixels says. */
	template <typename PixelTestType>
	int32 CountPixels(const FImage& Picture, const FUiRectangle& Rectangle, PixelTestType IsWanted)
	{
		int32 Count = 0;
		for (int32 Y = static_cast<int32>(Rectangle.Top); Y < static_cast<int32>(Rectangle.Bottom); ++Y)
		{
			for (int32 X = static_cast<int32>(Rectangle.Left); X < static_cast<int32>(Rectangle.Right); ++X)
			{
				Count += IsWanted(Picture.GetPixel(X, Y)) ? 1 : 0;
			}
		}
		return Count;
	}

	// The colours that errors and warnings are written in, a red and a yellow, and what is as light as letters on the
	// dark ground of the bar.

	bool IsRed(FColor Pixel)
	{
		return Pixel.R > 200 && Pixel.G < 130 && Pixel.B < 130;
	}

	bool IsYellow(FColor Pixel)
	{
		return Pixel.R > 200 && Pixel.G > 160 && Pixel.B < 110;
	}

	bool IsInk(FColor Pixel)
	{
		return Pixel.R > 150;
	}

	/**
	 * Returns how many pixels of the bar's right edge have ink: those between where the bar's room for text ends and
	 * the bar itself does, which a problem that is cut short to the room leaves dark, and one that is not cut short
	 * runs into.
	 *
	 * @param Scale The scale of the user interface, which the room around the text grows with.
	 */
	int32 CountInkAtRightEdge(const FImage& Picture, const FUiRectangle& Bar, float Scale)
	{
		FUiRectangle Edge = Bar;
		Edge.Left = Bar.Right - 6.0f * Scale;
		Edge.Right = Bar.Right - 1.0f;
		return CountPixels(Picture, Edge, IsInk);
	}

	/** Returns the rightmost column of a part of a picture with ink in a row from Top to Bottom, or -1 if none has. */
	int32 FindRightmostInk(const FImage& Picture, const FUiRectangle& Area, int32 Top, int32 Bottom)
	{
		for (int32 X = static_cast<int32>(Area.Right) - 1; X >= static_cast<int32>(Area.Left); --X)
		{
			for (int32 Y = Top; Y < Bottom; ++Y)
			{
				if (IsInk(Picture.GetPixel(X, Y)))
				{
					return X;
				}
			}
		}
		return -1;
	}

	/**
	 * Logs a warning far too long for the bar: a word of one wide letter, which leaves no gap between letters for the
	 * edge of the bar to fall in.
	 */
	void LogLongProblem(FEditorUiTest& Test)
	{
		WW_LOG(LogEditor, Warning, "{}", std::string(400, 'M'));
		Test.DrawFrame();
	}

	/** Gives a command that fails, for which the editor logs a warning, and draws the frame after. */
	void FailCommand(FEditorUiTest& Test)
	{
		REQUIRE_FALSE(Test.Editor.ExecuteCommand("Entity.Delete", ParseTestJson(R"({"Entity": 99})")).HasSucceeded());
		Test.DrawFrame();
	}

	/** Returns how many pixels of the problem of the last frame are of a colour. */
	template <typename PixelTestType>
	int32 CountProblemPixels(const FEditorUiTest& Test, PixelTestType IsWanted)
	{
		return CountPixels(Test.ReadPicture(), Test.RequireItem("StatusBar/Problem"), IsWanted);
	}

	/** Returns true if the Output Log is the panel in front below the viewport, where the Content Browser was. */
	bool IsOutputLogInFront(const FEditorUiTest& Test)
	{
		return Test.HasItem("OutputLog/Search") && !Test.HasItem("ContentBrowser/Tiles");
	}
}

TEST_SUITE("FStatusBar")
{
	TEST_CASE("The status bar runs along the bottom of the window, as high as a button, and the panels end above it")
	{
		FEditorUiTest Test;

		const FUiRectangle Bar = Test.RequireItem("StatusBar");
		CHECK(Bar.Left == 0.0f);
		CHECK(Bar.Right == static_cast<float>(FEditorUiTest::DefaultWidth));
		CHECK(Bar.Bottom == static_cast<float>(FEditorUiTest::DefaultHeight));
		CHECK(Bar.GetHeight() == doctest::Approx(Test.RequireItem("Toolbar/Add").GetHeight()));
		CHECK(Test.RequireItem("Viewport").Bottom < Bar.Top);
		CHECK(Test.RequireItem("ContentBrowser/Tiles").Bottom <= Bar.Top);
		// Nothing has gone wrong, and the bar says nothing.
		CHECK_FALSE(Test.HasItem("StatusBar/Problem"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("At twice the scale the status bar is twice as high, and still below the panels")
	{
		FEditorUiTest Test;
		const FUiRectangle Before = Test.RequireItem("StatusBar");

		Test.Ui->SetScale(2.0f);
		Test.DrawFrames(3);

		// Letters are drawn anew for their size and not stretched, so twice is not exact to the pixel.
		const FUiRectangle After = Test.RequireItem("StatusBar");
		CHECK(After.GetHeight() == doctest::Approx(2.0f * Before.GetHeight()).epsilon(0.1));
		CHECK(After.Bottom == static_cast<float>(FEditorUiTest::DefaultHeight));
		CHECK(Test.RequireItem("ContentBrowser/Tiles").Bottom <= After.Top);
		CHECK(CountLoggedErrors(Test.Capture) == 0);
	}

	TEST_CASE("The newest warning or error is shown in its colour, and what is no problem is not shown")
	{
		FEditorUiTest Test;

		WW_LOG(LogEditor, Display, "Something happened");
		Test.DrawFrame();
		CHECK_FALSE(Test.HasItem("StatusBar/Problem"));

		// A command that fails is a warning, in yellow.
		FailCommand(Test);
		CHECK(Test.RequireItem("StatusBar/Problem").Top >= Test.RequireItem("StatusBar").Top);
		CHECK(CountProblemPixels(Test, IsYellow) > 0);
		CHECK(CountProblemPixels(Test, IsRed) == 0);
		const float WarningWidth = Test.RequireItem("StatusBar/Problem").GetWidth();

		// An error after it is the newest problem, in red, and what it says is shorter.
		WW_LOG(LogEditor, Error, "Something failed");
		Test.DrawFrame();
		CHECK(CountProblemPixels(Test, IsRed) > 0);
		CHECK(CountProblemPixels(Test, IsYellow) == 0);
		CHECK(Test.RequireItem("StatusBar/Problem").GetWidth() < WarningWidth);

		// Messages after it that are no problem leave it where it is.
		WW_LOG(LogEditor, Log, "Something else happened");
		WW_LOG(LogEditor, Display, "And something more");
		Test.DrawFrame();
		CHECK(CountProblemPixels(Test, IsRed) > 0);
	}

	TEST_CASE("A click on the problem shows the Output Log in front, and takes the problem off until a newer one")
	{
		FEditorUiTest Test;
		REQUIRE_FALSE(IsOutputLogInFront(Test));
		FailCommand(Test);

		Test.Click("StatusBar/Problem");

		CHECK(IsOutputLogInFront(Test));
		CHECK(Test.RequireItem("OutputLog/Search").Top > Test.RequireItem("Viewport").Bottom);
		CHECK_FALSE(Test.HasItem("StatusBar/Problem"));

		// What is logged after it and is no problem does not bring it back.
		WW_LOG(LogEditor, Display, "Something happened");
		Test.DrawFrames(2);
		CHECK_FALSE(Test.HasItem("StatusBar/Problem"));

		// The Output Log was asked once: the Content Browser comes in front again with a click on its tab.
		Test.Click("Tab/Content Browser");
		CHECK_FALSE(IsOutputLogInFront(Test));

		// A newer problem is shown.
		FailCommand(Test);
		CHECK(CountProblemPixels(Test, IsYellow) > 0);
	}

	TEST_CASE("A click on the problem opens the Output Log if it was closed")
	{
		FEditorUiTest Test;
		Test.Click("Menu/Window");
		Test.Click("Menu/Window/Output Log");
		REQUIRE_FALSE(Test.HasItem("Tab/Output Log"));
		FailCommand(Test);

		Test.Click("StatusBar/Problem");

		CHECK(Test.HasItem("Tab/Output Log"));
		CHECK(IsOutputLogInFront(Test));
		CHECK(Test.RequireItem("OutputLog/Search").Top > Test.RequireItem("Viewport").Bottom);
	}

	TEST_CASE("A click on the bar beside the problem does nothing")
	{
		FEditorUiTest Test;
		FailCommand(Test);
		const FUiRectangle Bar = Test.RequireItem("StatusBar");
		REQUIRE(Test.RequireItem("StatusBar/Problem").Right < Bar.Right - 100.0f);

		Test.ClickAt(FVector2D(Bar.Right - 50.0f, Bar.GetCenter().y));

		CHECK_FALSE(IsOutputLogInFront(Test));
		CHECK(Test.HasItem("StatusBar/Problem"));
	}

	TEST_CASE("Clearing the log takes the problem off the bar")
	{
		FEditorUiTest Test;
		FailCommand(Test);
		Test.Click("Tab/Output Log");
		REQUIRE(Test.HasItem("StatusBar/Problem"));

		Test.Click("OutputLog/Clear");

		CHECK_FALSE(Test.HasItem("StatusBar/Problem"));
	}

	TEST_CASE("A problem that does not fit keeps its beginning and ends in an ellipsis, and is whole in its tooltip")
	{
		FEditorUiTest Test;
		LogLongProblem(Test);

		const FUiRectangle Bar = Test.RequireItem("StatusBar");
		const FUiRectangle Problem = Test.RequireItem("StatusBar/Problem");
		const FImage Picture = Test.ReadPicture();
		CHECK(Problem.GetWidth() > Bar.GetWidth() * 0.9f);
		CHECK(CountPixels(Picture, Problem, IsYellow) > 0);
		CHECK(CountInkAtRightEdge(Picture, Bar, 1.0f) == 0);

		// The dots of an ellipsis have ink only near the line that the letters stand on: in the upper half of the line,
		// the last ink is the last capital, well left of the last dot.
		const int32 Top = static_cast<int32>(Problem.Top);
		const int32 Middle = static_cast<int32>(Problem.GetCenter().y);
		const int32 LastInk = FindRightmostInk(Picture, Problem, Top, static_cast<int32>(Problem.Bottom));
		const int32 LastInkAbove = FindRightmostInk(Picture, Problem, Top, Middle - 1);
		REQUIRE(LastInkAbove >= 0);
		CHECK(LastInk - LastInkAbove >= MinEllipsisReach);

		// The whole of it is several lines, in a tooltip.
		Test.MoveMouse(Problem.GetCenter());
		Test.DrawFrames(RestingFrameCount);
		CHECK(Test.RequireItem("StatusBar/Problem/Whole").GetHeight() > 3.0f * Problem.GetHeight());

		// What it begins with is what a problem that fits begins with, where the same letters are drawn the same.
		Test.MoveMouse(Test.RequireItem("Viewport").GetCenter());
		Test.Editor.ClearLog();
		WW_LOG(LogEditor, Warning, "{}", std::string(16, 'M'));
		Test.DrawFrame();
		FUiRectangle Beginning = Problem;
		Beginning.Right = Problem.Left + 100.0f;
		REQUIRE(Test.RequireItem("StatusBar/Problem").Right > Beginning.Right);
		const FImage Fitting = Test.ReadPicture();
		int32 DifferentPixelCount = 0;
		for (int32 Y = static_cast<int32>(Beginning.Top); Y < static_cast<int32>(Beginning.Bottom); ++Y)
		{
			for (int32 X = static_cast<int32>(Beginning.Left); X < static_cast<int32>(Beginning.Right); ++X)
			{
				DifferentPixelCount += Picture.GetPixel(X, Y) == Fitting.GetPixel(X, Y) ? 0 : 1;
			}
		}
		CHECK(DifferentPixelCount == 0);
	}

	TEST_CASE("A problem is cut short again for a narrower window, and at another size of the letters")
	{
		FEditorUiTest Test;
		LogLongProblem(Test);
		const std::unique_ptr<FRenderTarget> Narrower = CreateTestTarget(*Test.Device, 900, 720);
		const auto DrawNarrower = [&Test, &Narrower]()
		{
			std::string Error;
			for (int32 Frame = 0; Frame < 3; ++Frame)
			{
				REQUIRE(Test.Ui->Draw(*Narrower, Test.Input, FEditorUiTest::FrameSeconds, Error));
			}
			return ReadTestTarget(*Narrower);
		};
		// The problem is still there, as wide as the room nearly, and ends inside it.
		const auto CheckCutShort = [&Test](const FImage& Picture, float Scale)
		{
			const FUiRectangle Bar = Test.RequireItem("StatusBar");
			const FUiRectangle Problem = Test.RequireItem("StatusBar/Problem");
			CHECK(Bar.Right == 900.0f);
			CHECK(Problem.Right > Bar.Right - 0.1f * Bar.GetWidth());
			CHECK(CountPixels(Picture, Problem, IsYellow) > 0);
			CHECK(CountInkAtRightEdge(Picture, Bar, Scale) == 0);
		};

		// Less room, for letters of the same size.
		CheckCutShort(DrawNarrower(), 1.0f);

		// Larger letters in as much room: the sizes of the theme are whole pixels, and a tenth more leaves the room
		// around the text as it was.
		constexpr float SlightlyLarger = 1.1f;
		Test.Ui->SetScale(SlightlyLarger);
		CheckCutShort(DrawNarrower(), SlightlyLarger);

		// And both at once.
		Test.Ui->SetScale(2.0f);
		CheckCutShort(DrawNarrower(), 2.0f);
		CHECK(CountLoggedErrors(Test.Capture) == 0);
	}

	TEST_CASE("A problem is shown on a bar with room for a letter or two")
	{
		// So narrow that the bar has a few letters of room, and high enough for it to be on the surface below the
		// other bars.
		FEditorUiTest Test(48, 200);

		LogLongProblem(Test);

		const FUiRectangle Bar = Test.RequireItem("StatusBar");
		REQUIRE(Bar.Bottom == 200.0f);
		const FImage Picture = Test.ReadPicture();
		CHECK(CountPixels(Picture, Test.RequireItem("StatusBar/Problem"), IsYellow) > 0);
		CHECK(CountInkAtRightEdge(Picture, Bar, 1.0f) == 0);
		CHECK(CountLoggedErrors(Test.Capture) == 0);
	}

	TEST_CASE("On a surface too small for anything, a problem fails nothing")
	{
		FEditorUiTest Test(48, 32);

		LogLongProblem(Test);
		Test.DrawFrames(2);

		CHECK(CountLoggedErrors(Test.Capture) == 0);
	}

	TEST_CASE("A problem of several lines is shown on one, as the Output Log shows it")
	{
		FEditorUiTest Test;
		WW_LOG(LogEditor, Warning, "Three\nlines\r\nof text");
		Test.DrawFrame();
		const float SeveralLinesWidth = Test.RequireItem("StatusBar/Problem").GetWidth();
		Test.Editor.ClearLog();

		WW_LOG(LogEditor, Warning, "Three lines of text");
		Test.DrawFrame();

		CHECK(Test.RequireItem("StatusBar/Problem").GetWidth() == SeveralLinesWidth);
	}
}
