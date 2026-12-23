#include "Scripts/ScriptBuildCommands.h"

#include "Core/FileHelper.h"
#include "Project/Project.h"
#include "Scripts/ScriptBuildDescription.h"

#include <algorithm>
#include <format>
#include <optional>
#include <random>
#include <system_error>
#include <vector>

namespace
{
	/** How CMake identifies the compiler of Visual Studio. */
	constexpr std::string_view MsvcCompilerId = "MSVC";

	/** Returns a path as CMake writes one, with forward slashes: it takes a backslash for the start of an escape. */
	std::string ToCMakePath(const std::filesystem::path& Path)
	{
		const std::optional<std::string> Text = FFileHelper::ConvertPathToUtf8(Path);
		// A path that no text can hold names nothing for CMake either, which then says so.
		return Text.has_value() ? *Text : FFileHelper::PathToUtf8(Path);
	}

	/**
	 * Returns a directory of a project as a whole path. A project that was opened by a relative path has one, and the
	 * programs begin in a directory of their own. Where the system does not say what the working directory is, it is
	 * the relative path, which FProcess refuses.
	 */
	std::filesystem::path MakeWhole(const std::filesystem::path& Directory)
	{
		std::error_code ErrorCode;
		const std::filesystem::path Whole = std::filesystem::absolute(Directory, ErrorCode);
		return ErrorCode ? Directory : Whole;
	}

	/** Returns the directory that has a directory of what was built for each configuration. */
	std::filesystem::path GetOutputDirectory(const FProject& Project)
	{
		return MakeWhole(Project.GetIntermediateDirectory()) / "Scripts" / "Binaries";
	}

	bool IsVisualStudio(const FScriptBuildDescription& Description)
	{
		return Description.Generator.starts_with("Visual Studio ");
	}

	/** Returns whether the generator is told the configuration by the build, and not by the configure. */
	bool HasSeveralConfigurations(const FScriptBuildDescription& Description)
	{
		return IsVisualStudio(Description) || Description.Generator == "Ninja Multi-Config";
	}

	/** Returns the arguments of the configure. */
	std::vector<std::string> MakeConfigureArguments(const FScriptBuildDescription& Description,
		const std::filesystem::path& SourceDirectory,
		const std::filesystem::path& BuildDirectory,
		const std::filesystem::path& OutputDirectory)
	{
		std::vector<std::string> Arguments = {"-S",
			ToCMakePath(Description.EngineSourceDirectory / "CMake" / "GameModule"),
			"-B",
			ToCMakePath(BuildDirectory),
			"-G",
			Description.Generator};
		if (!Description.GeneratorPlatform.empty())
		{
			Arguments.insert(Arguments.end(), {"-A", Description.GeneratorPlatform});
		}
		if (!Description.GeneratorToolset.empty())
		{
			Arguments.insert(Arguments.end(), {"-T", Description.GeneratorToolset});
		}
		if (!Description.GeneratorInstance.empty())
		{
			Arguments.push_back("-DCMAKE_GENERATOR_INSTANCE=" + Description.GeneratorInstance);
		}
		// Visual Studio finds its compiler and MSBuild by the instance and the toolset. Another generator is told
		// them, as the ones that it would find along the PATH may be others than the engine's.
		if (!IsVisualStudio(Description))
		{
			Arguments.push_back("-DCMAKE_MAKE_PROGRAM=" + ToCMakePath(Description.MakeProgram));
			Arguments.push_back("-DCMAKE_CXX_COMPILER=" + ToCMakePath(Description.CxxCompiler));
		}
		if (!HasSeveralConfigurations(Description))
		{
			Arguments.push_back("-DCMAKE_BUILD_TYPE=" + Description.Configuration);
		}
		Arguments.push_back("-DWW_GAME_MODULE_BUILD=" + ToCMakePath(Description.File));
		Arguments.push_back("-DWW_GAME_SOURCE_DIRECTORY=" + ToCMakePath(SourceDirectory));
		Arguments.push_back("-DWW_GAME_OUTPUT_DIRECTORY=" + ToCMakePath(OutputDirectory));
		return Arguments;
	}
}

FScriptBuildCommands FScriptBuildCommands::Make(
	const FScriptBuildDescription& Description, const FProject& Project, std::string_view CompilerServerName)
{
	const auto IsForServerName = [](char Character)
	{
		return (Character >= 'a' && Character <= 'z') || (Character >= 'A' && Character <= 'Z') ||
			(Character >= '0' && Character <= '9') || Character == '-';
	};
	WW_CHECKF(!CompilerServerName.empty() && std::ranges::all_of(CompilerServerName, IsForServerName),
		"The server of a build cannot be called \"{}\"",
		CompilerServerName);

	const std::filesystem::path ScriptsDirectory = MakeWhole(Project.GetIntermediateDirectory()) / "Scripts";
	const std::filesystem::path SourceDirectory = MakeWhole(Project.GetSourceDirectory());

	FScriptBuildCommands Commands;
	Commands.BuildDirectory = ScriptsDirectory / "Build";
	Commands.BuiltDirectory = GetBuiltDirectory(Description, Project);
	Commands.BuildLogFile = ScriptsDirectory / "Build.log";

	Commands.Configure.Executable = Description.CMake;
	Commands.Configure.WorkingDirectory = ScriptsDirectory;
	Commands.Configure.OutputFile = ScriptsDirectory / "Configure.log";
	Commands.Configure.Arguments =
		MakeConfigureArguments(Description, SourceDirectory, Commands.BuildDirectory, GetOutputDirectory(Project));

	Commands.Build.Executable = Description.CMake;
	Commands.Build.WorkingDirectory = ScriptsDirectory;
	Commands.Build.OutputFile = Commands.BuildLogFile;
	Commands.Build.Arguments = {"--build", ToCMakePath(Commands.BuildDirectory), "--config", Description.Configuration};
	if (IsVisualStudio(Description))
	{
		// What MSBuild prints is in the code page of the console, in which letters of other languages are lost, so it
		// is told to write the log itself. None of its programs is to wait for another build when this one is done.
		Commands.Build.OutputFile = ScriptsDirectory / "BuildOutput.log";
		Commands.Build.Arguments.insert(Commands.Build.Arguments.end(),
			{"--",
				"/nodeReuse:false",
				"/nologo",
				"/verbosity:minimal",
				std::format("-flp:LogFile={};Encoding=UTF-8;Verbosity=minimal",
					FFileHelper::PathToUtf8(Commands.BuildLogFile))});
	}

	if (Description.CompilerId == MsvcCompilerId)
	{
		// The messages of the compiler in English, whatever the language of the machine, and the build's own server of
		// program databases. Both programs start the compiler.
		Commands.Configure.EnvironmentVariables = {
			{"VSLANG", "1033"}, {"_MSPDBSRV_ENDPOINT_", std::string(CompilerServerName)}};
		Commands.Build.EnvironmentVariables = Commands.Configure.EnvironmentVariables;
	}
	return Commands;
}

std::filesystem::path FScriptBuildCommands::GetBuiltDirectory(
	const FScriptBuildDescription& Description, const FProject& Project)
{
	return GetOutputDirectory(Project) / FFileHelper::PathFromUtf8(Description.Configuration);
}

std::string FScriptBuildCommands::MakeCompilerServerName()
{
	static uint32 BuildCount = 0;
	std::random_device RandomDevice;
	return std::format("WhiteWolf-{:08x}{:08x}-{}", RandomDevice(), RandomDevice(), ++BuildCount);
}
