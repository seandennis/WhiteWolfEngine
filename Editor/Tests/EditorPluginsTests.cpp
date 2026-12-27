#include "Assets/TestAssets.h"
#include "Commands/CommandResult.h"
#include "Core/FileHelper.h"
#include "Editor.h"
#include "Json/JsonValue.h"
#include "Logging/LogMessage.h"
#include "Logging/LogVerbosity.h"
#include "Object/Class.h"
#include "Plugins/PluginManager.h"
#include "Project/Project.h"
#include "TestEditorObjects.h"
#include "TestSupport/FatalErrorException.h"
#include "TestSupport/ScopedLogCapture.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "TestSupport/ScopedTestPlugins.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <format>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
	constexpr std::string_view BaseClassName = "WTestPluginComponent";
	constexpr std::string_view DependentClassName = "WTestPluginDependentComponent";

	/**
	 * Creates a project in a directory with the plugins it enables, writes its file, and opens it from that file, as
	 * the editor is given a project.
	 */
	FProject MakeProject(
		const std::filesystem::path& Directory, const std::string& Name, const std::vector<std::string>& Plugins)
	{
		std::string Error;
		std::optional<FProject> Created = FProject::Create(Directory, Name, Error);
		REQUIRE_MESSAGE(Created.has_value(), Error);
		Created->SetPlugins(Plugins);
		REQUIRE_MESSAGE(Created->Save(Error), Error);
		std::optional<FProject> Opened = FProject::Open(Created->GetFile(), Error);
		REQUIRE_MESSAGE(Opened.has_value(), Error);
		return std::move(*Opened);
	}

	/** Returns the texts of the messages of a verbosity that a capture saw logged to LogEditor, in order. */
	std::vector<std::string> FindEditorMessages(const FScopedLogCapture& Capture, ELogVerbosity Verbosity)
	{
		std::vector<std::string> Texts;
		for (const FLogMessage& Message : Capture.GetMessages())
		{
			if (Message.Category == "LogEditor" && Message.Verbosity == Verbosity)
			{
				Texts.push_back(Message.Text);
			}
		}
		return Texts;
	}

	/** Returns the text of a file, which a test expects to be there. */
	std::string ReadFile(const std::filesystem::path& Path)
	{
		std::string Text;
		std::string Error;
		const bool bRead = FFileHelper::LoadFileToString(Path, Text, Error);
		INFO("Error: ", Error);
		REQUIRE(bRead);
		return Text;
	}
}

TEST_SUITE("FEditor plugins")
{
	TEST_CASE("Opening a project activates the plugins it enables, and their classes are found")
	{
		const FScopedEditorTest EditorTest;
		const FScopedTestPlugins Plugins;
		const FScopedLogCapture Capture;
		const FScopedTempDirectory Directory;
		FEditor Editor;
		REQUIRE(WClass::FindByName(BaseClassName) == nullptr);

		Editor.SetProject(MakeProject(Directory.GetPath(), "Game", {"TestPluginBase", "TestPluginDependent"}));

		const std::vector<std::string> Expected = {"TestPluginBase", "TestPluginDependent"};
		CHECK(FPluginManager::GetActive() == Expected);
		CHECK(WClass::FindByName(BaseClassName) != nullptr);
		CHECK(WClass::FindByName(DependentClassName) != nullptr);
		REQUIRE(Editor.GetProject() != nullptr);
		CHECK(Editor.GetProject()->GetPlugins() == Expected);
		CHECK(CountLoggedProblems(Capture) == 0);
	}

	TEST_CASE("Opening a project that enables a plugin this build lacks warns, and keeps the plugin in its list")
	{
		const FScopedEditorTest EditorTest;
		const FScopedTestPlugins Plugins;
		const FScopedTempDirectory Directory;
		FEditor Editor;
		FProject Project = MakeProject(Directory.GetPath(), "Game", {"ChronoVehicle", "TestPluginBase"});
		const std::filesystem::path File = Project.GetFile();
		const std::string Text = ReadFile(File);
		const FScopedLogCapture Capture;

		Editor.SetProject(std::move(Project));

		// The plugins that the build has are active all the same.
		CHECK(FPluginManager::GetActive() == std::vector<std::string>{"TestPluginBase"});
		CHECK(FindEditorMessages(Capture, ELogVerbosity::Warning) ==
			std::vector<std::string>{"The project \"Game\" enables the plugin ChronoVehicle, which is not in this "
									 "build. It stays enabled in "
									 "the project, and the components of its classes are kept as they are."});
		CHECK(CountLoggedProblems(Capture) == 1);
		REQUIRE(Editor.GetProject() != nullptr);
		CHECK(Editor.GetProject()->GetPlugins() == std::vector<std::string>{"ChronoVehicle", "TestPluginBase"});
		// Opening a project on a build without one of its plugins does not change the project.
		CHECK(ReadFile(File) == Text);
	}

	TEST_CASE("A plugin that a project names in other capitals is another plugin, which this build lacks")
	{
		const FScopedEditorTest EditorTest;
		const FScopedTestPlugins Plugins;
		const FScopedTempDirectory Directory;
		FEditor Editor;
		FProject Project = MakeProject(Directory.GetPath(), "Game", {"testpluginbase"});
		const FScopedLogCapture Capture;

		Editor.SetProject(std::move(Project));

		CHECK(FPluginManager::GetActive().empty());
		CHECK(WClass::FindByName(BaseClassName) == nullptr);
		CHECK(FindEditorMessages(Capture, ELogVerbosity::Warning) ==
			std::vector<std::string>{"The project \"Game\" enables the plugin testpluginbase, which is not in this "
									 "build. It stays enabled in the project, and the components of its classes are "
									 "kept as they are."});
		CHECK(CountLoggedProblems(Capture) == 1);
		REQUIRE(Editor.GetProject() != nullptr);
		CHECK(Editor.GetProject()->GetPlugins() == std::vector<std::string>{"testpluginbase"});
	}

	TEST_CASE("A project file whose plugins cannot be read leaves the project that was open, with its plugins")
	{
		const FScopedEditorTest EditorTest;
		const FScopedTestPlugins Plugins;
		const FScopedTempDirectory Directory;
		FEditor Editor;
		Editor.SetProject(MakeProject(Directory.GetPath() / "First", "First", {"TestPluginBase"}));
		const std::filesystem::path Broken = Directory.GetPath() / "Broken.wwproject";
		std::string Error;
		REQUIRE_MESSAGE(
			FFileHelper::SaveStringToFile(
				R"({"Format": "WhiteWolfProject", "Version": 2, "Name": "Broken", "Plugins": ["TestPluginDependent", 7]})",
				Broken,
				Error),
			Error);
		FJsonValue Arguments = FJsonValue::MakeObject();
		Arguments.SetMember("Path", FFileHelper::PathToUtf8(Broken));

		const FCommandResult Result = Editor.ExecuteCommand("Project.Open", Arguments);

		CHECK_FALSE(Result.HasSucceeded());
		CHECK(Result.GetError() ==
			std::format("The project was not opened: \"Plugins\" in '{}' must hold the names of plugins and nothing "
						"else, not a number.",
				FFileHelper::PathToUtf8(Broken)));
		REQUIRE(Editor.GetProject() != nullptr);
		CHECK(Editor.GetProject()->GetName() == "First");
		CHECK(FPluginManager::GetActive() == std::vector<std::string>{"TestPluginBase"});
		CHECK(WClass::FindByName(DependentClassName) == nullptr);
	}

	TEST_CASE("Opening another project leaves active only the plugins of the second")
	{
		const FScopedEditorTest EditorTest;
		const FScopedTestPlugins Plugins;
		const FScopedTempDirectory Directory;
		FEditor Editor;
		Editor.SetProject(
			MakeProject(Directory.GetPath() / "First", "First", {"TestPluginBase", "TestPluginDependent"}));
		REQUIRE(FPluginManager::GetActive().size() == 2);

		Editor.SetProject(MakeProject(Directory.GetPath() / "Second", "Second", {"TestPluginBase"}));

		CHECK(FPluginManager::GetActive() == std::vector<std::string>{"TestPluginBase"});
		CHECK(WClass::FindByName(BaseClassName) != nullptr);
		CHECK(WClass::FindByName(DependentClassName) == nullptr);

		Editor.SetProject(MakeProject(Directory.GetPath() / "Third", "Third", {}));

		CHECK(FPluginManager::GetActive().empty());
		CHECK(WClass::FindByName(BaseClassName) == nullptr);
	}

	TEST_CASE("Opening a project whose plugin cannot be loaded opens it with an error, and no plugin of it is active")
	{
		const FScopedEditorTest EditorTest;
		const FScopedTempDirectory PluginRoot;
		const std::filesystem::path PluginDirectory = PluginRoot.GetPath() / "Plugins";
		WriteUnloadablePlugin(PluginDirectory, "Unloadable");
		const FScopedTestPlugins Plugins(PluginDirectory);
		const FScopedTempDirectory Directory;
		FEditor Editor;
		FProject Project = MakeProject(Directory.GetPath(), "Game", {"Unloadable"});
		const FScopedLogCapture Capture;

		Editor.SetProject(std::move(Project));

		REQUIRE(Editor.GetProject() != nullptr);
		CHECK(Editor.GetProject()->GetPlugins() == std::vector<std::string>{"Unloadable"});
		CHECK(FPluginManager::GetActive().empty());
		CHECK_FALSE(FPluginManager::IsLoaded("Unloadable"));
		// What the system says is the system's: only the beginning of the sentence is the editor's and the manager's.
		const std::vector<std::string> Errors = FindEditorMessages(Capture, ELogVerbosity::Error);
		REQUIRE(Errors.size() == 1);
		const std::string Beginning = std::format(
			"No plugin of the project \"Game\" is active: the plugin Unloadable cannot be activated: cannot load the "
			"library '{}': ",
			FFileHelper::PathToUtf8(
				PluginRoot.GetPath() / FFileHelper::PathFromUtf8(FPluginManager::GetLibraryFileName("Unloadable"))));
		CHECK(Errors[0].starts_with(Beginning));
		CHECK(Errors[0].size() > Beginning.size());
		CHECK(CountLoggedProblems(Capture) == 1);
	}

	TEST_CASE("Opening a project whose plugin has a class whose name is taken opens it with an error, and no plugin of "
			  "it is active")
	{
		const FScopedEditorTest EditorTest;
		const FScopedTempDirectory PluginRoot;
		const std::filesystem::path PluginDirectory = PluginRoot.GetPath() / "Plugins";
		WriteUnloadablePlugin(PluginDirectory, "Taken", "[]", R"(["WComponent"])");
		const FScopedTestPlugins Plugins(PluginDirectory);
		const FScopedTempDirectory Directory;
		FEditor Editor;
		FProject Project = MakeProject(Directory.GetPath(), "Game", {"Taken"});
		const FScopedLogCapture Capture;

		Editor.SetProject(std::move(Project));

		REQUIRE(Editor.GetProject() != nullptr);
		CHECK(Editor.GetProject()->GetPlugins() == std::vector<std::string>{"Taken"});
		CHECK(FPluginManager::GetActive().empty());
		CHECK_FALSE(FPluginManager::IsLoaded("Taken"));
		CHECK(FindEditorMessages(Capture, ELogVerbosity::Error) ==
			std::vector<std::string>{std::format(
				"No plugin of the project \"Game\" is active: the plugin Taken cannot be activated: it has a class "
				"WComponent, and there is a class of that name in {} already",
				FPluginManager::GetLibraryFileName("WhiteWolfEngine"))});
		CHECK(CountLoggedProblems(Capture) == 1);
	}

	TEST_CASE("A project whose plugins cannot all be activated leaves none active, not even the last project's")
	{
		const FScopedEditorTest EditorTest;
		const FScopedTestPlugins Plugins;
		const FScopedTempDirectory Directory;
		FEditor Editor;
		Editor.SetProject(MakeProject(Directory.GetPath() / "First", "First", {"TestPluginBase"}));
		REQUIRE(FPluginManager::GetActive() == std::vector<std::string>{"TestPluginBase"});
		// A file that was changed by hand: the plugin that the dependent one needs is not enabled with it.
		FProject Second = MakeProject(Directory.GetPath() / "Second", "Second", {"TestPluginDependent"});
		const FScopedLogCapture Capture;

		Editor.SetProject(std::move(Second));

		CHECK(FPluginManager::GetActive().empty());
		CHECK(WClass::FindByName(BaseClassName) == nullptr);
		CHECK(FindEditorMessages(Capture, ELogVerbosity::Error) ==
			std::vector<std::string>{"No plugin of the project \"Second\" is active: the plugin TestPluginDependent "
									 "depends on TestPluginBase, which is not among the plugins to activate"});
		REQUIRE(Editor.GetProject() != nullptr);
		CHECK(Editor.GetProject()->GetName() == "Second");
	}

	TEST_CASE("An editor that is destroyed with a project open leaves no plugin active")
	{
		const FScopedEditorTest EditorTest;
		const FScopedTestPlugins Plugins;
		const FScopedTempDirectory Directory;
		{
			FEditor Editor;
			Editor.SetProject(MakeProject(Directory.GetPath(), "Game", {"TestPluginBase"}));
			REQUIRE(FPluginManager::GetActive() == std::vector<std::string>{"TestPluginBase"});
		}

		CHECK(FPluginManager::GetActive().empty());
		CHECK(WClass::FindByName(BaseClassName) == nullptr);
	}

	TEST_CASE("An editor without a project leaves the plugins that were activated before it as they are")
	{
		const FScopedEditorTest EditorTest;
		const FScopedTestPlugins Plugins;
		std::string Error;
		REQUIRE_MESSAGE(FPluginManager::Activate({"TestPluginBase"}, Error), Error);
		const std::vector<std::string> Expected = {"TestPluginBase"};
		{
			const FEditor Editor;

			CHECK(FPluginManager::GetActive() == Expected);
		}

		CHECK(FPluginManager::GetActive() == Expected);
	}

	TEST_CASE("Changing the plugins of the project while none is open is a fatal error")
	{
		const FScopedEditorTest EditorTest;
		const FScopedTestPlugins Plugins;
		const FScopedLogCapture Capture;
		FEditor Editor;
		REQUIRE(Editor.GetProject() == nullptr);
		std::string Error;

		CHECK_THROWS_AS(Editor.SetProjectPlugins({"TestPluginBase"}, Error), FFatalErrorException);

		CHECK(FPluginManager::GetActive().empty());
	}

	TEST_CASE("Changing the plugins of the project and loading the scene again while a game plays are fatal errors")
	{
		const FScopedEditorTest EditorTest;
		const FScopedTestPlugins Plugins;
		const FScopedTempDirectory Directory;
		FEditor Editor;
		FProject Project = MakeProject(Directory.GetPath(), "Game", {"TestPluginBase"});
		const std::string Text = ReadFile(Project.GetFile());
		Editor.SetProject(std::move(Project));
		Editor.StartPlay();
		const FScopedLogCapture Capture;
		std::string Error;

		CHECK_THROWS_AS(
			Editor.SetProjectPlugins({"TestPluginBase", "TestPluginDependent"}, Error), FFatalErrorException);
		CHECK_THROWS_AS(Editor.ReloadScene(), FFatalErrorException);

		// The error comes before anything is changed: the game plays on, and the project, its file and the active
		// plugins are as they were.
		CHECK(Editor.IsPlaying());
		REQUIRE(Editor.GetProject() != nullptr);
		CHECK(Editor.GetProject()->GetPlugins() == std::vector<std::string>{"TestPluginBase"});
		CHECK(ReadFile(Editor.GetProject()->GetFile()) == Text);
		CHECK(FPluginManager::GetActive() == std::vector<std::string>{"TestPluginBase"});
	}
}
