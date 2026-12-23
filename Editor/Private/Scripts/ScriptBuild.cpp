#include "Scripts/ScriptBuild.h"

#include "Core/FileHelper.h"
#include "Core/Utf8.h"
#include "Platform/Process.h"
#include "Project/Project.h"
#include "Scripts/BuildDiagnostics.h"
#include "Scripts/ScriptBuildCommands.h"
#include "Scripts/ScriptBuildDescription.h"

#include <chrono>
#include <format>
#include <optional>
#include <string_view>
#include <system_error>
#include <utility>

namespace
{
	using FClock = std::chrono::steady_clock;

	constexpr std::string_view ByteOrderMark = "\xEF\xBB\xBF";

	/** What the last configure that succeeded was given, in the directory of CMake's build. */
	constexpr std::string_view ConfigureStampFileName = "GameModule.stamp";

	/** The file that CMake keeps what it was given and found in, and the directory with the rest. */
	constexpr std::string_view CacheFileName = "CMakeCache.txt";
	constexpr std::string_view CacheDirectoryName = "CMakeFiles";

	/** Returns whether a directory or a folder below it has a file that a game module is built from. */
	bool HasSource(const std::filesystem::path& Directory)
	{
		std::error_code Error;
		std::filesystem::recursive_directory_iterator Entry(
			Directory, std::filesystem::directory_options::skip_permission_denied, Error);
		for (; !Error && Entry != std::filesystem::recursive_directory_iterator(); Entry.increment(Error))
		{
			const std::string Extension = FFileHelper::PathToUtf8(Entry->path().extension());
			const bool bIsSource = FFileHelper::IsSameNameIgnoringCase(Extension, ".h") ||
				FFileHelper::IsSameNameIgnoringCase(Extension, ".cpp");
			std::error_code FileError;
			if (bIsSource && Entry->is_regular_file(FileError))
			{
				return true;
			}
		}
		return false;
	}

	/** Checks that what a build runs and reads is there, which its programs would say less plainly. */
	bool AreToolsThere(const FScriptBuildDescription& Description, std::string& OutError)
	{
		std::error_code Error;
		if (!std::filesystem::is_regular_file(Description.CMake, Error))
		{
			OutError = std::format("the CMake that the engine was built with is not there any more: '{}'",
				FFileHelper::PathToUtf8(Description.CMake));
			return false;
		}
		if (!std::filesystem::is_directory(Description.EngineSourceDirectory, Error))
		{
			OutError = std::format("the sources that the engine was built from are not there any more: '{}'",
				FFileHelper::PathToUtf8(Description.EngineSourceDirectory));
			return false;
		}
		// Before the compiler, which is a part of it: what is gone is the whole.
		// The instance may be a path with its version after it, which CMake takes apart.
		const std::string& Instance = Description.GeneratorInstance;
		const std::filesystem::path VisualStudio =
			FFileHelper::PathFromUtf8(std::string_view(Instance).substr(0, Instance.find(",version=")));
		if (Description.UsesVisualStudio() && !std::filesystem::is_directory(VisualStudio, Error))
		{
			OutError = std::format("the Visual Studio that the engine was built with is not there any more: '{}'",
				FFileHelper::PathToUtf8(VisualStudio));
			return false;
		}
		if (!std::filesystem::is_regular_file(Description.CxxCompiler, Error))
		{
			OutError = std::format("the compiler that the engine was built with is not there any more: '{}'",
				FFileHelper::PathToUtf8(Description.CxxCompiler));
			return false;
		}
		return true;
	}

	/** Returns the text of the stamp of a configure: everything that decides what it makes. */
	std::string MakeConfigureStamp(const FProcessDescription& Configure, std::string_view DescriptionText)
	{
		std::string Stamp;
		for (const std::string& Argument : Configure.Arguments)
		{
			Stamp += Argument;
			Stamp += '\n';
		}
		Stamp += DescriptionText;
		return Stamp;
	}

	/** Returns whether CMake's build was configured as a stamp says. */
	bool IsConfigured(const std::filesystem::path& BuildDirectory, const std::string& Stamp)
	{
		std::error_code Error;
		std::string LastStamp;
		std::string LoadError;
		return std::filesystem::is_regular_file(BuildDirectory / CacheFileName, Error) &&
			FFileHelper::LoadFileToString(BuildDirectory / ConfigureStampFileName, LastStamp, LoadError) &&
			LastStamp == Stamp;
	}

	/** Removes a file or a directory, which need not be there. */
	bool RemovePath(const std::filesystem::path& Path, std::string& OutError)
	{
		std::error_code Error;
		std::filesystem::remove_all(Path, Error);
		if (Error)
		{
			OutError =
				std::format("cannot remove '{}': {}", FFileHelper::PathToUtf8(Path), FFileHelper::DescribeError(Error));
			return false;
		}
		return true;
	}

	/** Returns the text of the first of some logs that is there and not empty, as UTF-8, or nothing. */
	std::string ReadLog(const std::vector<std::filesystem::path>& Files)
	{
		for (const std::filesystem::path& File : Files)
		{
			std::string Text;
			std::string Error;
			if (FFileHelper::LoadFileToString(File, Text, Error))
			{
				const std::string_view Log =
					std::string_view(Text).substr(Text.starts_with(ByteOrderMark) ? ByteOrderMark.size() : 0);
				if (!Log.empty())
				{
					return FUtf8::MakeValid(Log);
				}
			}
		}
		return std::string();
	}
}

struct FScriptBuild::FImplementation
{
	FScriptBuildCommands Commands;
	std::filesystem::path ProjectDirectory;

	/** What Build/GameModule.stamp is given once the configure has succeeded. */
	std::string ConfigureStamp;

	double LongestSeconds = 0.0;
	FClock::time_point StartTime;

	/** The program that runs; null once the build has ended. */
	std::unique_ptr<FProcess> Process;

	EScriptBuildState State = EScriptBuildState::Configuring;
	std::string Log;
	std::vector<FBuildDiagnostic> Diagnostics;

	/** Starts one of the two programs. */
	bool StartProgram(EScriptBuildState NewState, std::string& OutError)
	{
		State = NewState;
		Process =
			FProcess::Start(NewState == EScriptBuildState::Configuring ? Commands.Configure : Commands.Build, OutError);
		return Process != nullptr;
	}

	/** Ends the build, with what is wrong if it is for a reason that no log has. */
	void Finish(EScriptBuildState EndState, std::string Message = std::string())
	{
		State = EndState;
		// What the program has left running ends with it.
		Process.reset();
		if (!Message.empty())
		{
			FBuildDiagnostic Diagnostic;
			Diagnostic.Message = std::move(Message);
			Diagnostics.push_back(std::move(Diagnostic));
		}
	}

	/** Reads the log of the program that runs or has ended. */
	void TakeLog()
	{
		// MSBuild writes the log of a build itself, and where it has not begun, what CMake printed says why.
		Log = State == EScriptBuildState::Configuring ? ReadLog({Commands.Configure.OutputFile})
													  : ReadLog({Commands.BuildLogFile, Commands.Build.OutputFile});
	}

	void AddDiagnostics(const std::vector<FBuildDiagnostic>& NewDiagnostics)
	{
		Diagnostics.insert(Diagnostics.end(), NewDiagnostics.begin(), NewDiagnostics.end());
	}

	/** Goes on after a program that has ended. */
	void GoOn(int32 ExitCode)
	{
		TakeLog();
		AddDiagnostics(ExitCode == 0 ? FBuildDiagnostics::Parse(Log, ProjectDirectory)
									 : FBuildDiagnostics::ParseFailure(ExitCode, Log, ProjectDirectory));
		if (ExitCode != 0)
		{
			Finish(EScriptBuildState::Failed);
			return;
		}
		if (State == EScriptBuildState::Building)
		{
			Finish(EScriptBuildState::Succeeded);
			return;
		}

		std::string Error;
		const bool bIsBuilding =
			FFileHelper::SaveStringToFile(ConfigureStamp, Commands.BuildDirectory / ConfigureStampFileName, Error) &&
			StartProgram(EScriptBuildState::Building, Error);
		if (!bIsBuilding)
		{
			Finish(EScriptBuildState::Failed, Error);
		}
	}
};

FScriptBuild::FScriptBuild(std::unique_ptr<FImplementation> InImplementation)
	: Implementation(std::move(InImplementation))
{
}

FScriptBuild::~FScriptBuild() = default;

std::unique_ptr<FScriptBuild> FScriptBuild::Start(
	const std::filesystem::path& DescriptionFile, const FProject& Project, double LongestSeconds, std::string& OutError)
{
	if (!HasSource(Project.GetSourceDirectory()))
	{
		OutError = std::format("the project has no scripts: there is no .h and no .cpp file in '{}'",
			FFileHelper::PathToUtf8(Project.GetSourceDirectory()));
		return nullptr;
	}
	const std::optional<FScriptBuildDescription> Description =
		FScriptBuildDescription::LoadFromFile(DescriptionFile, OutError);
	if (!Description.has_value() || !AreToolsThere(*Description, OutError))
	{
		return nullptr;
	}

	std::unique_ptr<FImplementation> NewImplementation = std::make_unique<FImplementation>();
	FImplementation& Build = *NewImplementation;
	Build.Commands = FScriptBuildCommands::Make(*Description, Project, FScriptBuildCommands::MakeCompilerServerName());
	Build.ProjectDirectory = Project.GetDirectory();
	Build.ConfigureStamp = MakeConfigureStamp(Build.Commands.Configure, Description->Text);
	Build.LongestSeconds = LongestSeconds;
	Build.StartTime = FClock::now();

	const std::filesystem::path& ScriptsDirectory = Build.Commands.Configure.WorkingDirectory;
	std::error_code Error;
	std::filesystem::create_directories(ScriptsDirectory, Error);
	if (Error)
	{
		OutError = std::format("cannot make the directory '{}': {}",
			FFileHelper::PathToUtf8(ScriptsDirectory),
			FFileHelper::DescribeError(Error));
		return nullptr;
	}

	// The log of the build before would be taken for this one's where MSBuild does not get to write one.
	if (!RemovePath(Build.Commands.BuildLogFile, OutError))
	{
		return nullptr;
	}
	EScriptBuildState FirstState = EScriptBuildState::Building;
	if (!IsConfigured(Build.Commands.BuildDirectory, Build.ConfigureStamp))
	{
		FirstState = EScriptBuildState::Configuring;
		// The stamp first: where the rest cannot be removed, the build is configured again all the same.
		for (const std::string_view Name : {ConfigureStampFileName, CacheFileName, CacheDirectoryName})
		{
			if (!RemovePath(Build.Commands.BuildDirectory / Name, OutError))
			{
				return nullptr;
			}
		}
	}
	if (!Build.StartProgram(FirstState, OutError))
	{
		return nullptr;
	}
	return std::make_unique<FScriptBuild>(std::move(NewImplementation));
}

void FScriptBuild::Update()
{
	FImplementation& Build = *Implementation;
	if (!IsRunning())
	{
		return;
	}
	if (const std::optional<int32> ExitCode = Build.Process->GetExitCode())
	{
		Build.GoOn(*ExitCode);
		return;
	}

	const double ElapsedSeconds = std::chrono::duration<double>(FClock::now() - Build.StartTime).count();
	if (ElapsedSeconds >= Build.LongestSeconds)
	{
		// The log is read once nothing writes it any more.
		Build.Process.reset();
		Build.TakeLog();
		Build.AddDiagnostics(FBuildDiagnostics::Parse(Build.Log, Build.ProjectDirectory));
		Build.Finish(EScriptBuildState::TimedOut,
			std::format("the build was ended because it took longer than {} seconds", Build.LongestSeconds));
	}
}

EScriptBuildState FScriptBuild::GetState() const
{
	return Implementation->State;
}

bool FScriptBuild::IsRunning() const
{
	return Implementation->State == EScriptBuildState::Configuring ||
		Implementation->State == EScriptBuildState::Building;
}

const std::vector<FBuildDiagnostic>& FScriptBuild::GetDiagnostics() const
{
	return Implementation->Diagnostics;
}

const std::string& FScriptBuild::GetLog() const
{
	return Implementation->Log;
}

const std::filesystem::path& FScriptBuild::GetBuiltDirectory() const
{
	return Implementation->Commands.BuiltDirectory;
}
