#include "Scripts/ScriptBuild.h"

#include "Agent/AgentServer.h"
#include "Core/FileHelper.h"
#include "Editor.h"
#include "Input/Key.h"
#include "Object/Class.h"
#include "Project/Project.h"
#include "Scripting/GameModule.h"
#include "Scripting/GameModuleStamp.h"
#include "Scripts/TestScriptBuilds.h"
#include "TestEditorObjects.h"
#include "TestSupport/FatalErrorException.h"
#include "TestSupport/ScopedLogCapture.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "Ui/Clipboard.h"
#include "Ui/ScopedUiFrame.h"
#include "Ui/TestEditorUi.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <optional>
#include <ostream>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
	/** An editor that has a project with a script open, and builds it with the stand-in for CMake. */
	struct FOpenScriptBuildTest
	{
		FOpenScriptBuildTest()
		{
			Build.OpenIn(Editor);
		}

		/** Begins a build, which has to begin. */
		void Start()
		{
			std::string Error = "what an earlier call left";
			const bool bHasStarted = Editor.StartScriptBuild(Error);
			REQUIRE_MESSAGE(bHasStarted, Error);
			REQUIRE(Editor.GetScriptBuild() != nullptr);
		}

		/** Builds to the end. Returns how it ended. */
		EScriptBuildState Run()
		{
			Start();
			FScriptBuildTest::UpdateUntilEnded(Editor);
			return Editor.GetScriptBuild()->GetState();
		}

		/** Begins a build, which has to be refused with nothing started and nothing written. Returns the reason. */
		std::string FindRefusal()
		{
			const std::filesystem::path Intermediate = Build.GetProjectDirectory() / "Intermediate";
			const FScriptBuild* const LastBuild = Editor.GetScriptBuild();
			std::string Error;
			CHECK_FALSE(Editor.StartScriptBuild(Error));
			CHECK(Editor.GetScriptBuild() == LastBuild);
			CHECK_FALSE(std::filesystem::exists(Intermediate));
			return Error;
		}

		// The editor goes first, and ends the program that runs before the project's directory is removed.
		FScopedEditorTest EditorTest;
		FScriptBuildTest Build;
		FEditor Editor;
	};

	/** A clipboard that notes whether the user interface was being drawn when something was copied to it. */
	class FFrameClipboard final : public IClipboard
	{
	public:
		explicit FFrameClipboard(const FEditor& InEditor)
			: Editor(InEditor)
		{
		}

		std::string GetText() const override
		{
			return std::string();
		}

		void SetText(std::string_view) override
		{
			bWasInUiFrame = Editor.IsInUiFrame();
		}

		std::optional<bool> bWasInUiFrame;

	private:
		const FEditor& Editor;
	};

	const std::vector<std::string> ConfigureAndBuild{"Configure", "Build"};
}

TEST_SUITE("FScriptBuild")
{
	TEST_CASE("A build that succeeds leaves a module that fits the engine, and nothing loads it")
	{
		FOpenScriptBuildTest Test;
		const std::filesystem::path Staged = Test.Build.StageModule("First");
		Test.Build.SetSteps({"Configure Print CMake Warning: an old policy",
			"Build Log Door.h(3): warning C4100: 'Speed': not used",
			"Build Copy " + FFileHelper::PathToUtf8(Staged)});
		const uint64 Revision = WClass::GetRegistryRevision();
		CHECK(Test.Editor.GetScriptBuild() == nullptr);
		Test.Editor.Update();

		Test.Start();
		const FScriptBuild& Build = *Test.Editor.GetScriptBuild();
		CHECK((Build.GetState() == EScriptBuildState::Configuring));
		CHECK(Build.IsRunning());
		CHECK(Build.GetDiagnostics().empty());
		CHECK(Build.GetLog().empty());
		FScriptBuildTest::UpdateUntilEnded(Test.Editor);

		CHECK((Build.GetState() == EScriptBuildState::Succeeded));
		CHECK(Test.Build.ReadRuns() == ConfigureAndBuild);
		REQUIRE(Build.GetDiagnostics().size() == 2);
		CHECK(Build.GetDiagnostics()[0].Message == "an old policy");
		CHECK(Build.GetDiagnostics()[1].Code == "C4100");
		CHECK(Build.GetLog() == "Door.h(3): warning C4100: 'Speed': not used\n");

		std::string Error;
		const bool bFits = FGameModule::CheckBuild(Build.GetBuiltDirectory(), nullptr, Error);
		CHECK_MESSAGE(bFits, Error);
		const std::optional<FGameModuleStamp> Stamp =
			FGameModuleStamp::LoadFromFile(Build.GetBuiltDirectory() / FGameModuleStamp::FileName, Error);
		REQUIRE_MESSAGE(Stamp.has_value(), Error);
		CHECK(FFileHelper::PathFromUtf8(Stamp->SourceDirectory) == Test.Build.GetProjectDirectory() / "Source");

		// The build stays what the editor knows of its scripts, and its classes are not there.
		Test.Editor.Update();
		CHECK(Test.Editor.GetScriptBuild() == &Build);
		CHECK((Build.GetState() == EScriptBuildState::Succeeded));
		CHECK(WClass::GetRegistryRevision() == Revision);
		REQUIRE_FALSE(Stamp->Classes.empty());
		CHECK(WClass::FindByName(Stamp->Classes.front()) == nullptr);
	}

	TEST_CASE("A build that fails has the errors of its log, and another begins after it")
	{
		FOpenScriptBuildTest Test;
		const std::string Door = FFileHelper::PathToUtf8(Test.Build.GetProjectDirectory()) + "/Source/Дверь.h";
		Test.Build.SetSteps({"Build Log " + Door + "(3,7): error C2065: 'Open'", "Build Exit 1"});

		CHECK((Test.Run() == EScriptBuildState::Failed));
		const FScriptBuild& Build = *Test.Editor.GetScriptBuild();
		CHECK_FALSE(Build.IsRunning());
		CHECK(Test.Build.ReadRuns() == ConfigureAndBuild);
		CHECK(Build.GetLog() == Door + "(3,7): error C2065: 'Open'\n");
		const std::vector<FBuildDiagnostic> Expected{
			{"Source/Дверь.h", 3, 7, EBuildDiagnosticSeverity::Error, "C2065", "'Open'"}};
		CHECK((Build.GetDiagnostics() == Expected));

		Test.Build.SetSteps({});
		CHECK((Test.Run() == EScriptBuildState::Succeeded));
		CHECK(Test.Editor.GetScriptBuild()->GetDiagnostics().empty());
	}

	TEST_CASE("A build that ends before it has written a log says what was printed, and not what the last log says")
	{
		FOpenScriptBuildTest Test;
		Test.Build.SetSteps({"Build Log Door.h(3): error C1: an old error", "Build Exit 1"});
		REQUIRE((Test.Run() == EScriptBuildState::Failed));

		Test.Build.SetSteps({"Build Print there is no MSBuild", "Build Exit 7"});
		CHECK((Test.Run() == EScriptBuildState::Failed));
		REQUIRE(Test.Editor.GetScriptBuild()->GetDiagnostics().size() == 1);
		CHECK(Test.Editor.GetScriptBuild()->GetDiagnostics()[0].Message ==
			"the program ended with the exit code 7; the last that it wrote:\nthere is no MSBuild");
	}

	TEST_CASE("Each build gives its compiler a server of its own")
	{
		FOpenScriptBuildTest Test;
		Test.Build.SetDescriptionValue("CompilerId", "MSVC");
		Test.Build.SetSteps({"Build LogVariable _MSPDBSRV_ENDPOINT_"});
		REQUIRE((Test.Run() == EScriptBuildState::Succeeded));
		const std::string First = Test.Editor.GetScriptBuild()->GetLog();
		REQUIRE((Test.Run() == EScriptBuildState::Succeeded));
		const std::string Second = Test.Editor.GetScriptBuild()->GetLog();
		CHECK(First.starts_with("WhiteWolf-"));
		CHECK(Second.starts_with("WhiteWolf-"));
		CHECK(First != Second);
	}

	TEST_CASE("A configure that fails ends the build, and the next build configures again without what CMake kept")
	{
		FOpenScriptBuildTest Test;
		Test.Build.SetSteps({"Configure Print CMake Error: no compiler", "Configure Exit 1"});
		CHECK((Test.Run() == EScriptBuildState::Failed));
		CHECK(Test.Build.ReadRuns() == std::vector<std::string>{"Configure"});
		REQUIRE(Test.Editor.GetScriptBuild()->GetDiagnostics().size() == 1);
		CHECK(Test.Editor.GetScriptBuild()->GetDiagnostics()[0].Message == "no compiler");
		CHECK(Test.Editor.GetScriptBuild()->GetLog() == "CMake Error: no compiler\n");

		Test.Build.SetSteps({});
		CHECK((Test.Run() == EScriptBuildState::Succeeded));
		CHECK(Test.Build.ReadRuns() == std::vector<std::string>{"Configure", "Configure", "Build"});
	}

	TEST_CASE("Update waits for no program")
	{
		// The program sleeps for so long that an Update which waited for it would find it ended.
		FOpenScriptBuildTest Test;
		Test.Build.SetSteps({"Configure Sleep 20000"});
		Test.Start();

		for (int32 Count = 0; Count < 3; ++Count)
		{
			Test.Editor.Update();
			CHECK((Test.Editor.GetScriptBuild()->GetState() == EScriptBuildState::Configuring));
		}
	}

	TEST_CASE("A build that takes too long is ended with its program, and is the last result")
	{
		CHECK(FScriptBuild::TimeLimitSeconds == 1800.0);
		FOpenScriptBuildTest Test;
		Test.Build.SetSteps({"Configure Print CMake Warning: an old policy", "Configure Append 1200"});
		Test.Editor.SetScriptBuildDescription(Test.Build.GetDescriptionFile(), 0.001);
		Test.Start();
		const FScriptBuild& Build = *Test.Editor.GetScriptBuild();
		Test.Build.WaitForAppending();
		CHECK((Build.GetState() == EScriptBuildState::Configuring));
		Test.Editor.Update();

		CHECK((Build.GetState() == EScriptBuildState::TimedOut));
		CHECK_FALSE(Build.IsRunning());
		CHECK(Test.Build.HasStoppedAppending());
		CHECK(Build.GetLog() == "CMake Warning: an old policy\n");
		const std::vector<FBuildDiagnostic> Expected{{"", 0, 0, EBuildDiagnosticSeverity::Warning, "", "an old policy"},
			{"",
				0,
				0,
				EBuildDiagnosticSeverity::Error,
				"",
				"the build was ended because it took longer than 0.001 seconds"}};
		CHECK((Build.GetDiagnostics() == Expected));

		Test.Editor.Update();
		CHECK((Build.GetState() == EScriptBuildState::TimedOut));
		CHECK((Build.GetDiagnostics() == Expected));
	}

	TEST_CASE("The end of the editor ends a build that runs, with its program")
	{
		const FScopedEditorTest EditorTest;
		const FScriptBuildTest Build;
		Build.SetSteps({"Configure Append 1200"});
		{
			FEditor Editor;
			Build.OpenIn(Editor);
			std::string Error;
			const bool bHasStarted = Editor.StartScriptBuild(Error);
			REQUIRE_MESSAGE(bHasStarted, Error);
			Build.WaitForAppending();
		}
		CHECK(Build.HasStoppedAppending());
	}

	TEST_CASE("A project that is opened ends the build of the one before, which is forgotten")
	{
		FOpenScriptBuildTest Test;
		Test.Build.SetSteps({"Configure Append 1200"});
		Test.Start();
		Test.Build.WaitForAppending();
		const FScopedTempDirectory Directory;
		std::string Error;
		std::optional<FProject> Other = FProject::Create(Directory.GetPath() / "Other", "Other", Error);
		REQUIRE_MESSAGE(Other.has_value(), Error);

		Test.Editor.SetProject(std::move(*Other));

		CHECK(Test.Editor.GetScriptBuild() == nullptr);
		CHECK(Test.Build.HasStoppedAppending());
	}

	TEST_CASE("A build is configured again only where what the configure was given has changed")
	{
		FOpenScriptBuildTest Test;
		Test.Build.SetSteps({});
		REQUIRE((Test.Run() == EScriptBuildState::Succeeded));
		std::vector<std::string> Expected{"Configure", "Build"};
		REQUIRE(Test.Build.ReadRuns() == Expected);

		// Nothing has changed: the build begins with the compiler.
		Test.Start();
		CHECK((Test.Editor.GetScriptBuild()->GetState() == EScriptBuildState::Building));
		FScriptBuildTest::UpdateUntilEnded(Test.Editor);
		CHECK((Test.Editor.GetScriptBuild()->GetState() == EScriptBuildState::Succeeded));
		Expected.push_back("Build");
		CHECK(Test.Build.ReadRuns() == Expected);

		// A value of GameModule.json that no argument has.
		Test.Build.SetDescriptionValue("CompilerVersion", "99.0");
		CHECK((Test.Run() == EScriptBuildState::Succeeded));
		Expected.insert(Expected.end(), {"Configure", "Build"});
		CHECK(Test.Build.ReadRuns() == Expected);

		// The directories of the sources and of the build, which a project that is moved takes with it.
		Test.Build.MoveProject(Test.Editor);
		CHECK((Test.Run() == EScriptBuildState::Succeeded));
		Expected.insert(Expected.end(), {"Configure", "Build"});
		CHECK(Test.Build.ReadRuns() == Expected);

		// The cache that a person has removed.
		std::filesystem::remove(Test.Build.GetScriptsDirectory() / "Build" / "CMakeCache.txt");
		CHECK((Test.Run() == EScriptBuildState::Succeeded));
		Expected.insert(Expected.end(), {"Configure", "Build"});
		CHECK(Test.Build.ReadRuns() == Expected);
	}

	TEST_CASE("A build is refused without a project, without a script and while another runs")
	{
		const FScopedEditorTest EditorTest;
		FEditor Empty;
		std::string Error;
		CHECK_FALSE(Empty.StartScriptBuild(Error));
		CHECK(Error == "no project is open, so there are no scripts to build");
		CHECK(Empty.GetScriptBuild() == nullptr);

		FOpenScriptBuildTest Test;
		const std::filesystem::path Source = Test.Build.GetProjectDirectory() / "Source";
		const std::string NoScripts =
			"the project has no scripts: there is no .h and no .cpp file in '" + FFileHelper::PathToUtf8(Source) + "'";
		std::filesystem::rename(Source / "Door.h", Source / "Door.txt");
		std::filesystem::create_directory(Source / "Folder.cpp");
		CHECK(Test.FindRefusal() == NoScripts);
		std::filesystem::remove_all(Source);
		CHECK(Test.FindRefusal() == NoScripts);

		// One script is enough, in any folder.
		std::filesystem::create_directories(Source / "Doors" / "Big");
		REQUIRE(FFileHelper::SaveStringToFile("", Source / "Doors" / "Big" / "Door.cpp", Error));
		Test.Build.SetSteps({"Configure Sleep 20000"});
		Test.Start();
		const FScriptBuild* const Running = Test.Editor.GetScriptBuild();
		CHECK_FALSE(Test.Editor.StartScriptBuild(Error));
		CHECK(Error == "the scripts are being built already");
		CHECK(Test.Editor.GetScriptBuild() == Running);
		CHECK(Running->IsRunning());
	}

	TEST_CASE("A build is refused where the engine's build has left nothing that can be read")
	{
		FOpenScriptBuildTest Test;
		const std::string File = FFileHelper::PathToUtf8(Test.Build.GetDescriptionFile());
		Test.Build.SetDescriptionValue("Format", "Another");
		CHECK(Test.FindRefusal() ==
			File +
				": this does not say what a game module is built with: \"Format\" must be "
				"\"WhiteWolfGameModuleBuild\"");

		std::filesystem::remove(Test.Build.GetDescriptionFile());
		CHECK(Test.FindRefusal() == "cannot open '" + File + "' for reading");
	}

	TEST_CASE("A build is refused where what the engine was built with is not there any more")
	{
		const FScopedTempDirectory Directory;
		const std::string Gone = FFileHelper::PathToUtf8(Directory.GetPath() / "Gone");
		const std::string There = FFileHelper::PathToUtf8(Directory.GetPath());
		{
			FOpenScriptBuildTest Test;
			Test.Build.SetDescriptionValue("CMake", Gone);
			CHECK(
				Test.FindRefusal() == "the CMake that the engine was built with is not there any more: '" + Gone + "'");
		}
		{
			FOpenScriptBuildTest Test;
			Test.Build.SetDescriptionValue("EngineSourceDirectory", Gone);
			CHECK(Test.FindRefusal() ==
				"the sources that the engine was built from are not there any more: '" + Gone + "'");
		}
		{
			FOpenScriptBuildTest Test;
			Test.Build.SetDescriptionValue("CxxCompiler", Gone);
			CHECK(Test.FindRefusal() ==
				"the compiler that the engine was built with is not there any more: '" + Gone + "'");
		}
		{
			FOpenScriptBuildTest Test;
			Test.Build.SetDescriptionValue("Generator", "Visual Studio 17 2022");
			Test.Build.SetDescriptionValue("GeneratorInstance", Gone);
			CHECK(Test.FindRefusal() ==
				"the Visual Studio that the engine was built with is not there any more: '" + Gone + "'");

			// CMake takes the version of an instance after its path, and no other generator has an instance.
			Test.Build.SetDescriptionValue("GeneratorInstance", There + ",version=17.6.33723.286");
			Test.Start();
			FScriptBuildTest::UpdateUntilEnded(Test.Editor);
			Test.Build.SetDescriptionValue("GeneratorInstance", Gone);
			Test.Build.SetDescriptionValue("Generator", "Ninja");
			Test.Start();
			FScriptBuildTest::UpdateUntilEnded(Test.Editor);
		}
	}

	TEST_CASE("A build whose directory or whose program the system refuses is refused, and the last result stays")
	{
		FOpenScriptBuildTest Test;
		Test.Build.SetSteps({});
		REQUIRE((Test.Run() == EScriptBuildState::Succeeded));
		const FScriptBuild* const LastBuild = Test.Editor.GetScriptBuild();

		// A file that is there and is no program.
		const std::string NoProgram = FFileHelper::PathToUtf8(Test.Build.GetProjectDirectory() / "Source" / "Door.h");
		Test.Build.SetDescriptionValue("CMake", NoProgram);
		std::string Error;
		CHECK_FALSE(Test.Editor.StartScriptBuild(Error));
		CHECK(Error.starts_with("cannot start the program '" + NoProgram + "': "));
		CHECK(Test.Editor.GetScriptBuild() == LastBuild);
		CHECK((LastBuild->GetState() == EScriptBuildState::Succeeded));

		std::filesystem::remove_all(Test.Build.GetProjectDirectory() / "Intermediate");
		REQUIRE(FFileHelper::SaveStringToFile("", Test.Build.GetProjectDirectory() / "Intermediate", Error));
		CHECK_FALSE(Test.Editor.StartScriptBuild(Error));
		CHECK(Error.starts_with(
			"cannot make the directory '" + FFileHelper::PathToUtf8(Test.Build.GetScriptsDirectory()) + "': "));
		CHECK(Test.Editor.GetScriptBuild() == LastBuild);
	}

	TEST_CASE("A build whose second program cannot be started has failed with the reason, and stays configured")
	{
		// With Visual Studio, what the build prints goes to a file of its own, whose place a folder has here.
		FOpenScriptBuildTest Test;
		Test.Build.SetDescriptionValue("Generator", "Visual Studio 17 2022");
		Test.Build.SetDescriptionValue("GeneratorInstance", FFileHelper::PathToUtf8(Test.Build.GetProjectDirectory()));
		const std::filesystem::path Folder = Test.Build.GetScriptsDirectory() / "BuildOutput.log";
		std::filesystem::create_directories(Folder);

		CHECK((Test.Run() == EScriptBuildState::Failed));
		CHECK(Test.Build.ReadRuns() == std::vector<std::string>{"Configure"});
		REQUIRE(Test.Editor.GetScriptBuild()->GetDiagnostics().size() == 1);
		CHECK((Test.Editor.GetScriptBuild()->GetDiagnostics()[0].Severity == EBuildDiagnosticSeverity::Error));
		CHECK(Test.Editor.GetScriptBuild()->GetDiagnostics()[0].Message.starts_with("cannot start the program '"));

		std::filesystem::remove(Folder);
		CHECK((Test.Run() == EScriptBuildState::Succeeded));
		CHECK(Test.Build.ReadRuns() == ConfigureAndBuild);
	}

#if defined(_WIN32)
	TEST_CASE("A build is refused while another program keeps the log of the build before from being removed")
	{
		FOpenScriptBuildTest Test;
		Test.Build.SetSteps({"Build Log nothing is wrong"});
		REQUIRE((Test.Run() == EScriptBuildState::Succeeded));
		const std::filesystem::path Log = Test.Build.GetScriptsDirectory() / "Build.log";
		std::string Error;
		{
			const std::ifstream Reader(Log);
			REQUIRE(Reader.is_open());
			CHECK_FALSE(Test.Editor.StartScriptBuild(Error));
		}
		CHECK(Error.starts_with("cannot remove '" + FFileHelper::PathToUtf8(Log) + "': "));
		CHECK(Test.Build.ReadRuns() == ConfigureAndBuild);
		CHECK((Test.Run() == EScriptBuildState::Succeeded));
	}
#endif

	TEST_CASE("Update is a fatal error while the user interface is drawn")
	{
		const FScopedEditorTest EditorTest;
		const FScopedLogCapture Capture;
		FEditor Editor;
		CHECK_FALSE(Editor.IsInUiFrame());
		{
			const FScopedUiFrame Frame(Editor);
			CHECK(Editor.IsInUiFrame());
			CHECK_THROWS_AS(Editor.Update(), FFatalErrorException);
			CHECK_THROWS_AS(FScopedUiFrame{Editor}, FFatalErrorException);
			CHECK(Editor.IsInUiFrame());
		}
		CHECK_FALSE(Editor.IsInUiFrame());
		Editor.Update();
	}

	TEST_CASE("The user interface says that it is drawn, for as long as it is")
	{
		FEditorUiTest Test;
		FFrameClipboard Clipboard(Test.Editor);
		Test.Ui->SetClipboard(&Clipboard);
		const int64 Door = Test.Editor.GetScene().CreateEntity("Door")->GetId();
		Test.Editor.SetSelection({Door});

		Test.PressKey(EKey::C, {EKey::LeftControl});

		Test.Ui->SetClipboard(nullptr);
		REQUIRE(Clipboard.bWasInUiFrame.has_value());
		CHECK(*Clipboard.bWasInUiFrame);
		CHECK_FALSE(Test.Editor.IsInUiFrame());
	}

	TEST_CASE("A frame of a test of the user interface and a message of an agent advance a build")
	{
		// A build that may take no time is ended by the first Update, whatever its program does.
		{
			const FScriptBuildTest Build;
			FEditorUiTest Test;
			Build.OpenIn(Test.Editor);
			Build.SetSteps({"Configure Sleep 20000"});
			Test.Editor.SetScriptBuildDescription(Build.GetDescriptionFile(), 0.0);
			std::string Error;
			const bool bHasStarted = Test.Editor.StartScriptBuild(Error);
			REQUIRE_MESSAGE(bHasStarted, Error);
			REQUIRE(Test.Editor.GetScriptBuild()->IsRunning());
			Test.DrawFrame();
			CHECK((Test.Editor.GetScriptBuild()->GetState() == EScriptBuildState::TimedOut));
		}
		{
			FOpenScriptBuildTest Test;
			Test.Build.SetSteps({"Configure Sleep 20000"});
			Test.Editor.SetScriptBuildDescription(Test.Build.GetDescriptionFile(), 0.0);
			Test.Start();
			FAgentServer Server(Test.Editor);
			std::istringstream NoMessage("\n");
			std::ostringstream Output;
			Server.Run(NoMessage, Output);
			CHECK(Test.Editor.GetScriptBuild()->IsRunning());

			std::istringstream Message(R"({"jsonrpc":"2.0","id":1,"method":"ping"})");
			Server.Run(Message, Output);
			CHECK((Test.Editor.GetScriptBuild()->GetState() == EScriptBuildState::TimedOut));
			CHECK_FALSE(Output.str().empty());
		}
	}
}
