#include "Assets/TestAssets.h"
#include "Core/FileHelper.h"
#include "Editor.h"
#include "Input/Key.h"
#include "Object/Class.h"
#include "Play/PlayState.h"
#include "Rendering/CameraComponent.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scripts/ScriptBuild.h"
#include "Scripts/ScriptsState.h"
#include "Scripts/TestScriptBuilds.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "Ui/TestEditorUi.h"

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

// The Build menu, used as a person uses it: with the mouse, and with the keys of its entry. What is built is what a
// program that stands in for CMake leaves (FScriptBuildTest), which every test makes before its editor.

namespace
{
	/** A class of the game module that the stand-in leaves. */
	constexpr const char* BuiltClass = "WTestGameMover";

	/** Has the stand-in leave a game module of the engine's tests. */
	void PlanModule(const FScriptBuildTest& Build)
	{
		Build.SetSteps({"Build Copy " + FFileHelper::PathToUtf8(Build.StageModule("First"))});
	}

	/** Opens the project of a test in its editor, and lets the frames pass in which its scripts are taken up. */
	void OpenProject(FEditorUiTest& Test, const FScriptBuildTest& Build)
	{
		Build.OpenIn(Test.Editor);
		Test.DrawFrames(2);
		REQUIRE(Test.Editor.GetScriptBuild() == nullptr);
	}

	/** Clicks the entry that builds the scripts, in its menu, and closes the menu if the click did not. */
	void ClickBuildScripts(FEditorUiTest& Test)
	{
		Test.Click("Menu/Build");
		Test.Click("Menu/Build/Build Scripts");
		if (Test.HasItem("Menu/Build/Build Scripts"))
		{
			Test.PressKey(EKey::Escape);
		}
		REQUIRE_FALSE(Test.HasItem("Menu/Build/Build Scripts"));
	}

	void PressBuildKeys(FEditorUiTest& Test)
	{
		Test.PressKey(EKey::F11, {EKey::LeftControl, EKey::LeftAlt});
	}

	/** Draws frames, as the window does, until the build that runs has ended, which it has to within a minute. */
	void DrawUntilBuilt(FEditorUiTest& Test)
	{
		REQUIRE(Test.Editor.GetScriptBuild() != nullptr);
		const std::chrono::steady_clock::time_point End = std::chrono::steady_clock::now() + std::chrono::minutes(1);
		while (Test.Editor.GetScriptBuild()->IsRunning())
		{
			REQUIRE(std::chrono::steady_clock::now() < End);
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
			Test.DrawFrame();
		}
		INFO("Log: ", Test.Editor.GetScriptBuild()->GetLog());
		REQUIRE(Test.Editor.GetScriptBuild()->GetState() == EScriptBuildState::Succeeded);
	}

	/**
	 * Checks that a build was begun, that its module is loaded by the frames after it, and that nothing was warned of.
	 */
	void CheckBuildsAndLoads(FEditorUiTest& Test)
	{
		DrawUntilBuilt(Test);
		Test.DrawFrame();
		CHECK(WClass::FindByName(BuiltClass) != nullptr);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}
}

TEST_SUITE("FMainMenuBar Build menu")
{
	TEST_CASE("Ctrl+Alt+F11 builds the scripts, wherever the mouse is")
	{
		const FScriptBuildTest Build;
		FEditorUiTest Test;
		OpenProject(Test, Build);
		PlanModule(Build);

		SUBCASE("Over the outliner")
		{
			Test.MoveMouse(Test.RequireItem("Tab/Outliner").GetCenter());
		}
		SUBCASE("Over the picture of the viewport, which keeps Alt for itself")
		{
			Test.MoveMouse(Test.RequireItem("Viewport").GetCenter());
			Test.DrawFrames(3);
		}
		SUBCASE("Over the picture of the viewport, with the keyboard in it")
		{
			Test.Click("Viewport");
		}
		SUBCASE("While text is typed into a field, for which they are no text")
		{
			Test.Click("Outliner/Search");
			Test.Type("Door");
		}

		PressBuildKeys(Test);

		CheckBuildsAndLoads(Test);
	}

	TEST_CASE("Build Scripts begins a build, and what it made is loaded by the frames after it")
	{
		const FScriptBuildTest Build;
		FEditorUiTest Test;
		OpenProject(Test, Build);
		PlanModule(Build);
		REQUIRE(WClass::FindByName(BuiltClass) == nullptr);

		ClickBuildScripts(Test);

		CheckBuildsAndLoads(Test);
		CHECK_FALSE(Test.Editor.GetHistory().CanUndo());
	}

	TEST_CASE("Without a project, and in one without scripts, neither the entry nor its keys do anything")
	{
		const FScopedTempDirectory Directory;
		FEditorUiTest Test;
		SUBCASE("Without a project")
		{
			REQUIRE(Test.Editor.GetProject() == nullptr);
		}
		SUBCASE("Without scripts")
		{
			CreateTestProject(Test.Editor, Directory.GetPath());
			Test.DrawFrames(2);
		}

		ClickBuildScripts(Test);
		PressBuildKeys(Test);

		// A command that was given and refused would be a warning.
		CHECK(Test.Editor.GetScriptBuild() == nullptr);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("While the scripts are built, neither the entry nor its keys begin a build")
	{
		const FScriptBuildTest Build;
		FEditorUiTest Test;
		OpenProject(Test, Build);
		// Longer than the test takes: the editor ends the build when it goes.
		Build.SetSteps({"Configure Sleep 20000"});
		ClickBuildScripts(Test);
		REQUIRE(Test.Editor.GetScriptBuild() != nullptr);
		REQUIRE(Test.Editor.GetScriptBuild()->IsRunning());

		ClickBuildScripts(Test);
		PressBuildKeys(Test);

		REQUIRE(Test.Editor.GetScriptBuild()->IsRunning());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Scripts are built while a game plays, and loaded once it stops")
	{
		const FScriptBuildTest Build;
		FEditorUiTest Test;
		OpenProject(Test, Build);
		PlanModule(Build);
		Test.Editor.StartPlay();
		Test.DrawFrames(2);

		ClickBuildScripts(Test);

		DrawUntilBuilt(Test);
		Test.DrawFrames(2);
		CHECK(Test.Editor.GetPlayState() == EPlayState::Playing);
		CHECK(Test.Editor.AreScriptsWaiting());
		CHECK(WClass::FindByName(BuiltClass) == nullptr);

		Test.Click("Toolbar/Stop");
		Test.DrawFrame();
		CHECK(Test.Editor.GetPlayState() == EPlayState::Stopped);
		CHECK(WClass::FindByName(BuiltClass) != nullptr);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("While the viewport gives a game its keys, Ctrl+Alt+F11 is the game's, and builds once it is paused")
	{
		const FScriptBuildTest Build;
		FEditorUiTest Test;
		OpenProject(Test, Build);
		PlanModule(Build);
		WEntity* const Eye = Test.Editor.GetScene().CreateEntity("Eye");
		REQUIRE(Eye != nullptr);
		REQUIRE(Eye->AddComponent<WCameraComponent>() != nullptr);
		Test.Editor.StartPlay();
		Test.DrawFrames(2);
		Test.Click("Tab/Outliner");
		Test.Click("Viewport");

		PressBuildKeys(Test);
		CHECK(Test.Editor.GetScriptBuild() == nullptr);

		Test.Editor.PausePlay();
		Test.DrawFrames(2);
		PressBuildKeys(Test);
		DrawUntilBuilt(Test);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}
}
