#include "Assets/TestAssets.h"
#include "Editor.h"
#include "Input/Key.h"
#include "Logging/LogMessage.h"
#include "Logging/LogVerbosity.h"
#include "Play/PlayState.h"
#include "Scripts/ScriptsState.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "TestSupport/TestDirectoryListing.h"
#include "Ui/TestEditorUi.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <ostream>
#include <string>
#include <vector>

// Making a script is tested as a person does it: with the entry of the Tools menu, and by typing into the window that
// it opens. What is in the files is tested with Script.Create, which the window gives.

namespace
{
	/** Chooses New Script... in the Tools menu, and closes the menu if the click did not. */
	void ClickNewScript(FEditorUiTest& Test)
	{
		Test.Click("Menu/Tools");
		Test.Click("Menu/Tools/New Script...");
		if (Test.HasItem("Menu/Tools/New Script..."))
		{
			Test.PressKey(EKey::Escape);
		}
		REQUIRE_FALSE(Test.HasItem("Menu/Tools/New Script..."));
	}

	/** Opens the window, which a test with a project expects to open. */
	void OpenNewScriptWindow(FEditorUiTest& Test)
	{
		ClickNewScript(Test);
		REQUIRE(Test.HasItem("NewScript/Name"));
	}

	/**
	 * Returns the names of the files of the scripts of the project that CreateTestProject made, whose directory for
	 * them is made with the first.
	 */
	std::vector<std::string> ListScripts(const FScopedTempDirectory& Directory)
	{
		const std::filesystem::path Source = Directory.GetPath() / "Game" / "Source";
		return std::filesystem::exists(Source) ? ListTestDirectory(Source) : std::vector<std::string>();
	}
}

TEST_SUITE("FNewScriptDialog")
{
	TEST_CASE("New Script cannot be chosen without a project")
	{
		FEditorUiTest Test;

		ClickNewScript(Test);

		CHECK_FALSE(Test.HasItem("NewScript/Name"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The name that is typed is given to a new script of the project, by Create and by Enter")
	{
		const FScopedTempDirectory Directory;
		FEditorUiTest Test;
		CreateTestProject(Test.Editor, Directory.GetPath());
		REQUIRE_FALSE(Test.Editor.GetScriptsState().bHasSources);

		OpenNewScriptWindow(Test);
		// The field has the keyboard, and nothing is made until the user says so.
		Test.Type("Mover");
		CHECK(ListScripts(Directory).empty());
		SUBCASE("Create")
		{
			Test.Click("NewScript/Create");
		}
		SUBCASE("Enter")
		{
			Test.PressKey(EKey::Enter);
		}

		CHECK_FALSE(Test.HasItem("NewScript/Name"));
		CHECK(ListScripts(Directory) == std::vector<std::string>{"Mover.cpp", "Mover.h"});
		// The project has scripts from now on, and making one is no step of the history.
		CHECK(Test.Editor.GetScriptsState().bHasSources);
		CHECK_FALSE(Test.Editor.GetHistory().CanUndo());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A name that cannot be used is refused in the window, which stays open for another")
	{
		const FScopedTempDirectory Directory;
		FEditorUiTest Test;
		CreateTestProject(Test.Editor, Directory.GetPath());
		OpenNewScriptWindow(Test);
		const float ButtonTop = Test.RequireItem("NewScript/Create").Top;
		Test.Type("Fast Mover");
		CHECK_FALSE(Test.HasItem("NewScript/Error"));

		Test.Click("NewScript/Create");

		// The sentence is between the field and the buttons, which move down for it.
		REQUIRE(Test.HasItem("NewScript/Name"));
		CHECK(Test.HasItem("NewScript/Error"));
		CHECK(Test.RequireItem("NewScript/Create").Top > ButtonTop);
		CHECK(ListScripts(Directory).empty());
		// It is that of the command, which is logged as well: the surface cannot be asked for its words.
		CHECK(CountLoggedProblems(Test.Capture) == 1);
		const std::vector<FLogMessage> Messages = Test.Capture.GetMessages();
		CHECK(std::ranges::any_of(Messages,
			[](const FLogMessage& Message)
			{
				return Message.Verbosity == ELogVerbosity::Warning &&
					Message.Text.find("\"Fast Mover\" is not a name for a script, which is at most ") !=
					std::string::npos;
			}));

		// Another name does, and the window begins anew when it is opened again.
		Test.Click("NewScript/Name");
		Test.PressKey(EKey::A, {EKey::LeftControl});
		Test.Type("Mover");
		Test.PressKey(EKey::Enter);
		CHECK_FALSE(Test.HasItem("NewScript/Name"));
		CHECK(ListScripts(Directory) == std::vector<std::string>{"Mover.cpp", "Mover.h"});
		OpenNewScriptWindow(Test);
		CHECK_FALSE(Test.HasItem("NewScript/Error"));
		CHECK(Test.RequireItem("NewScript/Create").Top == ButtonTop);
	}

	TEST_CASE("Nothing is made of an empty name")
	{
		const FScopedTempDirectory Directory;
		FEditorUiTest Test;
		CreateTestProject(Test.Editor, Directory.GetPath());
		OpenNewScriptWindow(Test);

		SUBCASE("Create")
		{
			Test.Click("NewScript/Create");
		}
		SUBCASE("Enter")
		{
			Test.PressKey(EKey::Enter);
		}

		CHECK(Test.HasItem("NewScript/Name"));
		CHECK(ListScripts(Directory).empty());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Escape and Cancel close the window and make nothing, and what was typed is gone when it is opened again")
	{
		const FScopedTempDirectory Directory;
		FEditorUiTest Test;
		CreateTestProject(Test.Editor, Directory.GetPath());
		OpenNewScriptWindow(Test);
		Test.Type("Mover");

		SUBCASE("Escape")
		{
			// One press gives up what was typed and the window with it.
			Test.PressKey(EKey::Escape);
		}
		SUBCASE("Cancel")
		{
			Test.Click("NewScript/Cancel");
		}

		CHECK_FALSE(Test.HasItem("NewScript/Name"));
		CHECK(ListScripts(Directory).empty());
		OpenNewScriptWindow(Test);
		Test.PressKey(EKey::Enter);
		CHECK(Test.HasItem("NewScript/Name"));
		CHECK(ListScripts(Directory).empty());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A script is made while a game plays, which goes on")
	{
		const FScopedTempDirectory Directory;
		FEditorUiTest Test;
		CreateTestProject(Test.Editor, Directory.GetPath());
		Test.Editor.StartPlay();
		Test.DrawFrames(2);

		OpenNewScriptWindow(Test);
		Test.Type("Mover");
		Test.PressKey(EKey::Enter);

		CHECK(ListScripts(Directory) == std::vector<std::string>{"Mover.cpp", "Mover.h"});
		CHECK(Test.Editor.GetPlayState() == EPlayState::Playing);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}
}
