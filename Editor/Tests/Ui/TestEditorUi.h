#pragma once

#include "CoreMinimal.h"

#include "Core/FileHelper.h"
#include "Core/Utf8.h"
#include "Editor.h"
#include "Input/InputEvent.h"
#include "Input/InputState.h"
#include "Input/Key.h"
#include "Input/MouseButton.h"
#include "Rendering/Image.h"
#include "Rendering/RenderDevice.h"
#include "Rendering/RenderTarget.h"
#include "Rendering/TestRendering.h"
#include "TestEditorGraphics.h"
#include "TestEditorObjects.h"
#include "TestSupport/ScopedLogCapture.h"
#include "Ui/EditorUi.h"
#include "Ui/UiRectangle.h"

#include <doctest/doctest.h>

#include <cstddef>
#include <filesystem>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/**
 * Gives an editor a new project, in a directory of the project's name below the given one, and returns the
 * project's content directory. Whatever the editor had in its scene is gone, as it is when a project is opened.
 */
inline std::filesystem::path CreateTestProject(
	FEditor& Editor, const std::filesystem::path& Directory, const std::string& Name = "Game")
{
	FJsonValue Arguments = FJsonValue::MakeObject();
	Arguments.SetMember("Directory", FFileHelper::PathToUtf8(Directory / Name));
	Arguments.SetMember("Name", Name);
	const FCommandResult Result = Editor.ExecuteCommand("Project.New", Arguments);
	INFO("Error: ", Result.GetError());
	REQUIRE(Result.HasSucceeded());
	return Directory / Name / "Content";
}

/**
 * An editor with its user interface, for one test: drawn onto a surface of the test's own, with rendering
 * validated, and driven by pressing keys and moving a mouse that exist only here.
 *
 * Every action is followed by the frames that the user interface needs to take it in, so a test reads like what a
 * person does: Click("Outliner/3"), then look at what is selected.
 */
class FEditorUiTest
{
public:
	/** The size of the surface, in pixels: that of a small window. */
	static constexpr int32 DefaultWidth = 1280;
	static constexpr int32 DefaultHeight = 720;

	/** The time from one frame to the next, in seconds. */
	static constexpr double FrameSeconds = 1.0 / 60.0;

	explicit FEditorUiTest(int32 Width = DefaultWidth, int32 Height = DefaultHeight)
	{
		// Opening the render device logged the name of the machine's graphics card, which is nothing a test of the
		// user interface is about, and would be a line of the Output Log in every picture. The capture keeps it.
		Editor.ClearLog();

		std::string Error;
		Ui = FEditorUi::Create(Editor, *Device, Error);
		INFO("Error: ", Error);
		REQUIRE(Ui != nullptr);
		Target = CreateTestTarget(*Device, Width, Height);
		DrawFrames(SettlingFrameCount);
	}

	FEditorUiTest(const FEditorUiTest&) = delete;
	FEditorUiTest& operator=(const FEditorUiTest&) = delete;

	/** Draws one frame with the input that was given since the last one, which the test expects to work. */
	void DrawFrame()
	{
		// As the editor's window does.
		Editor.Update();
		std::string Error;
		const bool bDrawn = Ui->Draw(*Target, Input, FrameSeconds, Error);
		INFO("Error: ", Error);
		REQUIRE(bDrawn);
		Input.BeginFrame();
	}

	void DrawFrames(int32 Count)
	{
		for (int32 Index = 0; Index < Count; ++Index)
		{
			DrawFrame();
		}
	}

	/** Returns the picture of the user interface as the last frame drew it. */
	FImage ReadPicture() const
	{
		return ReadTestTarget(*Target);
	}

	/** Returns where an item was drawn in the last frame; the test fails if it was not. */
	FUiRectangle RequireItem(std::string_view Name) const
	{
		const std::optional<FUiRectangle> Rectangle = Ui->FindItem(Name);
		INFO("Item: ", std::string(Name));
		REQUIRE(Rectangle.has_value());
		return *Rectangle;
	}

	bool HasItem(std::string_view Name) const
	{
		return Ui->FindItem(Name).has_value();
	}

	/** Moves the mouse to a place on the surface and lets the user interface see it there. */
	void MoveMouse(const FVector2D& Position)
	{
		Input.HandleMouseMove(Position);
		DrawFrame();
	}

	/** Clicks a mouse button at a place on the surface. */
	void ClickAt(const FVector2D& Position, EMouseButton Button = EMouseButton::Left)
	{
		MoveMouse(Position);
		Input.HandleMouseButtonEvent(Button, EInputEvent::Pressed);
		DrawFrame();
		Input.HandleMouseButtonEvent(Button, EInputEvent::Released);
		DrawFrames(SettlingFrameCount);
	}

	/** Clicks in the middle of the item with the given name, which has to be in sight. */
	void Click(std::string_view Name, EMouseButton Button = EMouseButton::Left)
	{
		ClickAt(RequireItem(Name).GetCenter(), Button);
	}

	/**
	 * Clicks twice with the left button in the middle of the item with the given name, quickly enough to be one double
	 * click. It first lets the time of a double click pass, so that the two clicks are not counted with clicks before
	 * them at the same place, which would make them a third and a fourth.
	 */
	void DoubleClick(std::string_view Name)
	{
		DrawFrames(DoubleClickPauseFrameCount);
		const FVector2D Center = RequireItem(Name).GetCenter();
		ClickAt(Center);
		ClickAt(Center);
	}

	/**
	 * Has the window lose the keyboard to another program for a frame and get it back, as when the user was in
	 * another program, which may have changed the files of the project.
	 */
	void ReturnFromAnotherProgram()
	{
		Input.HandleFocusLost();
		DrawFrame();
		Input.HandleFocusGained();
		DrawFrames(SettlingFrameCount);
	}

	/** Drags with the left mouse button from the middle of one item to the middle of another, and lets go there. */
	void Drag(std::string_view FromName, std::string_view ToName)
	{
		DragBetween(RequireItem(FromName).GetCenter(), RequireItem(ToName).GetCenter());
	}

	/** Drags with the left mouse button from the middle of an item by a distance in pixels, and lets go there. */
	void DragBy(std::string_view Name, const FVector2D& Distance)
	{
		const FVector2D From = RequireItem(Name).GetCenter();
		DragBetween(From, From + Distance);
	}

	/** Drags with the left mouse button from one place on the surface to another, and lets go there. */
	void DragBetween(const FVector2D& From, const FVector2D& To)
	{
		HoldDragBetween(From, To);
		ReleaseMouseButton();
	}

	/**
	 * Drags with the left mouse button from one place on the surface to another, and holds the button down there: what
	 * is dragged is still held, for the test to look at, to press keys or to move the mouse on, until it lets go.
	 */
	void HoldDragBetween(const FVector2D& From, const FVector2D& To)
	{
		MoveMouse(From);
		Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
		DrawFrame();

		// The mouse crosses the distance over several frames, as a hand does: a drag begins once it has moved
		// some way with the button down, and what it is over has to see it arrive.
		for (int32 Step = 1; Step <= DragStepCount; ++Step)
		{
			MoveMouse(From + (To - From) * (static_cast<double>(Step) / DragStepCount));
		}
		DrawFrame();
	}

	/** Lets go of a mouse button that is held down, where the mouse is. */
	void ReleaseMouseButton(EMouseButton Button = EMouseButton::Left)
	{
		Input.HandleMouseButtonEvent(Button, EInputEvent::Released);
		DrawFrames(SettlingFrameCount);
	}

	/** Presses and releases a key while the given other keys, such as Ctrl, are held down. */
	void PressKey(EKey Key, std::initializer_list<EKey> HeldKeys = {})
	{
		for (const EKey HeldKey : HeldKeys)
		{
			Input.HandleKeyEvent(HeldKey, EInputEvent::Pressed);
		}
		DrawFrame();
		Input.HandleKeyEvent(Key, EInputEvent::Pressed);
		DrawFrame();
		Input.HandleKeyEvent(Key, EInputEvent::Released);
		DrawFrame();
		for (const EKey HeldKey : HeldKeys)
		{
			Input.HandleKeyEvent(HeldKey, EInputEvent::Released);
		}
		DrawFrames(SettlingFrameCount);
	}

	/**
	 * Drops files on the middle of the item with the given name, as a drag from another program ends there: in one
	 * frame the window is told where the mouse is and then what was dropped, which is the frame that is drawn. What the
	 * files lead to in the frames after, the test draws itself.
	 */
	void DropFiles(std::string_view Name, const std::vector<std::filesystem::path>& Files)
	{
		std::vector<std::string> Paths;
		for (const std::filesystem::path& File : Files)
		{
			Paths.push_back(FFileHelper::PathToUtf8(File));
		}
		Input.HandleMouseMove(RequireItem(Name).GetCenter());
		Input.HandleFilesDropped(Paths);
		DrawFrame();
	}

	/** Holds a key down, or lets it go, from the next frame on. */
	void SetKeyDown(EKey Key, bool bIsDown)
	{
		Input.HandleKeyEvent(Key, bIsDown ? EInputEvent::Pressed : EInputEvent::Released);
		DrawFrame();
	}

	/**
	 * Types text, as a keyboard does: characters, not keys. The text is UTF-8, in any letters, as the paths of the
	 * machine that runs the tests may be; the test fails for text that is not.
	 */
	void Type(std::string_view Text)
	{
		for (std::size_t Index = 0; Index < Text.size();)
		{
			const std::optional<char32_t> Character = FUtf8::ReadCharacter(Text, Index);
			REQUIRE(Character.has_value());
			Input.HandleTypedCharacter(*Character);
		}
		DrawFrames(SettlingFrameCount);
	}

private:
	/**
	 * How many frames are drawn after something was done, so that what it caused is laid out and drawn: a window
	 * that opens is measured in one frame and placed in the next.
	 */
	static constexpr int32 SettlingFrameCount = 3;

	/** In how many steps a dragged mouse crosses the distance. */
	static constexpr int32 DragStepCount = 5;

	/** How many frames are longer than the time within which two clicks are one double click: a third of a second. */
	static constexpr int32 DoubleClickPauseFrameCount = 20;

	// Declared in the order they are created, and destroyed in the opposite one: the user interface before the
	// editor, whose render device it uses.

	FScopedEditorTest EditorTest;

public:
	FScopedLogCapture Capture;
	FEditor Editor;

	/** The editor's render device, opened with validation: the one render device there can be. */
	FRenderDevice* Device = &OpenValidatedGraphics(Editor);

	std::unique_ptr<FEditorUi> Ui;
	std::unique_ptr<FRenderTarget> Target;
	FInputState Input;
};

/**
 * Drags the tab of the outliner onto the row of tabs of the Details panel and lets go of it there, after which the two
 * panels share a place, with the outliner in front.
 */
inline void DockOutlinerWithDetails(FEditorUiTest& Test)
{
	Test.HoldDragBetween(Test.RequireItem("Tab/Outliner").GetCenter(), Test.RequireItem("Tab/Details").GetCenter());
	// The Details panel may have taken the room that the outliner left: its tab is aimed at where it is now.
	Test.MoveMouse(Test.RequireItem("Tab/Details").GetCenter());
	Test.DrawFrames(2);
	Test.ReleaseMouseButton();
	Test.DrawFrames(3);

	const FUiRectangle OutlinerTab = Test.RequireItem("Tab/Outliner");
	const FUiRectangle DetailsTab = Test.RequireItem("Tab/Details");
	REQUIRE(OutlinerTab.Top == DetailsTab.Top);
	REQUIRE(OutlinerTab.Left >= DetailsTab.Right);
	REQUIRE(Test.HasItem("Outliner/Search"));
}
