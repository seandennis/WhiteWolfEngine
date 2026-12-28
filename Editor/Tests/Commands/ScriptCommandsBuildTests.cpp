#include "Commands/CommandResult.h"
#include "Core/FileHelper.h"
#include "Core/FileStamp.h"
#include "Editor.h"
#include "Json/JsonValue.h"
#include "Logging/LogMessage.h"
#include "Logging/LogVerbosity.h"
#include "Object/Class.h"
#include "Plugins/PluginManager.h"
#include "Scripting/GameModule.h"
#include "Scripting/GameModuleStamp.h"
#include "Scripts/ScriptBuild.h"
#include "Scripts/ScriptsState.h"
#include "Scripts/TestScriptBuilds.h"
#include "TestEditorObjects.h"
#include "TestSupport/FatalErrorException.h"
#include "TestSupport/ScopedLogCapture.h"
#include "TestSupport/TestDirectoryListing.h"
#include "Ui/ScopedUiFrame.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <format>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

namespace
{
	/** The name of the list of the files that a module was built from, which the editor writes beside the module. */
	constexpr std::string_view SourceListName = "WhiteWolfGame.wwsources";

	/** A class that First and Second have, and one that each of them has and the other has not. */
	constexpr std::string_view SharedClass = "WTestGameMover";
	constexpr std::string_view FirstClass = "WTestGameCounter";
	constexpr std::string_view SecondClass = "WTestGameNew";

	/** An editor with a project whose scripts are built by the stand-in for CMake, given commands. */
	struct FScriptBuildCommandTest
	{
		FScriptBuildCommandTest()
		{
			// No case leaves its scripts to the next.
			REQUIRE_FALSE(FGameModule::IsLoaded());
			Build.OpenIn(Editor);
			// What is loaded from here on is what a command has built, not what the project had when it was opened.
			Editor.Update();
			Editor.ClearLog();
		}

		/** Returns the answer of a command, which has to succeed, as JSON text. */
		std::string Ask(std::string_view Command, std::string_view Arguments = "{}")
		{
			const FCommandResult Result = Editor.ExecuteCommand(Command, ParseTestJson(Arguments));
			REQUIRE_MESSAGE(Result.HasSucceeded(), Result.GetError());
			return WriteTestJson(Result.GetValue());
		}

		/** Returns one member of the answer of Script.GetStatus as JSON text, or nothing where it has none. */
		std::string GetStatusMember(std::string_view Name)
		{
			const FCommandResult Result = Editor.ExecuteCommand("Script.GetStatus", ParseTestJson("{}"));
			REQUIRE_MESSAGE(Result.HasSucceeded(), Result.GetError());
			const FJsonValue* const Member = Result.GetValue().FindMember(Name);
			return Member != nullptr ? WriteTestJson(*Member) : std::string();
		}

		/** Has the stand-in leave a module of the engine's tests. */
		void PlanModule(std::string_view Name)
		{
			PlanCopy(Build.StageModule(Name));
		}

		void PlanCopy(const std::filesystem::path& Staged)
		{
			Build.SetSteps({"Build Copy " + FFileHelper::PathToUtf8(Staged)});
		}

		/** Builds with the command, which has to succeed within its wait. The editor is not updated. */
		void BuildScripts()
		{
			const FCommandResult Result =
				Editor.ExecuteCommand("Script.Build", ParseTestJson(R"({"WaitSeconds": 60})"));
			REQUIRE_MESSAGE(Result.HasSucceeded(), Result.GetError());
			REQUIRE(Result.GetValue().FindMember("State")->GetString() == "Succeeded");
		}

		/** Builds a module of the engine's tests with the command, and has the editor load it. */
		void BuildAndLoad(std::string_view Name)
		{
			PlanModule(Name);
			BuildScripts();
			Editor.Update();
			REQUIRE_MESSAGE(Editor.GetScriptLoadError().empty(), Editor.GetScriptLoadError());
		}

		/** Returns the warnings and errors that were logged to LogScripts, oldest first, as "Warning: Text". */
		std::vector<std::string> FindProblems() const
		{
			std::vector<std::string> Problems;
			for (const FLogMessage& Message : Editor.GetLog().GetMessages())
			{
				const bool bIsError = Message.Verbosity == ELogVerbosity::Error;
				if (Message.Category == "LogScripts" && (bIsError || Message.Verbosity == ELogVerbosity::Warning))
				{
					Problems.push_back((bIsError ? "Error: " : "Warning: ") + Message.Text);
				}
			}
			return Problems;
		}

		std::filesystem::path GetSource(std::string_view Name) const
		{
			return Build.GetProjectDirectory() / "Source" / FFileHelper::PathFromUtf8(Name);
		}

		/** Returns the text by which the compiler would name a file of the scripts. */
		std::string GetSourceText(std::string_view Name) const
		{
			return FFileHelper::PathToUtf8(GetSource(Name));
		}

		/** Opens the project again, as the next run of the editor would, and has its scripts loaded. */
		void Reopen()
		{
			Build.OpenIn(Editor);
			Editor.ClearLog();
			Editor.Update();
		}

		// The editor goes first, and ends the program that runs and unloads the scripts before the project is removed.
		FScopedEditorTest EditorTest;
		FScriptBuildTest Build;
		FEditor Editor;
	};

	/** Returns the names of the classes of a module that was built, sorted, as JSON text. */
	std::string DescribeClasses(const std::filesystem::path& BuiltDirectory)
	{
		std::string Error;
		std::optional<FGameModuleStamp> Stamp =
			FGameModuleStamp::LoadFromFile(BuiltDirectory / FGameModuleStamp::FileName, Error);
		REQUIRE_MESSAGE(Stamp.has_value(), Error);
		std::ranges::sort(Stamp->Classes);
		std::string Text;
		for (const std::string& Class : Stamp->Classes)
		{
			Text += (Text.empty() ? "\"" : ",\"") + Class + "\"";
		}
		return "[" + Text + "]";
	}

	/** Sets the time at which a file was written back by an hour. */
	void MakeOlder(const std::filesystem::path& File)
	{
		std::filesystem::last_write_time(File, std::filesystem::last_write_time(File) - std::chrono::hours(1));
	}

	/** Sets the time of the library that a build has left back by an hour, with a stamp that is true of it. */
	void MakeLibraryOlder(const std::filesystem::path& BuiltDirectory)
	{
		const std::filesystem::path Library =
			BuiltDirectory / FFileHelper::PathFromUtf8(FPluginManager::GetLibraryFileName(FGameModule::LibraryName));
		MakeOlder(Library);
		const std::filesystem::path StampFile = BuiltDirectory / FGameModuleStamp::FileName;
		std::string Error;
		std::optional<FGameModuleStamp> Stamp = FGameModuleStamp::LoadFromFile(StampFile, Error);
		REQUIRE_MESSAGE(Stamp.has_value(), Error);
		Stamp->LibraryWriteTimeSeconds = FFileStamp::Read(Library).GetWriteTimeSeconds();
		REQUIRE_MESSAGE(FFileHelper::SaveStringToFile(Stamp->ToText(), StampFile, Error), Error);
	}

	bool HasClass(std::string_view Name)
	{
		return WClass::FindByName(Name) != nullptr;
	}
}

TEST_SUITE("Script build commands")
{
	TEST_CASE("Script.Build returns the classes that it built, and leaves them to be loaded by the next Update")
	{
		FScriptBuildCommandTest Test;
		CHECK(Test.Ask("Script.GetStatus") == R"({"State":"NotBuilt","Stale":true})");
		const std::filesystem::path Staged = Test.Build.StageModule("First");
		const std::string Classes = DescribeClasses(Staged);
		Test.Build.SetSteps({"Configure Print CMake Warning: an old policy",
			"Build Log " + Test.GetSourceText("Door.h") + "(3): warning C4100: 'Speed': not used",
			"Build Copy " + FFileHelper::PathToUtf8(Staged)});

		const std::string Built = R"({"State":"Succeeded","Classes":)" + Classes +
			R"(,"Warnings":[{"Severity":"Warning","Message":"an old policy"},)"
			R"({"File":"Source/Door.h","Line":3,"Severity":"Warning","Code":"C4100","Message":"'Speed': not used"}],)"
			R"("Reload":"Waits")";
		CHECK(Test.Ask("Script.Build") == Built + "}");
		CHECK_FALSE(HasClass(SharedClass));
		CHECK(Test.Ask("Script.GetStatus") == Built + R"(,"Stale":true})");
		CHECK_FALSE(HasClass(SharedClass));
		CHECK(Test.FindProblems() ==
			std::vector<std::string>{"Warning: an old policy", "Warning: Source/Door.h(3): C4100: 'Speed': not used"});

		Test.Editor.Update();
		CHECK(HasClass(SharedClass));
		CHECK(Test.Ask("Script.GetStatus") == R"({"State":"Loaded","Classes":)" + Classes + R"(,"Stale":false})");
		CHECK(Test.FindProblems().size() == 2);
	}

	TEST_CASE("Script.Build fails with the first error of a build that fails, and with all of them as details")
	{
		FScriptBuildCommandTest Test;
		Test.Build.SetSteps({"Build Log " + Test.GetSourceText("Door.h") + "(3): warning C4100: 'Speed': not used",
			"Build Log " + Test.GetSourceText("Mover.cpp") + "(14,40): error C2065: 'Open'",
			"Build Log " + Test.GetSourceText("Mover.cpp") + "(15,2): error C2039: 'Close'",
			"Build Exit 1"});
		const std::string Sentence =
			"The scripts did not compile: 2 errors. Source/Mover.cpp(14,40): error C2065: 'Open'";

		const FCommandResult Result = Test.Editor.ExecuteCommand("Script.Build", ParseTestJson("{}"));
		CHECK(Result.GetError() == Sentence);
		const FJsonValue Details = Result.GetDetails();
		REQUIRE(Details.IsObject());
		REQUIRE(Details.GetMembers().size() == 2);
		CHECK(WriteTestJson(*Details.FindMember("Diagnostics")) ==
			R"([{"File":"Source/Door.h","Line":3,"Severity":"Warning","Code":"C4100","Message":"'Speed': not used"},)"
			R"({"File":"Source/Mover.cpp","Line":14,"Column":40,"Severity":"Error","Code":"C2065","Message":"'Open'"},)"
			R"({"File":"Source/Mover.cpp","Line":15,"Column":2,"Severity":"Error","Code":"C2039",)"
			R"("Message":"'Close'"}])");
		CHECK(Details.FindMember("Log")->GetString() == Test.Editor.GetScriptBuild()->GetLog());
		CHECK(Details.FindMember("Log")->GetString().find("(15,2): error C2039: 'Close'\n") != std::string::npos);

		const FCommandResult Log = Test.Editor.ExecuteCommand(
			"Log.Read", ParseTestJson(R"({"Verbosity": "Error", "Category": "LogScripts"})"));
		REQUIRE(Log.HasSucceeded());
		const FJsonValue::FArray& Messages = Log.GetValue().FindMember("Messages")->GetElements();
		REQUIRE(Messages.size() == 2);
		CHECK(Messages[0].FindMember("Text")->GetString() == "Source/Mover.cpp(14): C2065: 'Open'");
		CHECK(Messages[1].FindMember("Text")->GetString() == "Source/Mover.cpp(15): C2039: 'Close'");

		// Asking how the build went is answered, however often, and is nothing to warn about.
		const std::size_t MessageCount = Test.Editor.GetLog().GetMessages().size();
		for (int32 Count = 0; Count < 3; ++Count)
		{
			const FCommandResult Status = Test.Editor.ExecuteCommand("Script.GetStatus", ParseTestJson("{}"));
			REQUIRE_MESSAGE(Status.HasSucceeded(), Status.GetError());
			CHECK(Status.GetValue().GetMembers().size() == 5);
			CHECK(Status.GetValue().FindMember("State")->GetString() == "Failed");
			CHECK(Status.GetValue().FindMember("Error")->GetString() == Sentence);
			CHECK(*Status.GetValue().FindMember("Diagnostics") == *Details.FindMember("Diagnostics"));
			CHECK(*Status.GetValue().FindMember("Log") == *Details.FindMember("Log"));
			CHECK(Status.GetValue().FindMember("Stale")->GetBoolean());
		}
		for (std::size_t Index = MessageCount; Index < Test.Editor.GetLog().GetMessages().size(); ++Index)
		{
			CHECK(Test.Editor.GetLog().GetMessages()[Index].Verbosity > ELogVerbosity::Warning);
		}
	}

	TEST_CASE("The sentence of a build that fails and the lines of the log leave out what an error does not name")
	{
		FScriptBuildCommandTest Test;
		std::string Step;
		std::string Sentence;
		std::string Line;
		SUBCASE("The exit code alone, of a program that wrote no error")
		{
			Step = "Build Print there is no MSBuild";
			Sentence = "error: the program ended with the exit code 7; the last that it wrote:\nthere is no MSBuild";
			Line = "the program ended with the exit code 7; the last that it wrote:\nthere is no MSBuild";
		}
		SUBCASE("A file and a code, without a line")
		{
			Step = "Build Log Door.obj : error LNK2019: unresolved";
			Sentence = "Door.obj: error LNK2019: unresolved";
			Line = "Door.obj: LNK2019: unresolved";
		}
		SUBCASE("A code alone")
		{
			Step = "Build Log MSBUILD : error MSB1009: no project";
			Sentence = "error MSB1009: no project";
			Line = "MSB1009: no project";
		}
		SUBCASE("A line without a column and a code")
		{
			Step = "Build Log " + Test.GetSourceText("Door.h") + "(3): error: a WCLASS() without a class";
			Sentence = "Source/Door.h(3): error: a WCLASS() without a class";
			Line = "Source/Door.h(3): a WCLASS() without a class";
		}
		Test.Build.SetSteps({Step, "Build Exit 7"});
		CHECK(Test.Editor.ExecuteCommand("Script.Build", ParseTestJson("{}")).GetError() ==
			"The scripts did not compile: 1 error. " + Sentence);
		CHECK(Test.FindProblems() == std::vector<std::string>{"Error: " + Line});
	}

	TEST_CASE("A build that takes too long fails with the sentence of the time limit")
	{
		FScriptBuildCommandTest Test;
		Test.Build.SetSteps({"Configure Print CMake Warning: an old policy", "Configure Sleep 20000"});
		Test.Editor.SetScriptBuildDescription(Test.Build.GetDescriptionFile(), 0.001);
		const FCommandResult Result = Test.Editor.ExecuteCommand("Script.Build", ParseTestJson("{}"));
		const std::string Reason = "the build was ended because it took longer than 0.001 seconds";
		CHECK(Result.GetError() == "The scripts were not built: " + Reason + ".");
		REQUIRE(Result.GetDetails().IsObject());
		const FJsonValue::FArray& Diagnostics = Result.GetDetails().FindMember("Diagnostics")->GetElements();
		REQUIRE_FALSE(Diagnostics.empty());
		CHECK(WriteTestJson(Diagnostics.back()) == R"({"Severity":"Error","Message":")" + Reason + "\"}");
		REQUIRE_FALSE(Test.FindProblems().empty());
		CHECK(Test.FindProblems().back() == "Error: " + Reason);
		CHECK(Test.GetStatusMember("State") == "\"Failed\"");
		CHECK(Test.GetStatusMember("Error") == "\"The scripts were not built: " + Reason + ".\"");
	}

	TEST_CASE("A build goes on after a wait that was too short, and no other begins beside it")
	{
		FScriptBuildCommandTest Test;
		Test.Build.SetSteps({"Configure Sleep 20000"});
		CHECK(Test.Ask("Script.Build", R"({"WaitSeconds": 0})") == R"({"State":"Building"})");
		const FScriptBuild* const First = Test.Editor.GetScriptBuild();
		REQUIRE(First != nullptr);
		CHECK(Test.Editor.ExecuteCommand("Script.Build", ParseTestJson(R"({"WaitSeconds": 0})")).GetError() ==
			"The scripts were not built: the scripts are being built already. Script.GetStatus says how that build "
			"goes.");
		CHECK(Test.Editor.GetScriptBuild() == First);
		CHECK(First->IsRunning());
		CHECK(Test.Ask("Script.GetStatus") == R"({"State":"Building","Stale":true})");
		CHECK(Test.Ask("Script.GetStatus", R"({"WaitSeconds": 0.05})") == R"({"State":"Building","Stale":true})");
	}

	TEST_CASE("Script.GetStatus waits for the end of a build that runs, whose messages are logged once")
	{
		FScriptBuildCommandTest Test;
		const std::filesystem::path Staged = Test.Build.StageModule("First");
		Test.Build.SetSteps(
			{"Build Log Door.obj : warning LNK4099: no symbols", "Build Copy " + FFileHelper::PathToUtf8(Staged)});
		const std::vector<std::string> Expected{"Warning: Door.obj: LNK4099: no symbols"};
		SUBCASE("Ended by the wait of Script.GetStatus")
		{
			REQUIRE(Test.Ask("Script.Build", R"({"WaitSeconds": 0})") == R"({"State":"Building"})");
			CHECK(Test.Ask("Script.GetStatus", R"({"WaitSeconds": 60})").starts_with(R"({"State":"Succeeded",)"));
			CHECK_FALSE(HasClass(SharedClass));
			CHECK(Test.FindProblems() == Expected);
			Test.Editor.Update();
		}
		SUBCASE("Ended by Update, as while an agent gives other commands")
		{
			REQUIRE(Test.Ask("Script.Build", R"({"WaitSeconds": 0})") == R"({"State":"Building"})");
			FScriptBuildTest::UpdateUntilEnded(Test.Editor);
			CHECK(Test.FindProblems() == Expected);
		}
		CHECK(Test.GetStatusMember("State") == "\"Loaded\"");
		CHECK(HasClass(SharedClass));
		CHECK(Test.FindProblems() == Expected);
	}

	TEST_CASE("What is built during a game waits for the game to stop")
	{
		FScriptBuildCommandTest Test;
		Test.Editor.StartPlay();
		Test.PlanModule("First");
		const FCommandResult Result = Test.Editor.ExecuteCommand("Script.Build", ParseTestJson("{}"));
		REQUIRE_MESSAGE(Result.HasSucceeded(), Result.GetError());
		CHECK(Result.GetValue().FindMember("Reload")->GetString() == "WaitsForGame");
		Test.Editor.Update();
		CHECK_FALSE(HasClass(SharedClass));
		CHECK(Test.GetStatusMember("State") == "\"Succeeded\"");
		CHECK(Test.GetStatusMember("Reload") == "\"WaitsForGame\"");

		const FCommandResult Stopped = Test.Editor.ExecuteCommand("Play.Stop", ParseTestJson("{}"));
		REQUIRE_MESSAGE(Stopped.HasSucceeded(), Stopped.GetError());
		CHECK(Stopped.GetValue().FindMember("ScriptsWaiting")->GetBoolean());
		CHECK(Test.GetStatusMember("Reload") == "\"Waits\"");
		CHECK_FALSE(HasClass(SharedClass));
		Test.Editor.Update();
		CHECK(HasClass(SharedClass));
		CHECK(Test.GetStatusMember("State") == "\"Loaded\"");
		CHECK(Test.GetStatusMember("Reload").empty());
	}

	TEST_CASE(
		"A second build in one game that fails leaves the module of the first to wait, with the list of its files")
	{
		FScriptBuildCommandTest Test;
		Test.Editor.StartPlay();
		Test.PlanModule("First");
		Test.BuildScripts();
		Test.Build.SetSteps({"Build Sleep 400", "Build Exit 1"});
		CHECK(Test.Ask("Script.Build", R"({"WaitSeconds": 0})") == R"({"State":"Building","Reload":"WaitsForGame"})");
		CHECK(Test.GetStatusMember("Reload") == "\"WaitsForGame\"");
		REQUIRE(Test.Ask("Script.GetStatus", R"({"WaitSeconds": 60})").starts_with(R"({"State":"Failed",)"));
		CHECK(Test.GetStatusMember("Reload") == "\"WaitsForGame\"");
		CHECK(Test.GetStatusMember("Stale") == "true");
		CHECK(Test.Editor.GetScriptsState() == FScriptsState{true, true});

		Test.Editor.StopPlay();
		CHECK(Test.GetStatusMember("Stale") == "true");
		Test.Editor.Update();
		CHECK(HasClass(SharedClass));
		CHECK(Test.Editor.GetScriptsState() == FScriptsState{true, false});
		CHECK(Test.GetStatusMember("State") == "\"Failed\"");
		CHECK(Test.GetStatusMember("Reload").empty());
		CHECK(Test.GetStatusMember("Stale") == "false");
	}

	TEST_CASE("Script.GetStatus says why what was built could not be loaded, and which classes are loaded")
	{
		FScriptBuildCommandTest Test;
		std::string Classes = "[]";
		SUBCASE("Nothing was loaded before")
		{
		}
		SUBCASE("The scripts before stay")
		{
			Test.BuildAndLoad("First");
			Classes = DescribeClasses(GetLastBuildDirectory(Test.Build));
		}
		const std::filesystem::path NoLibrary = Test.Build.StageModule("Second");
		SpoilLibrary(NoLibrary);
		Test.PlanCopy(NoLibrary);
		Test.BuildScripts();
		Test.Editor.Update();
		const std::string Reason = Test.Editor.GetScriptLoadError();
		REQUIRE_FALSE(Reason.empty());
		CHECK(Test.GetStatusMember("State") == "\"LoadFailed\"");
		CHECK(
			Test.GetStatusMember("Error") == WriteTestJson(FJsonValue("The scripts were not loaded: " + Reason + ".")));
		CHECK(Test.GetStatusMember("Classes") == Classes);
	}

	TEST_CASE("Script.GetStatus says that the last build failed, also where the scripts of the build before it could "
			  "not be loaded")
	{
		FScriptBuildCommandTest Test;
		Test.Editor.StartPlay();
		const std::filesystem::path NoLibrary = Test.Build.StageModule("First");
		SpoilLibrary(NoLibrary);
		Test.PlanCopy(NoLibrary);
		Test.BuildScripts();
		Test.Build.SetSteps({"Build Log Door.obj : error LNK2019: unresolved", "Build Exit 1"});
		const FCommandResult Failed = Test.Editor.ExecuteCommand("Script.Build", ParseTestJson("{}"));
		REQUIRE_FALSE(Failed.HasSucceeded());
		REQUIRE(Test.Editor.AreScriptsWaiting());

		Test.Editor.StopPlay();
		Test.Editor.Update();

		// Why the first was not loaded is in the log.
		REQUIRE_FALSE(Test.Editor.GetScriptLoadError().empty());
		CHECK(Test.FindProblems().back() ==
			"Error: The scripts were not loaded: " + Test.Editor.GetScriptLoadError() + ".");
		CHECK(Test.GetStatusMember("State") == "\"Failed\"");
		CHECK(Test.GetStatusMember("Error") == WriteTestJson(FJsonValue(Failed.GetError())));
		CHECK(Test.GetStatusMember("Reload").empty());
	}

	TEST_CASE("Script.GetStatus says that what was built last does not fit, where no build was begun")
	{
		FScriptBuildCommandTest Test;
		LeaveLastBuild(Test.Build, "First");
		SpoilLibrary(GetLastBuildDirectory(Test.Build));
		MakeOlder(GetLastBuildDirectory(Test.Build) /
			FFileHelper::PathFromUtf8(FPluginManager::GetLibraryFileName(FGameModule::LibraryName)));
		Test.Reopen();
		CHECK(Test.Editor.GetScriptBuild() == nullptr);
		CHECK(Test.GetStatusMember("State") == "\"LoadFailed\"");
		CHECK(Test.GetStatusMember("Classes") == "[]");
	}

	TEST_CASE("The classes of a build that left no stamp are none, and the load says what is wrong")
	{
		FScriptBuildCommandTest Test;
		const std::filesystem::path Staged = Test.Build.StageModule("First");
		std::string Error;
		REQUIRE_MESSAGE(FFileHelper::SaveStringToFile("{}", Staged / FGameModuleStamp::FileName, Error), Error);
		Test.PlanCopy(Staged);
		CHECK(Test.Ask("Script.Build") == R"({"State":"Succeeded","Classes":[],"Warnings":[],"Reload":"Waits"})");
		CHECK(ListTestDirectory(GetLastBuildDirectory(Test.Build)) == ListTestDirectory(Staged));
		CHECK(Test.FindProblems().empty());
		Test.Editor.Update();
		CHECK(Test.FindProblems() ==
			std::vector<std::string>{"Error: The scripts were not loaded: " + Test.Editor.GetScriptLoadError() + "."});
		CHECK(Test.GetStatusMember("State") == "\"LoadFailed\"");
	}

	TEST_CASE("Script.Build is refused with the editor's sentence, and begins no build")
	{
		FScriptBuildCommandTest Test;
		SUBCASE("Without a script")
		{
			std::filesystem::remove(Test.GetSource("Door.h"));
		}
		SUBCASE("Without the CMake that built the engine")
		{
			Test.Build.SetDescriptionValue("CMake", FFileHelper::PathToUtf8(Test.Build.GetProjectDirectory() / "Gone"));
		}
		SUBCASE("Without the compiler that built the engine")
		{
			Test.Build.SetDescriptionValue(
				"CxxCompiler", FFileHelper::PathToUtf8(Test.Build.GetProjectDirectory() / "Gone"));
		}
		std::string Reason;
		REQUIRE_FALSE(Test.Editor.StartScriptBuild(Reason));
		const FCommandResult Result = Test.Editor.ExecuteCommand("Script.Build", ParseTestJson("{}"));
		CHECK(Result.GetError() == "The scripts were not built: " + Reason + ".");
		CHECK(Result.GetDetails().IsNull());
		CHECK(Test.Editor.GetScriptBuild() == nullptr);
		CHECK(Test.GetStatusMember("State") == "\"NotBuilt\"");
	}

	TEST_CASE("The commands for builds need a project")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		CHECK(Editor.ExecuteCommand("Script.Build", ParseTestJson("{}")).GetError() ==
			"The scripts were not built: no project is open, so there are no scripts to build.");
		CHECK(Editor.ExecuteCommand("Script.GetStatus", ParseTestJson("{}")).GetError() ==
			"No project is open, and scripts belong to a project. Create one with Project.New or open one with "
			"Project.Open.");
		CHECK(Editor.GetScriptsState() == FScriptsState{false, false});
	}

	TEST_CASE("The commands for builds wait from 0 to 600 seconds")
	{
		FScriptBuildCommandTest Test;
		Test.PlanModule("First");
		for (const std::string_view Seconds : {"-1", "601", "600.5"})
		{
			CAPTURE(Seconds);
			const std::string Arguments = std::format(R"({{"WaitSeconds": {}}})", Seconds);
			const std::string Reason =
				std::format("WaitSeconds is {}, and a command waits from 0 to 600 seconds.", Seconds);
			CHECK(Test.Editor.ExecuteCommand("Script.Build", ParseTestJson(Arguments)).GetError() ==
				"The scripts were not built: " + Reason);
			CHECK(Test.Editor.ExecuteCommand("Script.GetStatus", ParseTestJson(Arguments)).GetError() ==
				"The state of the scripts was not read: " + Reason);
			CHECK(Test.Editor.GetScriptBuild() == nullptr);
		}
		CHECK(Test.Ask("Script.Build", R"({"WaitSeconds": 0})") == R"({"State":"Building"})");
		CHECK(Test.Ask("Script.GetStatus", R"({"WaitSeconds": 600})").starts_with(R"({"State":"Succeeded",)"));
		CHECK(Test.Ask("Script.Build", R"({"WaitSeconds": 600})").starts_with(R"({"State":"Succeeded",)"));
		CHECK(Test.Ask("Script.GetStatus", R"({"WaitSeconds": 0})").starts_with(R"({"State":"Succeeded",)"));
	}

	TEST_CASE("Waiting for a build is a fatal error while the user interface is drawn, and only looking is none")
	{
		FScriptBuildCommandTest Test;
		Test.Build.SetSteps({"Configure Sleep 20000"});
		const FScopedLogCapture LogCapture;
		const FScopedUiFrame Frame(Test.Editor);
		const FJsonValue Wait = ParseTestJson(R"({"WaitSeconds": 1})");
		const FJsonValue Look = ParseTestJson(R"({"WaitSeconds": 0})");
		CHECK_THROWS_AS(Test.Editor.ExecuteCommand("Script.Build", Wait), FFatalErrorException);
		CHECK(Test.Editor.GetScriptBuild() == nullptr);
		CHECK_THROWS_AS(Test.Editor.ExecuteCommand("Script.GetStatus", Wait), FFatalErrorException);
		CHECK(Test.Editor.ExecuteCommand("Script.Build", Look).HasSucceeded());
		CHECK(Test.Editor.ExecuteCommand("Script.GetStatus", Look).HasSucceeded());
	}

	TEST_CASE("The scripts are stale where the files are not those that they were built from")
	{
		FScriptBuildCommandTest Test;
		CHECK(Test.GetStatusMember("Stale") == "true");
		Test.BuildAndLoad("First");
		CHECK(Test.Editor.GetScriptsState() == FScriptsState{true, false});
		CHECK(Test.GetStatusMember("Stale") == "false");

		// A file that is new, and is gone again.
		REQUIRE(Test.Ask("Script.Write", R"({"File": "Source/New.cpp", "Text": ""})").size() > 0);
		CHECK(Test.Editor.GetScriptsState().bIsStale);
		CHECK(Test.GetStatusMember("Stale") == "true");
		Test.Ask("Script.Delete", R"({"File": "Source/New.cpp"})");
		CHECK_FALSE(Test.Editor.GetScriptsState().bIsStale);
		CHECK(Test.GetStatusMember("Stale") == "false");
		Test.Ask("Script.Create", R"({"Name": "New"})");
		CHECK(Test.Editor.GetScriptsState().bIsStale);
		Test.Ask("Script.Delete", R"({"File": "Source/New.cpp"})");
		Test.Ask("Script.Delete", R"({"File": "Source/New.h"})");
		CHECK_FALSE(Test.Editor.GetScriptsState().bIsStale);

		SUBCASE("A file that is older than it was, as one that was copied over it")
		{
			MakeOlder(Test.GetSource("Door.h"));
		}
		SUBCASE("A file of another size and the same time")
		{
			const std::filesystem::file_time_type Time = std::filesystem::last_write_time(Test.GetSource("Door.h"));
			std::string Error;
			REQUIRE_MESSAGE(FFileHelper::SaveStringToFile("#pragma once\n\n", Test.GetSource("Door.h"), Error), Error);
			std::filesystem::last_write_time(Test.GetSource("Door.h"), Time);
		}
		SUBCASE("A file that is gone, with none left")
		{
			std::filesystem::remove(Test.GetSource("Door.h"));
		}
		// What another program does is found when a command asks.
		CHECK_FALSE(Test.Editor.GetScriptsState().bIsStale);
		const FCommandResult Listed = Test.Editor.ExecuteCommand("Script.List", ParseTestJson("{}"));
		REQUIRE(Listed.HasSucceeded());
		CHECK(Listed.GetValue().FindMember("Stale")->GetBoolean());
		CHECK(Test.GetStatusMember("Stale") == "true");
		CHECK(Test.Editor.GetScriptsState().bIsStale);
		CHECK(Test.FindProblems().empty());
	}

	TEST_CASE("The scripts are stale once one of several files that they were built from is deleted with Script.Delete")
	{
		FScriptBuildCommandTest Test;
		Test.Ask("Script.Write", R"({"File": "Source/New.cpp", "Text": ""})");
		Test.BuildAndLoad("First");
		REQUIRE(Test.GetStatusMember("Stale") == "false");
		const FFileStamp Before = FFileStamp::Read(Test.GetSource("Door.h"));

		Test.Ask("Script.Delete", R"({"File": "Source/New.cpp"})");

		CHECK(Test.Editor.GetScriptsState() == FScriptsState{true, true});
		CHECK(Test.GetStatusMember("Stale") == "true");
		CHECK(FFileStamp::Read(Test.GetSource("Door.h")) == Before);
	}

	TEST_CASE("Script.GetStatus finds what another program did to the files, also where nothing asked before it")
	{
		FScriptBuildCommandTest Test;
		Test.BuildAndLoad("First");
		MakeOlder(Test.GetSource("Door.h"));
		CHECK_FALSE(Test.Editor.GetScriptsState().bIsStale);

		CHECK(Test.GetStatusMember("Stale") == "true");

		CHECK(Test.Editor.GetScriptsState().bIsStale);
	}

	TEST_CASE("Scripts that stay because the new ones cannot be loaded are stale, also where nothing is written after")
	{
		FScriptBuildCommandTest Test;
		Test.BuildAndLoad("First");
		REQUIRE(Test.GetStatusMember("Stale") == "false");
		Test.Ask("Script.Write", R"({"File": "Source/New.h", "Text": "#pragma once\n"})");
		const std::filesystem::path NoLibrary = Test.Build.StageModule("Second");
		SpoilLibrary(NoLibrary);
		Test.PlanCopy(NoLibrary);
		Test.BuildScripts();
		CHECK(Test.GetStatusMember("Stale") == "true");
		Test.Editor.Update();
		CHECK(HasClass(FirstClass));
		CHECK_FALSE(HasClass(SecondClass));
		CHECK_FALSE(Test.Editor.GetScriptLoadError().empty());
		CHECK(Test.GetStatusMember("Stale") == "true");

		// The list of the scripts that stay has stayed with them.
		Test.Ask("Script.Delete", R"({"File": "Source/New.h"})");
		CHECK(Test.GetStatusMember("Stale") == "false");
	}

	TEST_CASE("A source that is written while a build runs is not one that it was built from")
	{
		FScriptBuildCommandTest Test;
		const std::filesystem::path Staged = Test.Build.StageModule("First");
		Test.Build.SetSteps({"Build Sleep 400", "Build Copy " + FFileHelper::PathToUtf8(Staged)});
		REQUIRE(Test.Ask("Script.Build", R"({"WaitSeconds": 0})") == R"({"State":"Building"})");
		Test.Ask("Script.Write", R"({"File": "Source/New.h", "Text": "#pragma once\n"})");
		REQUIRE(Test.Ask("Script.GetStatus", R"({"WaitSeconds": 60})").starts_with(R"({"State":"Succeeded",)"));
		Test.Editor.Update();
		CHECK(Test.GetStatusMember("State") == "\"Loaded\"");
		CHECK(Test.GetStatusMember("Stale") == "true");
	}

	TEST_CASE("The state of the scripts is found at every moment at which it changes, without a command that asks")
	{
		const FScriptBuildTest Other;
		FScriptBuildCommandTest Test;
		std::filesystem::remove(Other.GetProjectDirectory() / "Source" / "Door.h");
		CHECK(Test.Editor.GetScriptsState() == FScriptsState{true, true});
		Test.BuildAndLoad("First");
		CHECK(Test.Editor.GetScriptsState() == FScriptsState{true, false});

		// What another program does to a file is found as a build ends, also one that fails, after which nothing is
		// loaded.
		MakeOlder(Test.GetSource("Door.h"));
		Test.Build.SetSteps({"Build Exit 1"});
		std::string Error;
		const bool bHasStarted = Test.Editor.StartScriptBuild(Error);
		REQUIRE_MESSAGE(bHasStarted, Error);
		CHECK(Test.Editor.GetScriptsState() == FScriptsState{true, false});
		FScriptBuildTest::UpdateUntilEnded(Test.Editor);
		CHECK(Test.Editor.GetScriptsState() == FScriptsState{true, true});

		// The scripts of the project before are loaded until the Update, and are none of this one's.
		Other.OpenIn(Test.Editor);
		CHECK(HasClass(SharedClass));
		CHECK(Test.Editor.GetScriptsState() == FScriptsState{false, true});
		Test.Editor.Update();
		CHECK_FALSE(HasClass(SharedClass));
		CHECK(Test.Editor.GetScriptsState() == FScriptsState{false, false});
		CHECK(Test.Ask("Script.GetStatus") == R"({"State":"NotBuilt","Stale":false})");
	}

	TEST_CASE("The scripts of a project are not those of another whose files are the same")
	{
		const FScriptBuildTest Other;
		FScriptBuildCommandTest Test;
		Test.BuildAndLoad("First");
		const std::filesystem::path Same = Other.GetProjectDirectory() / "Source" / "Door.h";
		REQUIRE(FFileHelper::HaveSameBytes(Same, Test.GetSource("Door.h")));
		std::filesystem::last_write_time(Same, std::filesystem::last_write_time(Test.GetSource("Door.h")));
		Other.OpenIn(Test.Editor);
		CHECK(Test.Editor.GetScriptsState() == FScriptsState{true, true});
		Test.Editor.Update();
		CHECK_FALSE(HasClass(SharedClass));
		CHECK(Test.Editor.GetScriptsState() == FScriptsState{true, true});
	}

	TEST_CASE("A project that is opened again finds what its scripts were built from")
	{
		FScriptBuildCommandTest Test;
		Test.BuildAndLoad("First");
		const std::filesystem::path Built = GetLastBuildDirectory(Test.Build);
		SUBCASE("The files are the same")
		{
			Test.Reopen();
			CHECK(Test.Editor.GetScriptsState() == FScriptsState{true, false});
		}
		SUBCASE("The list is of another library than the one that is there")
		{
			MakeLibraryOlder(Built);
			Test.Reopen();
			CHECK(Test.Editor.GetScriptsState() == FScriptsState{true, true});
		}
		SUBCASE("There is no list")
		{
			REQUIRE(std::filesystem::remove(Built / SourceListName));
			Test.Reopen();
			CHECK(Test.Editor.GetScriptsState() == FScriptsState{true, true});
		}
		CHECK(HasClass(SharedClass));
		CHECK(Test.FindProblems().empty());
	}

	TEST_CASE("A list of the sources that is none is warned about once, and the scripts are taken to be stale")
	{
		FScriptBuildCommandTest Test;
		Test.BuildAndLoad("First");
		const std::filesystem::path List = GetLastBuildDirectory(Test.Build) / SourceListName;
		std::string Text;
		std::string Reason;
		SUBCASE("Another text")
		{
			Text = "Another text.";
			Reason = "the list of the sources is not valid JSON: ";
		}
		SUBCASE("JSON of something else")
		{
			Text = R"({"Format": "WhiteWolfGameModule"})";
			Reason = "this is not a list of the sources of scripts: \"Format\" must be \"WhiteWolfScriptSources\"";
		}
		SUBCASE("Another version")
		{
			Text = R"({"Format": "WhiteWolfScriptSources", "Version": 2})";
			Reason = "\"Version\" must be 1, the version that this build reads";
		}
		SUBCASE("No library")
		{
			Text = R"({"Format": "WhiteWolfScriptSources", "Version": 1, "Library": {"Size": 1}, "Files": []})";
			Reason = "\"Library\" must have a \"Size\" and a \"WriteTimeSeconds\", which are whole numbers, and "
					 "\"Files\" must be an array";
		}
		SUBCASE("A file without a time")
		{
			Text =
				R"({"Format": "WhiteWolfScriptSources", "Version": 1, "Library": {"Size": 1, "WriteTimeSeconds": 1},)"
				R"( "Files": [{"File": "Source/Door.h", "Size": 13}]})";
			Reason = "each of \"Files\" must have a \"File\", which is a string, and a \"Size\" and a "
					 "\"WriteTimeSeconds\", which are whole numbers";
		}
		std::string Error;
		REQUIRE_MESSAGE(FFileHelper::SaveStringToFile(Text, List, Error), Error);
		Test.Reopen();
		CHECK(HasClass(SharedClass));
		const std::vector<std::string> Problems = Test.FindProblems();
		REQUIRE(Problems.size() == 1);
		CHECK(
			Problems[0].starts_with("Warning: The list of the files that the scripts were built from was not read, so "
									"that they are taken to be out of date: " +
				FFileHelper::PathToUtf8(List) + ": " + Reason));
		CHECK(Test.GetStatusMember("Stale") == "true");
		CHECK(Test.FindProblems().size() == 1);
	}

	TEST_CASE("A build whose list of the sources cannot be written has succeeded, with a warning")
	{
		FScriptBuildCommandTest Test;
		const std::filesystem::path List = GetLastBuildDirectory(Test.Build) / SourceListName;
		std::filesystem::create_directories(List);
		Test.BuildAndLoad("First");
		CHECK(HasClass(SharedClass));
		const std::string Beginning =
			"Warning: The list of the files that the scripts were built from was not written, "
			"so that they may be taken to be out of date: cannot ";
		std::vector<std::string> Problems = Test.FindProblems();
		REQUIRE(Problems.size() == 1);
		CHECK(Problems[0].starts_with(Beginning));
		CHECK(Test.GetStatusMember("Stale") == "true");

		// A list that was written before stays, and is that of the same library.
		std::filesystem::remove_all(List);
		Test.BuildAndLoad("First");
		REQUIRE(Test.GetStatusMember("Stale") == "false");
		std::filesystem::path Temporary = List;
		Temporary += FFileHelper::TemporaryFileSuffix;
		std::filesystem::create_directories(Temporary);
		Test.BuildAndLoad("First");
		Problems = Test.FindProblems();
		REQUIRE(Problems.size() == 2);
		CHECK(Problems[1].starts_with(Beginning));
		CHECK(Test.GetStatusMember("Stale") == "false");
	}
}
