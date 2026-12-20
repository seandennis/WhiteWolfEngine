#include "Assets/TestAssets.h"
#include "Commands/CommandResult.h"
#include "Core/FileHelper.h"
#include "Editor.h"
#include "Input/Key.h"
#include "Json/JsonValue.h"
#include "Math/Color.h"
#include "Plugins/PluginManager.h"
#include "Project/Project.h"
#include "Rendering/Image.h"
#include "TestEditorObjects.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "TestSupport/ScopedTestPlugins.h"
#include "Ui/Panels/TestContentBrowser.h"
#include "Ui/TestEditorUi.h"
#include "Ui/UiRectangle.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <format>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

// The window that enables and disables the plugins of a project, tested as a person uses it: opened from the Edit
// menu, with the plugins of the tests, whose boxes are ticked and unticked with the mouse.

namespace
{
	/** What the editor logs when Plugin.Disable refuses TestPluginBase while TestPluginDependent is enabled. */
	constexpr std::string_view RefusedDisable =
		"Command Plugin.Disable failed: TestPluginBase cannot be disabled while TestPluginDependent, which depends on "
		"it, is enabled. Disable it first.";

	/** How what the editor logs begins when Plugin.Enable refuses the plugin Close, whose library cannot be loaded. */
	constexpr std::string_view RefusedEnable = "Command Plugin.Enable failed: The plugins of the project were not "
											   "changed: the plugin Close cannot be activated: cannot load the library";

	/**
	 * How many pixels of the sentence of a refused command at least are in the red of errors. Its letters have more
	 * than a thousand such pixels; a sentence in another colour has none, but for a few where colours blend.
	 */
	constexpr int32 MinErrorPixelCount = 200;

	/** Returns how many pixels of a part of a picture are in the red that errors are written in. */
	int32 CountErrorPixels(const FImage& Picture, const FUiRectangle& Rectangle)
	{
		int32 Count = 0;
		for (int32 Y = static_cast<int32>(Rectangle.Top); Y < static_cast<int32>(Rectangle.Bottom); ++Y)
		{
			for (int32 X = static_cast<int32>(Rectangle.Left); X < static_cast<int32>(Rectangle.Right); ++X)
			{
				const FColor Pixel = Picture.GetPixel(X, Y);
				Count += Pixel.R > 200 && Pixel.G < 130 && Pixel.B < 130 ? 1 : 0;
			}
		}
		return Count;
	}

	/** Opens the Plugins window from the Edit menu, which the test expects to open. */
	void OpenPluginsWindow(FEditorUiTest& Test)
	{
		Test.Click("Menu/Edit");
		Test.Click("Menu/Edit/Plugins...");
		REQUIRE(Test.HasItem("Plugins/Close"));
	}

	/** Returns the plugins that the editor's project enables, as the project in memory has them. */
	std::vector<std::string> GetProjectPlugins(const FEditorUiTest& Test)
	{
		const FProject* const Project = Test.Editor.GetProject();
		REQUIRE(Project != nullptr);
		return Project->GetPlugins();
	}

	/** Returns the plugins that the editor's project file says that the project enables, as the file is now. */
	std::vector<std::string> ReadProjectFilePlugins(const FEditorUiTest& Test)
	{
		const FProject* const Project = Test.Editor.GetProject();
		REQUIRE(Project != nullptr);
		std::string Error;
		const std::optional<FProject> Written = FProject::Open(Project->GetFile(), Error);
		REQUIRE_MESSAGE(Written.has_value(), Error);
		return Written->GetPlugins();
	}

	/** Makes a project in a directory that enables the given plugins, and has the editor open it with Project.Open. */
	void OpenProjectWithPlugins(
		FEditorUiTest& Test, const std::filesystem::path& Directory, const std::vector<std::string>& Plugins)
	{
		std::string Error;
		std::optional<FProject> Project = FProject::Create(Directory / "Game", "Game", Error);
		REQUIRE_MESSAGE(Project.has_value(), Error);
		Project->SetPlugins(Plugins);
		REQUIRE_MESSAGE(Project->Save(Error), Error);
		FJsonValue Arguments = FJsonValue::MakeObject();
		Arguments.SetMember("Path", FFileHelper::PathToUtf8(Project->GetFile()));
		REQUIRE(Test.Editor.ExecuteCommand("Project.Open", Arguments).HasSucceeded());
	}

	/** Enables a plugin for the editor's project with Plugin.Enable, which the test expects to succeed. */
	void EnablePlugin(FEditorUiTest& Test, std::string_view Name)
	{
		FJsonValue Arguments = FJsonValue::MakeObject();
		Arguments.SetMember("Name", std::string(Name));
		const FCommandResult Result = Test.Editor.ExecuteCommand("Plugin.Enable", Arguments);
		REQUIRE_MESSAGE(Result.HasSucceeded(), Result.GetError());
	}
}

TEST_SUITE("FPluginsDialog")
{
	TEST_CASE("The Plugins entry of the Edit menu opens a window with a box for every plugin of the build")
	{
		const FScopedTempDirectory Directory;
		const FScopedTestPlugins Plugins;
		FEditorUiTest Test;
		CreateTestProject(Test.Editor, Directory.GetPath());

		OpenPluginsWindow(Test);

		// A row for each plugin, in the order of their names.
		CHECK(Test.RequireItem("Plugins/Box/TestPluginBase").Top <
			Test.RequireItem("Plugins/Box/TestPluginDependent").Top);
		// A new project enables no plugin, so it lacks none, and nothing has been refused.
		CHECK_FALSE(Test.HasItem("Plugins/Missing/TestPluginBase"));
		CHECK_FALSE(Test.HasItem("Plugins/None"));
		CHECK_FALSE(Test.HasItem("Plugins/Error"));
		// Opening the window changes nothing.
		CHECK(GetProjectPlugins(Test).empty());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A row says the plugin's version and description, and the plugins that it depends on if it has any")
	{
		const FScopedTempDirectory Directory;
		const FScopedTestPlugins Plugins;
		FEditorUiTest Test;
		CreateTestProject(Test.Editor, Directory.GetPath());

		OpenPluginsWindow(Test);

		for (const std::string_view Name : {"TestPluginBase", "TestPluginDependent"})
		{
			INFO("Plugin: ", Name);
			const FUiRectangle Box = Test.RequireItem(std::format("Plugins/Box/{}", Name));
			// The version is on the line of the box, after it; the description is below it.
			const FUiRectangle Version = Test.RequireItem(std::format("Plugins/Version/{}", Name));
			CHECK(Version.Left > Box.Right);
			CHECK(Version.Top < Box.Bottom);
			CHECK(Version.Bottom > Box.Top);
			CHECK(Test.RequireItem(std::format("Plugins/Description/{}", Name)).Top >= Box.Bottom);
		}
		// Only the dependent plugin depends on another, and says so below its description.
		CHECK_FALSE(Test.HasItem("Plugins/Dependencies/TestPluginBase"));
		CHECK(Test.RequireItem("Plugins/Dependencies/TestPluginDependent").Top >=
			Test.RequireItem("Plugins/Description/TestPluginDependent").Bottom);
		// Each row is above the next.
		CHECK(Test.RequireItem("Plugins/Description/TestPluginBase").Bottom <=
			Test.RequireItem("Plugins/Box/TestPluginDependent").Top);
	}

	TEST_CASE("Ticking the dependent plugin enables it with its dependency, and unticking it disables it alone")
	{
		const FScopedTempDirectory Directory;
		const FScopedTestPlugins Plugins;
		FEditorUiTest Test;
		CreateTestProject(Test.Editor, Directory.GetPath());
		OpenPluginsWindow(Test);

		Test.Click("Plugins/Box/TestPluginDependent");

		const std::vector<std::string> Both{"TestPluginBase", "TestPluginDependent"};
		CHECK(GetProjectPlugins(Test) == Both);
		CHECK(ReadProjectFilePlugins(Test) == Both);
		CHECK(FPluginManager::IsActive("TestPluginBase"));
		CHECK(FPluginManager::IsActive("TestPluginDependent"));
		// The window stays open for more, and has nothing to say.
		CHECK(Test.HasItem("Plugins/Close"));
		CHECK_FALSE(Test.HasItem("Plugins/Error"));

		// Its box is ticked now, so a click unticks it; what it depended on stays enabled.
		Test.Click("Plugins/Box/TestPluginDependent");

		const std::vector<std::string> Base{"TestPluginBase"};
		CHECK(GetProjectPlugins(Test) == Base);
		CHECK(ReadProjectFilePlugins(Test) == Base);
		CHECK(FPluginManager::IsActive("TestPluginBase"));
		CHECK_FALSE(FPluginManager::IsActive("TestPluginDependent"));
		// Enabling a plugin is a setting of the project, not a step of the history.
		CHECK_FALSE(Test.Editor.GetHistory().CanUndo());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Unticking a plugin that an enabled plugin depends on leaves it ticked and shows the command's sentence")
	{
		const FScopedTempDirectory Directory;
		const FScopedTestPlugins Plugins;
		FEditorUiTest Test;
		CreateTestProject(Test.Editor, Directory.GetPath());
		EnablePlugin(Test, "TestPluginDependent");
		OpenPluginsWindow(Test);

		Test.Click("Plugins/Box/TestPluginBase");

		const std::vector<std::string> Both{"TestPluginBase", "TestPluginDependent"};
		CHECK(GetProjectPlugins(Test) == Both);
		CHECK(ReadProjectFilePlugins(Test) == Both);
		CHECK(FPluginManager::IsActive("TestPluginBase"));
		CHECK(CountMessagesBeginningWith(Test.Capture, "LogEditor", RefusedDisable) == 1);
		// What a sentence says cannot be read off the surface. The command's is long enough to be broken into two
		// lines, which are higher than a box, where a line is lower, and is written in the colour of errors, below the
		// rows, of which the dependent plugin's is the last and ends in the plugins that it depends on, and above
		// Close.
		const FUiRectangle Sentence = Test.RequireItem("Plugins/Error");
		CHECK(Sentence.GetHeight() > Test.RequireItem("Plugins/Box/TestPluginBase").GetHeight());
		CHECK(Sentence.Top >= Test.RequireItem("Plugins/Dependencies/TestPluginDependent").Bottom);
		CHECK(Sentence.Bottom <= Test.RequireItem("Plugins/Close").Top);
		CHECK(CountErrorPixels(Test.ReadPicture(), Sentence) > MinErrorPixelCount);

		// The box shows what the project enables, not the click: it is still ticked, so a second click asks to
		// disable the plugin again, and is refused again.
		Test.Click("Plugins/Box/TestPluginBase");
		CHECK(CountMessagesBeginningWith(Test.Capture, "LogEditor", RefusedDisable) == 2);
		CHECK(GetProjectPlugins(Test) == Both);

		// A change that is made takes the sentence away.
		Test.Click("Plugins/Box/TestPluginDependent");
		CHECK(GetProjectPlugins(Test) == std::vector<std::string>{"TestPluginBase"});
		CHECK_FALSE(Test.HasItem("Plugins/Error"));
		CHECK(CountLoggedProblems(Test.Capture) == 2);
	}

	TEST_CASE("A plugin called Close that cannot be enabled shows why, and the button Close is still its own")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path PluginDirectory = Directory.GetPath() / "Plugins";
		WriteUnloadablePlugin(PluginDirectory, "Close");
		const FScopedTestPlugins Plugins(PluginDirectory);
		FEditorUiTest Test;
		CreateTestProject(Test.Editor, Directory.GetPath());
		OpenPluginsWindow(Test);
		// The box and the button are two items, the box in the row of the plugin above the button.
		REQUIRE(Test.RequireItem("Plugins/Box/Close").Bottom <= Test.RequireItem("Plugins/Close").Top);

		Test.Click("Plugins/Box/Close");

		// The system cannot load the library, so Plugin.Enable refuses it and nothing changes.
		CHECK(CountMessagesBeginningWith(Test.Capture, "LogEditor", RefusedEnable) == 1);
		CHECK(GetProjectPlugins(Test).empty());
		CHECK(ReadProjectFilePlugins(Test).empty());
		CHECK_FALSE(FPluginManager::IsActive("Close"));
		CHECK(Test.HasItem("Plugins/Error"));

		Test.Click("Plugins/Close");

		CHECK_FALSE(Test.HasItem("Plugins/Box/Close"));
		CHECK_FALSE(Test.HasItem("Plugins/Close"));
		CHECK(CountMessagesBeginningWith(Test.Capture, "LogEditor", RefusedEnable) == 1);
	}

	TEST_CASE("The Plugins entry cannot be chosen without a project, or while a game plays")
	{
		const FScopedTempDirectory Directory;
		const FScopedTestPlugins Plugins;
		FEditorUiTest Test;

		SUBCASE("Without a project")
		{
			REQUIRE(Test.Editor.GetProject() == nullptr);
		}
		SUBCASE("While a game plays")
		{
			CreateTestProject(Test.Editor, Directory.GetPath());
			Test.Editor.StartPlay();
			Test.DrawFrames(3);
		}

		Test.Click("Menu/Edit");
		Test.Click("Menu/Edit/Plugins...");

		CHECK_FALSE(Test.HasItem("Plugins/Close"));
		// An entry that cannot be chosen leaves its menu open; one that is chosen closes it.
		CHECK(Test.HasItem("Menu/Edit/Plugins..."));
		Test.PressKey(EKey::Escape);
		CHECK_FALSE(Test.HasItem("Plugins/Close"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A plugin that the project enables and this build lacks has a row that says so, and no box")
	{
		const FScopedTempDirectory Directory;
		const FScopedTestPlugins Plugins;
		FEditorUiTest Test;
		OpenProjectWithPlugins(Test, Directory.GetPath(), {"ChronoVehicle", "TestPluginBase"});

		OpenPluginsWindow(Test);

		CHECK_FALSE(Test.HasItem("Plugins/Box/ChronoVehicle"));
		// Its row comes after the rows of the plugins of the build, which have their boxes.
		CHECK(Test.RequireItem("Plugins/Missing/ChronoVehicle").Top >
			Test.RequireItem("Plugins/Box/TestPluginDependent").Top);
		CHECK_FALSE(Test.HasItem("Plugins/Missing/TestPluginBase"));
		CHECK_FALSE(Test.HasItem("Plugins/None"));
		// The project still names it.
		CHECK(GetProjectPlugins(Test) == std::vector<std::string>{"ChronoVehicle", "TestPluginBase"});
	}

	TEST_CASE("The sentence of a refused command is below the rows of the plugins that the build lacks as well")
	{
		const FScopedTempDirectory Directory;
		const FScopedTestPlugins Plugins;
		FEditorUiTest Test;
		const std::vector<std::string> Enabled{"ChronoVehicle", "TestPluginBase", "TestPluginDependent"};
		OpenProjectWithPlugins(Test, Directory.GetPath(), Enabled);
		OpenPluginsWindow(Test);

		Test.Click("Plugins/Box/TestPluginBase");

		CHECK(GetProjectPlugins(Test) == Enabled);
		CHECK(CountMessagesBeginningWith(Test.Capture, "LogEditor", RefusedDisable) == 1);
		// The last row is that of the plugin that the build lacks, after the rows of those that it has.
		const FUiRectangle Missing = Test.RequireItem("Plugins/Missing/ChronoVehicle");
		REQUIRE(Missing.Top >= Test.RequireItem("Plugins/Dependencies/TestPluginDependent").Bottom);
		const FUiRectangle Sentence = Test.RequireItem("Plugins/Error");
		CHECK(Sentence.Top >= Missing.Bottom);
		CHECK(Sentence.Bottom <= Test.RequireItem("Plugins/Close").Top);
		CHECK(CountErrorPixels(Test.ReadPicture(), Sentence) > MinErrorPixelCount);
	}

	TEST_CASE("A build without plugins has a window that says so, unless the project enables one that it lacks")
	{
		const FScopedTempDirectory Directory;
		const FScopedTestPlugins Plugins(Directory.GetPath() / "NoPlugins");
		FEditorUiTest Test;

		SUBCASE("A project that enables no plugin")
		{
			CreateTestProject(Test.Editor, Directory.GetPath());
			OpenPluginsWindow(Test);

			CHECK(Test.HasItem("Plugins/None"));
		}
		SUBCASE("A project that enables a plugin")
		{
			OpenProjectWithPlugins(Test, Directory.GetPath(), {"TestPluginBase"});
			OpenPluginsWindow(Test);

			CHECK(Test.HasItem("Plugins/Missing/TestPluginBase"));
			CHECK_FALSE(Test.HasItem("Plugins/None"));
		}
		CHECK_FALSE(Test.HasItem("Plugins/Box/TestPluginBase"));
		CHECK_FALSE(Test.HasItem("Plugins/Box/TestPluginDependent"));
	}

	TEST_CASE("Close and Escape close the window, which opens again without the sentence of what was refused")
	{
		const FScopedTempDirectory Directory;
		const FScopedTestPlugins Plugins;
		FEditorUiTest Test;
		CreateTestProject(Test.Editor, Directory.GetPath());
		EnablePlugin(Test, "TestPluginDependent");
		OpenPluginsWindow(Test);
		Test.Click("Plugins/Box/TestPluginBase");
		REQUIRE(Test.HasItem("Plugins/Error"));

		SUBCASE("Close")
		{
			Test.Click("Plugins/Close");
		}
		SUBCASE("Escape")
		{
			Test.PressKey(EKey::Escape);
		}

		CHECK_FALSE(Test.HasItem("Plugins/Close"));
		CHECK_FALSE(Test.HasItem("Plugins/Error"));
		// Closing changes nothing of the project.
		CHECK(GetProjectPlugins(Test) == std::vector<std::string>{"TestPluginBase", "TestPluginDependent"});

		OpenPluginsWindow(Test);
		CHECK_FALSE(Test.HasItem("Plugins/Error"));
		CHECK(Test.HasItem("Plugins/Box/TestPluginBase"));
	}

	TEST_CASE("Enter ticks the box that the mark of the keyboard is on and leaves the window open, which Escape closes")
	{
		const FScopedTempDirectory Directory;
		const FScopedTestPlugins Plugins;
		FEditorUiTest Test;
		CreateTestProject(Test.Editor, Directory.GetPath());
		OpenPluginsWindow(Test);

		// Tab brings the mark of the keyboard onto the first item of the window that can have it, the box of the first
		// plugin.
		Test.PressKey(EKey::Tab);
		Test.PressKey(EKey::Enter);

		CHECK(GetProjectPlugins(Test) == std::vector<std::string>{"TestPluginBase"});
		CHECK(Test.HasItem("Plugins/Close"));
		CHECK_FALSE(Test.HasItem("Plugins/Error"));

		Test.PressKey(EKey::Escape);

		CHECK_FALSE(Test.HasItem("Plugins/Close"));
		CHECK(GetProjectPlugins(Test) == std::vector<std::string>{"TestPluginBase"});
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}
}
