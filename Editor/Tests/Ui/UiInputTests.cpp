#include "Commands/CommandResult.h"
#include "Editor.h"
#include "Input/InputEvent.h"
#include "Input/Key.h"
#include "Input/MouseButton.h"
#include "Math/Vector.h"
#include "Scene/Scene.h"
#include "TestEditorObjects.h"
#include "Ui/TestEditorUi.h"
#include "Ui/UiRectangle.h"
#include "Viewport/ViewportCamera.h"

#include <doctest/doctest.h>

// FUiInput, through FEditorUi: what Dear ImGui is told of the keyboard, also of a frame that was not drawn.

TEST_SUITE("FUiInput")
{
	TEST_CASE("A key that comes up in a frame that is not drawn is up in the next frame that is")
	{
		FEditorUiTest Test;
		Test.MoveMouse(Test.RequireItem("Viewport").GetCenter());
		Test.Input.HandleKeyEvent(EKey::W, EInputEvent::Pressed);
		Test.DrawFrame();

		// W comes up in a frame that the window does not draw, as while it is minimised: the frame ends without the
		// user interface having been told.
		Test.Input.HandleKeyEvent(EKey::W, EInputEvent::Released);
		Test.Input.BeginFrame();
		Test.DrawFrame();

		// The right button on the viewport flies the camera, forward while W is down: it goes nowhere.
		const FVector Before = Test.Editor.GetViewportCamera().Location;
		Test.Input.HandleMouseButtonEvent(EMouseButton::Right, EInputEvent::Pressed);
		Test.DrawFrames(10);
		Test.Input.HandleMouseButtonEvent(EMouseButton::Right, EInputEvent::Released);
		Test.DrawFrame();

		CHECK(Test.Editor.GetViewportCamera().Location == Before);
	}

	TEST_CASE("Ctrl and a key that change within one frame are a shortcut, as they came")
	{
		FEditorUiTest Test;
		REQUIRE(Test.Editor.ExecuteCommand("Entity.Create", ParseTestJson(R"({"Name": "Player"})")).HasSucceeded());
		Test.DrawFrames(2);

		SUBCASE("Ctrl and Z go down in one frame, as a slow frame gets them")
		{
			Test.Input.HandleKeyEvent(EKey::LeftControl, EInputEvent::Pressed);
			Test.Input.HandleKeyEvent(EKey::Z, EInputEvent::Pressed);
			Test.DrawFrame();
			Test.Input.HandleKeyEvent(EKey::Z, EInputEvent::Released);
			Test.Input.HandleKeyEvent(EKey::LeftControl, EInputEvent::Released);
		}
		SUBCASE("Ctrl is held from before, and Z goes down and up and Ctrl up in one frame")
		{
			Test.Input.HandleKeyEvent(EKey::LeftControl, EInputEvent::Pressed);
			Test.DrawFrame();
			Test.Input.HandleKeyEvent(EKey::Z, EInputEvent::Pressed);
			Test.Input.HandleKeyEvent(EKey::Z, EInputEvent::Released);
			Test.Input.HandleKeyEvent(EKey::LeftControl, EInputEvent::Released);
		}
		Test.DrawFrames(3);

		CHECK(Test.Editor.GetScene().FindEntityByName("Player") == nullptr);
	}
}
