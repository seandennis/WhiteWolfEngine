#include "Scripts/ScriptBuildCommands.h"

#include "Core/FileHelper.h"
#include "Project/Project.h"
#include "Scripts/ScriptBuildDescription.h"
#include "TestSupport/FatalErrorException.h"
#include "TestSupport/ScopedLogCapture.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "TestSupport/ScopedWorkingDirectory.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
	using FVariables = std::vector<std::pair<std::string, std::string>>;

	/** A project in a temporary directory, in a folder of letters of another language, and an engine beside it. */
	class FScriptCommandsTest
	{
	public:
		FScriptCommandsTest()
		{
			std::string Error;
			Project = FProject::Create(Directory.GetPath() / FFileHelper::PathFromUtf8("Башня"), "Tower", Error);
			REQUIRE_MESSAGE(Project.has_value(), Error);

			Description.File = Directory.GetPath() / "Engine" / "GameModule.json";
			Description.CMake = Directory.GetPath() / "cmake.exe";
			Description.Generator = "Visual Studio 17 2022";
			Description.GeneratorPlatform = "x64";
			Description.GeneratorInstance = "C:/Visual Studio";
			Description.MakeProgram = Directory.GetPath() / "make.exe";
			Description.CxxCompiler = Directory.GetPath() / "cl.exe";
			Description.CompilerId = "MSVC";
			Description.Configuration = "Release";
			Description.EngineSourceDirectory = Directory.GetPath() / "Sources";
		}

		FScriptBuildCommands Make() const
		{
			return FScriptBuildCommands::Make(Description, *Project, "Server-1");
		}

		/** Returns the text of a path below the temporary directory with forward slashes, as CMake takes it. */
		std::string GetPathText(std::string_view Below) const
		{
			return *FFileHelper::ConvertPathToUtf8(Directory.GetPath() / FFileHelper::PathFromUtf8(Below));
		}

		std::filesystem::path GetScriptsDirectory() const
		{
			return Project->GetDirectory() / "Intermediate" / "Scripts";
		}

		FScopedTempDirectory Directory;
		std::optional<FProject> Project;
		FScriptBuildDescription Description;
	};

	/** Returns a path as text, which a failed check can print whatever its letters are. */
	std::string ToText(const std::filesystem::path& Path)
	{
		return FFileHelper::PathToUtf8(Path);
	}

	bool HasArgument(const std::vector<std::string>& Arguments, std::string_view Argument)
	{
		return std::ranges::find(Arguments, Argument) != Arguments.end();
	}

	/** Returns whether an argument begins with a text. */
	bool HasArgumentLike(const std::vector<std::string>& Arguments, std::string_view Beginning)
	{
		const auto BeginsSo = [Beginning](const std::string& Argument)
		{
			return Argument.starts_with(Beginning);
		};
		return std::ranges::any_of(Arguments, BeginsSo);
	}
}

TEST_SUITE("FScriptBuildCommands")
{
	TEST_CASE("Everything that the commands write is in the project's intermediate directory")
	{
		const FScriptCommandsTest Test;
		const std::filesystem::path Scripts = Test.GetScriptsDirectory();

		const FScriptBuildCommands Commands = Test.Make();

		CHECK(ToText(Commands.BuildDirectory) == ToText(Scripts / "Build"));
		CHECK(ToText(Commands.BuiltDirectory) == ToText(Scripts / "Binaries" / "Release"));
		CHECK(ToText(FScriptBuildCommands::GetBuiltDirectory(Test.Description, *Test.Project)) ==
			ToText(Commands.BuiltDirectory));
		CHECK(ToText(Commands.BuildLogFile) == ToText(Scripts / "Build.log"));
		CHECK(ToText(Commands.Configure.Executable) == ToText(Test.Description.CMake));
		CHECK(ToText(Commands.Configure.WorkingDirectory) == ToText(Scripts));
		CHECK(ToText(Commands.Configure.OutputFile) == ToText(Scripts / "Configure.log"));
		CHECK(ToText(Commands.Build.Executable) == ToText(Test.Description.CMake));
		CHECK(ToText(Commands.Build.WorkingDirectory) == ToText(Scripts));
		CHECK(ToText(Commands.Build.OutputFile) == ToText(Scripts / "BuildOutput.log"));
		// Making them makes nothing else.
		CHECK_FALSE(std::filesystem::exists(Test.Project->GetIntermediateDirectory()));
	}

	TEST_CASE("Visual Studio is configured by its instance and platform, and finds its compiler by them")
	{
		const FScriptCommandsTest Test;

		const std::vector<std::string> Expected = {"-S",
			Test.GetPathText("Sources/CMake/GameModule"),
			"-B",
			Test.GetPathText("Башня/Intermediate/Scripts/Build"),
			"-G",
			"Visual Studio 17 2022",
			"-A",
			"x64",
			"-DCMAKE_GENERATOR_INSTANCE=C:/Visual Studio",
			"-DWW_GAME_MODULE_BUILD=" + Test.GetPathText("Engine/GameModule.json"),
			"-DWW_GAME_SOURCE_DIRECTORY=" + Test.GetPathText("Башня/Source"),
			"-DWW_GAME_OUTPUT_DIRECTORY=" + Test.GetPathText("Башня/Intermediate/Scripts/Binaries")};
		CHECK(Test.Make().Configure.Arguments == Expected);
	}

	TEST_CASE("Visual Studio is configured with the engine's toolset where it was given one")
	{
		FScriptCommandsTest Test;
		Test.Description.GeneratorToolset = "v143";

		const std::vector<std::string> Arguments = Test.Make().Configure.Arguments;

		const auto Option = std::ranges::find(Arguments, "-T");
		REQUIRE(Option != Arguments.end());
		REQUIRE(Option + 1 != Arguments.end());
		CHECK(*(Option + 1) == "v143");
	}

	TEST_CASE("Visual Studio builds in the engine's configuration and MSBuild writes the log in UTF-8")
	{
		const FScriptCommandsTest Test;
		const FScriptBuildCommands Commands = Test.Make();

		const std::vector<std::string> Expected = {"--build",
			Test.GetPathText("Башня/Intermediate/Scripts/Build"),
			"--config",
			"Release",
			"--",
			"/nodeReuse:false",
			"/nologo",
			"/verbosity:minimal",
			"-flp:LogFile=" + FFileHelper::PathToUtf8(Commands.BuildLogFile) + ";Encoding=UTF-8;Verbosity=minimal"};
		CHECK(Commands.Build.Arguments == Expected);
	}

	TEST_CASE("Ninja is given the engine's compiler and Ninja, and its output is the log")
	{
		FScriptCommandsTest Test;
		Test.Description.Generator = "Ninja Multi-Config";
		Test.Description.GeneratorPlatform.clear();
		Test.Description.GeneratorInstance.clear();

		const FScriptBuildCommands Commands = Test.Make();

		const std::vector<std::string> ExpectedConfigure = {"-S",
			Test.GetPathText("Sources/CMake/GameModule"),
			"-B",
			Test.GetPathText("Башня/Intermediate/Scripts/Build"),
			"-G",
			"Ninja Multi-Config",
			"-DCMAKE_MAKE_PROGRAM=" + Test.GetPathText("make.exe"),
			"-DCMAKE_CXX_COMPILER=" + Test.GetPathText("cl.exe"),
			"-DWW_GAME_MODULE_BUILD=" + Test.GetPathText("Engine/GameModule.json"),
			"-DWW_GAME_SOURCE_DIRECTORY=" + Test.GetPathText("Башня/Source"),
			"-DWW_GAME_OUTPUT_DIRECTORY=" + Test.GetPathText("Башня/Intermediate/Scripts/Binaries")};
		CHECK(Commands.Configure.Arguments == ExpectedConfigure);
		const std::vector<std::string> ExpectedBuild = {
			"--build", Test.GetPathText("Башня/Intermediate/Scripts/Build"), "--config", "Release"};
		CHECK(Commands.Build.Arguments == ExpectedBuild);
		CHECK(ToText(Commands.Build.OutputFile) == ToText(Commands.BuildLogFile));
	}

	TEST_CASE("Only a generator of one configuration is configured with it")
	{
		FScriptCommandsTest Test;
		CHECK_FALSE(HasArgumentLike(Test.Make().Configure.Arguments, "-DCMAKE_BUILD_TYPE"));

		Test.Description.Generator = "Ninja Multi-Config";
		CHECK_FALSE(HasArgumentLike(Test.Make().Configure.Arguments, "-DCMAKE_BUILD_TYPE"));

		Test.Description.Generator = "Ninja";
		CHECK(HasArgument(Test.Make().Configure.Arguments, "-DCMAKE_BUILD_TYPE=Release"));
	}

	TEST_CASE("MSVC speaks English and has a server of program databases for this build alone")
	{
		FScriptCommandsTest Test;
		const FVariables Expected = {{"VSLANG", "1033"}, {"_MSPDBSRV_ENDPOINT_", "Server-1"}};

		CHECK(Test.Make().Configure.EnvironmentVariables == Expected);
		CHECK(Test.Make().Build.EnvironmentVariables == Expected);

		// Whichever generator starts it, and no other compiler.
		Test.Description.Generator = "Ninja";
		CHECK(Test.Make().Build.EnvironmentVariables == Expected);
		Test.Description.CompilerId = "GNU";
		CHECK(Test.Make().Configure.EnvironmentVariables.empty());
		CHECK(Test.Make().Build.EnvironmentVariables.empty());
	}

	TEST_CASE("Two builds are given two servers, whose names the commands take")
	{
		const FScriptCommandsTest Test;
		const std::string First = FScriptBuildCommands::MakeCompilerServerName();
		const std::string Second = FScriptBuildCommands::MakeCompilerServerName();

		CHECK(First != Second);
		const FScriptBuildCommands Commands = FScriptBuildCommands::Make(Test.Description, *Test.Project, First);
		const FVariables Expected = {{"VSLANG", "1033"}, {"_MSPDBSRV_ENDPOINT_", First}};
		CHECK(Commands.Build.EnvironmentVariables == Expected);
	}

	TEST_CASE("The name of a server that has other characters is a fatal error")
	{
		const FScriptCommandsTest Test;
		const FScopedLogCapture LogCapture;

		for (const std::string_view Name : {"", "Server 1", "Server_1", "Server/1", "Ж"})
		{
			CAPTURE(Name);
			CHECK_THROWS_AS(FScriptBuildCommands::Make(Test.Description, *Test.Project, Name), FFatalErrorException);
		}
		CHECK_NOTHROW(FScriptBuildCommands::Make(Test.Description, *Test.Project, "azAZ09-"));
	}

	TEST_CASE("A project that was opened by a relative path is built by its whole one")
	{
		FScriptCommandsTest Test;
		const FScopedWorkingDirectory WorkingDirectory(Test.Project->GetDirectory());
		std::string Error;
		Test.Project = FProject::Open(Test.Project->GetFile().filename(), Error);
		REQUIRE_MESSAGE(Test.Project.has_value(), Error);

		const FScriptBuildCommands Commands = Test.Make();

		CHECK(Commands.Configure.WorkingDirectory.is_absolute());
		CHECK(Commands.BuildLogFile.is_absolute());
		CHECK(Commands.BuiltDirectory.is_absolute());
		CHECK(ToText(FScriptBuildCommands::GetBuiltDirectory(Test.Description, *Test.Project)) ==
			ToText(Commands.BuiltDirectory));
		CHECK_FALSE(HasArgument(Commands.Configure.Arguments, "-DWW_GAME_SOURCE_DIRECTORY=Source"));
		const std::string WholeSource = *FFileHelper::ConvertPathToUtf8(std::filesystem::current_path() / "Source");
		CHECK(HasArgument(Commands.Configure.Arguments, "-DWW_GAME_SOURCE_DIRECTORY=" + WholeSource));
	}
}
