#include "Commands/ScriptCommands.h"

#include "Commands/CommandEffect.h"
#include "Commands/CommandRegistry.h"
#include "Commands/ScriptApi.h"
#include "Core/FileHelper.h"
#include "Core/Utf8.h"
#include "Editor.h"
#include "Json/JsonValue.h"
#include "Object/Class.h"
#include "Plugins/PluginDescriptor.h"
#include "Plugins/PluginManager.h"
#include "Project/Project.h"
#include "Scripting/GameModule.h"
#include "Scripting/GameModuleStamp.h"
#include "Scripts/BuildDiagnostic.h"
#include "Scripts/BuildDiagnosticSeverity.h"
#include "Scripts/EngineHeaders.h"
#include "Scripts/ScriptBuild.h"
#include "Scripts/ScriptBuildDescription.h"
#include "Scripts/ScriptBuildState.h"
#include "Scripts/ScriptFiles.h"
#include "Scripts/ScriptsState.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace
{
	/** What every command for scripts says while no project is open. */
	constexpr std::string_view NoProjectSentence = "No project is open, and scripts belong to a project. Create one "
												   "with Project.New or open one with Project.Open.";

	/** The longest name that Script.Create takes, in letters and digits. */
	constexpr std::size_t MaxNameLength = 64;

	/** The longest text that Script.Write writes and Script.Read reads, in bytes: 4 MiB. */
	constexpr std::size_t MaxTextSize = 4 * 1024 * 1024;

	/** How long Script.Build waits for the build where it is not told, and the longest that a command waits. */
	constexpr double DefaultBuildWaitSeconds = 60.0;
	constexpr double MaxWaitSeconds = 600.0;

	/** How long a command that waits for a build sleeps between two looks at it. */
	constexpr std::chrono::milliseconds LookInterval(10);

	/** What stands in the texts of a new script for its name. */
	constexpr std::string_view NameMark = "$Name$";

	constexpr std::string_view HeaderTemplate = R"(#pragma once

#include "CoreMinimal.h"

#include "Object/ObjectMacros.h"
#include "Scripting/Script.h"

/**
 * A script: a component that acts in a game through the events below and through the functions of the scene, its
 * entities and their components. Data that is saved with the scene and shown in the editor is a member with
 * WPROPERTY() before it, and a function that others call by its name one with WFUNCTION() before it.
 *
 * A script starts no thread, keeps no object of the engine in a static, and hands the engine no pointer into its own
 * code other than through objects. It keeps an object from one frame to the next only in a TObjectPtr or a
 * TWeakObjectPtr with WPROPERTY() before it, or by its identifier.
 */
WCLASS()
class W$Name$ : public WScript
{
	WW_DECLARE_CLASS(W$Name$, WScript)

public:
	W$Name$();

protected:
	/** Called once, when the script begins play. */
	void BeginPlay() override;

	/** Called in every frame of the game, with the length of a frame in seconds. */
	void Tick(double DeltaSeconds) override;

	/** Called once, when the script ends play, with the reason. */
	void EndPlay(EEndPlayReason Reason) override;
};
)";

	constexpr std::string_view SourceTemplate = R"(#include "$Name$.h"

W$Name$::W$Name$()
{
	// False for a script that has nothing to do in every frame.
	bCanEverTick = true;
}

void W$Name$::BeginPlay()
{
	Super::BeginPlay();
}

void W$Name$::Tick(double DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
}

void W$Name$::EndPlay(EEndPlayReason Reason)
{
	Super::EndPlay(Reason);
}
)";

	/** Returns a text of a new script with the script's name in the place of each mark. */
	std::string FillTemplate(std::string_view Template, std::string_view Name)
	{
		std::string Text;
		std::size_t Begin = 0;
		for (std::size_t Mark = Template.find(NameMark); Mark != std::string_view::npos;
			 Mark = Template.find(NameMark, Begin))
		{
			Text += Template.substr(Begin, Mark - Begin);
			Text += Name;
			Begin = Mark + NameMark.size();
		}
		Text += Template.substr(Begin);
		return Text;
	}

	/** Returns whether a new script can have a name: letters and digits of ASCII, the first a capital, not too many. */
	bool IsScriptName(std::string_view Name)
	{
		const auto IsCapital = [](char Character)
		{
			return Character >= 'A' && Character <= 'Z';
		};
		const auto IsLetterOrDigit = [IsCapital](char Character)
		{
			return IsCapital(Character) || (Character >= 'a' && Character <= 'z') ||
				(Character >= '0' && Character <= '9');
		};
		return !Name.empty() && Name.size() <= MaxNameLength && IsCapital(Name.front()) &&
			std::ranges::all_of(Name, IsLetterOrDigit);
	}

	/** Returns whether one of some classes has a name. */
	bool HasClass(const std::vector<WClass*>& Classes, std::string_view ClassName)
	{
		return std::ranges::any_of(Classes, [ClassName](const WClass* Class) { return Class->GetName() == ClassName; });
	}

	/** Returns whose class has a name already, as words to put into a sentence, or nothing if none has it. */
	std::optional<std::string> FindClassOfName(const FEditor& Editor, std::string_view ClassName)
	{
		const FGameModule* const Module = Editor.GetGameModule();
		if (Module != nullptr && HasClass(Module->GetClasses(), ClassName))
		{
			return std::format("{} is a class of the scripts that are loaded", ClassName);
		}
		// The classes of a plugin that is not active are hidden from FindByName, and two classes of one name are a
		// fatal error all the same.
		for (const FPluginDescriptor& Plugin : FPluginManager::GetAvailable())
		{
			if (HasClass(WClass::GetClassesOfPlugin(Plugin.Name), ClassName))
			{
				return std::format("{} is a class of the plugin {}", ClassName, Plugin.Name);
			}
		}
		if (WClass::FindByName(ClassName) != nullptr)
		{
			return std::format("{} is a class of the engine", ClassName);
		}
		return std::nullopt;
	}

	/** One of the two files of a new script. */
	struct FNewFile
	{
		/** The path from the project's directory, as the commands name it. */
		std::string File;

		std::filesystem::path Path;

		std::string Text;
	};

	/** Finds where a file of a new script goes, which nothing may be at yet. */
	std::optional<FNewFile> PlanNewFile(
		const FProject& Project, std::string File, std::string Text, std::string& OutError)
	{
		const std::optional<std::filesystem::path> Path = FScriptFiles::Resolve(Project, File, OutError);
		if (!Path.has_value())
		{
			return std::nullopt;
		}
		std::error_code Error;
		if (std::filesystem::exists(*Path, Error))
		{
			OutError = std::format("the project already has a file \"{}\"", File);
			return std::nullopt;
		}
		return FNewFile{std::move(File), *Path, std::move(Text)};
	}

	FCommandResult CreateScript(FEditor& Editor, const FCommandArguments& Arguments)
	{
		const FProject* const Project = Editor.GetProject();
		if (Project == nullptr)
		{
			return FCommandResult::Failure(std::string(NoProjectSentence));
		}
		const auto Refuse = [](std::string_view Reason)
		{
			return FCommandResult::Failure(std::format("The script was not created: {}.", Reason));
		};
		const std::string& Name = Arguments.GetString("Name");
		if (!IsScriptName(Name))
		{
			return Refuse(std::format("\"{}\" is not a name for a script, which is at most {} letters from A to Z and "
									  "digits, the first of them a capital letter",
				Name,
				MaxNameLength));
		}
		const std::string BasePath = std::format("{}/{}", FProject::SourceDirectoryName, Name);
		std::string Error;
		const std::optional<FNewFile> Header =
			PlanNewFile(*Project, BasePath + ".h", FillTemplate(HeaderTemplate, Name), Error);
		const std::optional<FNewFile> Source = Header.has_value()
			? PlanNewFile(*Project, BasePath + ".cpp", FillTemplate(SourceTemplate, Name), Error)
			: std::nullopt;
		if (!Source.has_value())
		{
			return Refuse(Error);
		}
		const std::string ClassName = "W" + Name;
		if (const std::optional<std::string> Taken = FindClassOfName(Editor, ClassName))
		{
			return Refuse(*Taken);
		}

		if (!FFileHelper::SaveStringToFile(Header->Text, Header->Path, Error))
		{
			return Refuse(Error);
		}
		if (!FFileHelper::SaveStringToFile(Source->Text, Source->Path, Error))
		{
			// Half a script would be in the way of the next try, so the header goes again. Where it cannot, the
			// sentence says that it is there.
			std::error_code RemoveError;
			std::filesystem::remove(Header->Path, RemoveError);
			if (RemoveError)
			{
				Error += std::format(", and \"{}\", which was written before it, cannot be removed: {}",
					Header->File,
					FFileHelper::DescribeError(RemoveError));
			}
			return Refuse(Error);
		}
		Editor.RefreshScriptsState();
		FJsonValue Files = FJsonValue::MakeObject();
		Files.SetMember(Header->File, Header->Text);
		Files.SetMember(Source->File, Source->Text);
		FJsonValue Value = FJsonValue::MakeObject();
		Value.SetMember("Class", ClassName);
		Value.SetMember("Files", std::move(Files));
		return FCommandResult::Success(std::move(Value));
	}

	FCommandResult WriteScript(FEditor& Editor, const FCommandArguments& Arguments)
	{
		const FProject* const Project = Editor.GetProject();
		if (Project == nullptr)
		{
			return FCommandResult::Failure(std::string(NoProjectSentence));
		}
		const auto Refuse = [](std::string_view Reason)
		{
			return FCommandResult::Failure(std::format("The file was not written: {}.", Reason));
		};
		const std::string& File = Arguments.GetString("File");
		const std::string& Text = Arguments.GetString("Text");
		std::string Error;
		const std::optional<std::filesystem::path> Path = FScriptFiles::Resolve(*Project, File, Error);
		if (!Path.has_value())
		{
			return Refuse(Error);
		}
		if (Text.size() > MaxTextSize)
		{
			return Refuse(
				std::format("the text for \"{}\" has {} bytes, and a file of scripts at most {}, which is 4 MiB",
					File,
					Text.size(),
					MaxTextSize));
		}
		const bool bOverwrite = Arguments.Has("Overwrite") && Arguments.GetBoolean("Overwrite");
		std::error_code FileError;
		if (!bOverwrite && std::filesystem::exists(*Path, FileError))
		{
			return Refuse(std::format("the project already has a file \"{}\", and Overwrite is not true", File));
		}
		if (!FFileHelper::SaveStringToFile(Text, *Path, Error))
		{
			return Refuse(Error);
		}
		Editor.RefreshScriptsState();
		FJsonValue Value = FJsonValue::MakeObject();
		Value.SetMember("File", File);
		Value.SetMember("Bytes", static_cast<int64>(Text.size()));
		return FCommandResult::Success(std::move(Value));
	}

	FCommandResult ReadScript(FEditor& Editor, const FCommandArguments& Arguments)
	{
		const FProject* const Project = Editor.GetProject();
		if (Project == nullptr)
		{
			return FCommandResult::Failure(std::string(NoProjectSentence));
		}
		const auto Refuse = [](std::string_view Reason)
		{
			return FCommandResult::Failure(std::format("The file was not read: {}.", Reason));
		};
		const std::string& File = Arguments.GetString("File");
		std::string Error;
		const std::optional<std::filesystem::path> Path = FScriptFiles::Resolve(*Project, File, Error);
		if (!Path.has_value())
		{
			return Refuse(Error);
		}
		std::error_code FileError;
		if (!std::filesystem::exists(*Path, FileError))
		{
			return Refuse(std::format("the project has no file \"{}\"", File));
		}
		// Where the system does not say the size, the reading below says why the file cannot be read.
		const std::uintmax_t Size = std::filesystem::file_size(*Path, FileError);
		if (!FileError && Size > MaxTextSize)
		{
			return Refuse(std::format(
				"\"{}\" has {} bytes, and a file of scripts at most {}, which is 4 MiB", File, Size, MaxTextSize));
		}
		std::string Text;
		if (!FFileHelper::LoadFileToString(*Path, Text, Error))
		{
			return Refuse(Error);
		}
		if (!FUtf8::IsValid(Text))
		{
			return Refuse(std::format("\"{}\" is not UTF-8 text", File));
		}
		FJsonValue Value = FJsonValue::MakeObject();
		Value.SetMember("Text", std::move(Text));
		return FCommandResult::Success(std::move(Value));
	}

	FCommandResult DeleteScript(FEditor& Editor, const FCommandArguments& Arguments)
	{
		const FProject* const Project = Editor.GetProject();
		if (Project == nullptr)
		{
			return FCommandResult::Failure(std::string(NoProjectSentence));
		}
		const auto Refuse = [](std::string_view Reason)
		{
			return FCommandResult::Failure(std::format("The file was not deleted: {}.", Reason));
		};
		const std::string& File = Arguments.GetString("File");
		std::string Error;
		const std::optional<std::filesystem::path> Path = FScriptFiles::Resolve(*Project, File, Error);
		if (!Path.has_value())
		{
			return Refuse(Error);
		}
		std::error_code FileError;
		const bool bIsRemoved = std::filesystem::remove(*Path, FileError);
		if (FileError)
		{
			return Refuse(std::format("\"{}\" cannot be removed: {}", File, FFileHelper::DescribeError(FileError)));
		}
		if (!bIsRemoved)
		{
			return Refuse(std::format("the project has no file \"{}\"", File));
		}
		Editor.RefreshScriptsState();
		return FCommandResult::Success();
	}

	FCommandResult ListScripts(FEditor& Editor, const FCommandArguments& /*Arguments*/)
	{
		const FProject* const Project = Editor.GetProject();
		if (Project == nullptr)
		{
			return FCommandResult::Failure(std::string(NoProjectSentence));
		}
		std::vector<std::string> Files;
		for (const std::filesystem::path& Path : FScriptFiles::Find(*Project))
		{
			// A name that no text can hold is left out: the text would name another file.
			if (std::optional<std::string> File = FFileHelper::ConvertPathToUtf8(Path))
			{
				Files.push_back(std::move(*File));
			}
		}
		std::ranges::sort(Files);
		FJsonValue FileList = FJsonValue::MakeArray();
		for (std::string& File : Files)
		{
			FileList.AddElement(std::move(File));
		}

		FJsonValue ClassList = FJsonValue::MakeArray();
		if (const FGameModule* const Module = Editor.GetGameModule())
		{
			for (const WClass* const Class : Module->GetClasses())
			{
				FJsonValue Item = FJsonValue::MakeObject();
				Item.SetMember("Name", Class->GetName());
				Item.SetMember("Base", Class->GetSuperClass()->GetName());
				ClassList.AddElement(std::move(Item));
			}
		}
		FJsonValue Value = FJsonValue::MakeObject();
		Value.SetMember("Files", std::move(FileList));
		Value.SetMember("Classes", std::move(ClassList));
		Editor.RefreshScriptsState();
		Value.SetMember("Stale", Editor.GetScriptsState().bIsStale);
		return FCommandResult::Success(std::move(Value));
	}

	/** Reads how long a command is to wait for a build, or gives a reason why it cannot wait for so long. */
	std::optional<double> ReadWait(
		const FEditor& Editor, const FCommandArguments& Arguments, double DefaultSeconds, std::string& OutError)
	{
		const double Seconds = Arguments.Has("WaitSeconds") ? Arguments.GetNumber("WaitSeconds") : DefaultSeconds;
		if (!(Seconds >= 0.0 && Seconds <= MaxWaitSeconds))
		{
			OutError =
				std::format("WaitSeconds is {}, and a command waits from 0 to {} seconds", Seconds, MaxWaitSeconds);
			return std::nullopt;
		}
		WW_CHECKF(Seconds == 0.0 || !Editor.IsInUiFrame(),
			"A command was told to wait {} seconds for the scripts while the user interface was drawn",
			Seconds);
		return Seconds;
	}

	/**
	 * Looks at the build that runs until it has ended or a time is over, once at least. What it made is not loaded, as
	 * whoever gave the command may hold objects of the scene.
	 */
	void WaitForBuild(FEditor& Editor, double Seconds)
	{
		const std::chrono::steady_clock::time_point Begin = std::chrono::steady_clock::now();
		const std::chrono::duration<double> Longest(Seconds);
		Editor.AdvanceScriptBuild();
		while (Editor.GetScriptBuild() != nullptr && Editor.GetScriptBuild()->IsRunning() &&
			std::chrono::steady_clock::now() - Begin < Longest)
		{
			std::this_thread::sleep_for(LookInterval);
			Editor.AdvanceScriptBuild();
		}
	}

	/** Describes a message of a build. What the message does not name, as a file, the value does not have. */
	FJsonValue DescribeDiagnostic(const FBuildDiagnostic& Diagnostic)
	{
		FJsonValue Value = FJsonValue::MakeObject();
		if (!Diagnostic.File.empty())
		{
			Value.SetMember("File", Diagnostic.File);
		}
		if (Diagnostic.Line > 0)
		{
			Value.SetMember("Line", Diagnostic.Line);
		}
		if (Diagnostic.Column > 0)
		{
			Value.SetMember("Column", Diagnostic.Column);
		}
		Value.SetMember("Severity", Diagnostic.Severity == EBuildDiagnosticSeverity::Error ? "Error" : "Warning");
		if (!Diagnostic.Code.empty())
		{
			Value.SetMember("Code", Diagnostic.Code);
		}
		Value.SetMember("Message", Diagnostic.Message);
		return Value;
	}

	FJsonValue DescribeDiagnostics(const FScriptBuild& Build)
	{
		FJsonValue List = FJsonValue::MakeArray();
		for (const FBuildDiagnostic& Diagnostic : Build.GetDiagnostics())
		{
			List.AddElement(DescribeDiagnostic(Diagnostic));
		}
		return List;
	}

	/** Returns the sentence that says why a build that has failed or was ended made nothing. */
	std::string DescribeFailure(const FScriptBuild& Build)
	{
		const std::vector<FBuildDiagnostic>& Diagnostics = Build.GetDiagnostics();
		if (Build.GetState() == EScriptBuildState::TimedOut)
		{
			// The error of the time limit is the last.
			return std::format("The scripts were not built: {}.", Diagnostics.back().Message);
		}
		const auto IsError = [](const FBuildDiagnostic& Diagnostic)
		{
			return Diagnostic.Severity == EBuildDiagnosticSeverity::Error;
		};
		// A build that failed has an error (FScriptBuild::GetDiagnostics).
		const int64 ErrorCount = std::ranges::count_if(Diagnostics, IsError);
		const FBuildDiagnostic& First = *std::ranges::find_if(Diagnostics, IsError);
		std::string Place = First.File;
		if (!First.File.empty())
		{
			if (First.Line > 0)
			{
				Place += First.Column > 0 ? std::format("({},{})", First.Line, First.Column)
										  : std::format("({})", First.Line);
			}
			Place += ": ";
		}
		return std::format("The scripts did not compile: {} {}. {}error{}{}: {}",
			ErrorCount,
			ErrorCount == 1 ? "error" : "errors",
			Place,
			First.Code.empty() ? "" : " ",
			First.Code,
			First.Message);
	}

	/** Returns names as an array, in the order of their bytes. */
	FJsonValue MakeNameList(std::vector<std::string> Names)
	{
		std::ranges::sort(Names);
		FJsonValue List = FJsonValue::MakeArray();
		for (std::string& Name : Names)
		{
			List.AddElement(std::move(Name));
		}
		return List;
	}

	/** Returns the names of the classes of the scripts that are loaded. */
	FJsonValue ListLoadedClasses(const FEditor& Editor)
	{
		std::vector<std::string> Names;
		if (const FGameModule* const Module = Editor.GetGameModule())
		{
			for (const WClass* const Class : Module->GetClasses())
			{
				Names.push_back(Class->GetName());
			}
		}
		return MakeNameList(std::move(Names));
	}

	/** Says in an answer when the module that waits is loaded, if one does. */
	void AddReload(FJsonValue& Value, const FEditor& Editor)
	{
		if (Editor.AreScriptsWaiting())
		{
			Value.SetMember("Reload", Editor.IsPlaying() ? "WaitsForGame" : "Waits");
		}
	}

	/** Describes a build that has succeeded and whose module waits to be loaded. */
	FJsonValue DescribeSuccess(const FEditor& Editor, const FScriptBuild& Build)
	{
		// The classes are not registered yet. Where nothing can be read, the load says what is wrong.
		std::string IgnoredError;
		std::optional<FGameModuleStamp> Stamp = FGameModuleStamp::LoadFromFile(
			Build.GetBuiltDirectory() / FFileHelper::PathFromUtf8(FGameModuleStamp::FileName), IgnoredError);
		FJsonValue Value = FJsonValue::MakeObject();
		Value.SetMember("State", "Succeeded");
		Value.SetMember(
			"Classes", MakeNameList(Stamp.has_value() ? std::move(Stamp->Classes) : std::vector<std::string>()));
		Value.SetMember("Warnings", DescribeDiagnostics(Build));
		AddReload(Value, Editor);
		return Value;
	}

	FCommandResult BuildScripts(FEditor& Editor, const FCommandArguments& Arguments)
	{
		const auto Refuse = [](std::string_view Reason)
		{
			return FCommandResult::Failure(std::format("The scripts were not built: {}.", Reason));
		};
		std::string Error;
		const std::optional<double> WaitSeconds = ReadWait(Editor, Arguments, DefaultBuildWaitSeconds, Error);
		if (!WaitSeconds.has_value())
		{
			return Refuse(Error);
		}
		const bool bWasRunning = Editor.GetScriptBuild() != nullptr && Editor.GetScriptBuild()->IsRunning();
		if (!Editor.StartScriptBuild(Error))
		{
			return Refuse(bWasRunning ? Error + ". Script.GetStatus says how that build goes" : Error);
		}
		WaitForBuild(Editor, *WaitSeconds);

		const FScriptBuild& Build = *Editor.GetScriptBuild();
		if (Build.IsRunning())
		{
			FJsonValue Value = FJsonValue::MakeObject();
			Value.SetMember("State", "Building");
			AddReload(Value, Editor);
			return FCommandResult::Success(std::move(Value));
		}
		if (Build.GetState() == EScriptBuildState::Succeeded)
		{
			return FCommandResult::Success(DescribeSuccess(Editor, Build));
		}
		FJsonValue Details = FJsonValue::MakeObject();
		Details.SetMember("Diagnostics", DescribeDiagnostics(Build));
		Details.SetMember("Log", Build.GetLog());
		return FCommandResult::Failure(DescribeFailure(Build), std::move(Details));
	}

	FCommandResult GetScriptStatus(FEditor& Editor, const FCommandArguments& Arguments)
	{
		if (Editor.GetProject() == nullptr)
		{
			return FCommandResult::Failure(std::string(NoProjectSentence));
		}
		std::string Error;
		const std::optional<double> WaitSeconds = ReadWait(Editor, Arguments, 0.0, Error);
		if (!WaitSeconds.has_value())
		{
			return FCommandResult::Failure(std::format("The state of the scripts was not read: {}.", Error));
		}
		WaitForBuild(Editor, *WaitSeconds);

		const FScriptBuild* const Build = Editor.GetScriptBuild();
		FJsonValue Value = FJsonValue::MakeObject();
		if (Build != nullptr && Build->IsRunning())
		{
			Value.SetMember("State", "Building");
			AddReload(Value, Editor);
		}
		else if (Build != nullptr && Build->GetState() != EScriptBuildState::Succeeded)
		{
			Value.SetMember("State", "Failed");
			Value.SetMember("Error", DescribeFailure(*Build));
			Value.SetMember("Diagnostics", DescribeDiagnostics(*Build));
			Value.SetMember("Log", Build->GetLog());
			AddReload(Value, Editor);
		}
		else if (Build != nullptr && Editor.AreScriptsWaiting())
		{
			Value = DescribeSuccess(Editor, *Build);
		}
		else if (!Editor.GetScriptLoadError().empty())
		{
			Value.SetMember("State", "LoadFailed");
			Value.SetMember("Error", std::format("The scripts were not loaded: {}.", Editor.GetScriptLoadError()));
			Value.SetMember("Classes", ListLoadedClasses(Editor));
		}
		else if (Editor.GetGameModule() != nullptr)
		{
			Value.SetMember("State", "Loaded");
			Value.SetMember("Classes", ListLoadedClasses(Editor));
		}
		else
		{
			Value.SetMember("State", "NotBuilt");
		}
		Editor.RefreshScriptsState();
		Value.SetMember("Stale", Editor.GetScriptsState().bIsStale);
		return FCommandResult::Success(std::move(Value));
	}

	FCommandResult ListScriptApi(FEditor& Editor, const FCommandArguments& Arguments)
	{
		std::vector<const WClass*> Classes = FScriptApi::FindClasses(Editor.GetGameModule());
		if (Arguments.Has("Class"))
		{
			const std::string& Name = Arguments.GetString("Class");
			std::erase_if(Classes, [&Name](const WClass* Class) { return Class->GetName() != Name; });
			if (Classes.empty())
			{
				return FCommandResult::Failure(
					std::format("The class was not listed: \"{}\" is not a class that a script can name, which are the "
								"classes of the engine and those of the scripts that are loaded.",
						Name));
			}
		}
		FJsonValue ClassList = FJsonValue::MakeArray();
		for (const WClass* const Class : Classes)
		{
			ClassList.AddElement(FScriptApi::DescribeClass(*Class));
		}
		FJsonValue Value = FJsonValue::MakeObject();
		Value.SetMember("Classes", std::move(ClassList));
		return FCommandResult::Success(std::move(Value));
	}

	FCommandResult ReadEngineHeader(FEditor& Editor, const FCommandArguments& Arguments)
	{
		const auto Refuse = [](std::string_view Reason)
		{
			return FCommandResult::Failure(std::format("The header was not read: {}.", Reason));
		};
		const std::string& Header = Arguments.GetString("Header");
		std::string Error;
		const std::optional<FScriptBuildDescription> Description =
			FScriptBuildDescription::LoadFromFile(Editor.GetScriptBuildDescriptionFile(), Error);
		if (!Description.has_value() || !Description->AreEngineSourcesThere(Error))
		{
			return Refuse(Error);
		}
		const std::optional<std::filesystem::path> Path =
			FEngineHeaders::Resolve(Description->EngineSourceDirectory, Header, Error);
		if (!Path.has_value())
		{
			return Refuse(Error);
		}
		std::string Text;
		if (!FFileHelper::LoadFileToString(*Path, Text, Error))
		{
			return Refuse(Error);
		}
		if (!FUtf8::IsValid(Text))
		{
			return Refuse(std::format("\"{}\" is not UTF-8 text", Header));
		}
		FJsonValue Value = FJsonValue::MakeObject();
		Value.SetMember("Header", Header);
		Value.SetMember("Text", std::move(Text));
		return FCommandResult::Success(std::move(Value));
	}
}

void FScriptCommands::Register(FCommandRegistry& Registry)
{
	Registry.Register(
		{"Script.Create",
			"Creates a C++ script in the open project: a class that derives from WScript, a component that ticks in "
			"every frame of a game, in two new files of the project's Source directory. \"Mover\" makes the class "
			"WMover in Source/Mover.h and Source/Mover.cpp. Returns the class (\"Class\") and the text of each file "
			"under its path (\"Files\"), which Script.Write changes. Entities can be given the class only once the "
			"scripts of the project have been built and loaded. A class that derives from another script, or one in a "
			"folder, is written with Script.Write. Fails, and writes nothing, if one of the two files is there "
			"already, or if there is a class of that name already: among the scripts that are loaded, also where its "
			"files are gone, in a plugin of this build whose library is loaded, enabled or not, or in the engine. "
			"Creating is no step of the history: Edit.Undo does not take it back, and Script.Delete deletes the "
			"files.",
			{FCommandParameter::Required("Name",
				ECommandArgumentType::String,
				"The name of the class without the W that it begins with, as \"Mover\": at most 64 letters from A to Z "
				"and digits, the first of them a capital letter, and no name that Windows takes for a device, as "
				"\"Con\" and \"Com1\" are.")},
			ECommandEffect::LeavesScene},
		CreateScript);

	Registry.Register(
		{"Script.Write",
			"Writes a whole file of the C++ scripts of the open project, and makes the folders that it is in. The "
			"scripts are the .h and .cpp files of the project's Source directory; what is written has an effect once "
			"they have been built and loaded. A file that is there already is replaced only if Overwrite is true. "
			"What it held is then gone: writing is no step of the history, and Edit.Undo does not take it back. "
			"Returns the path (\"File\") and the size (\"Bytes\") of the file. Fails, and leaves the files as they "
			"were, if the file is there and Overwrite is not true, or if the path is none that File can have.",
			{FCommandParameter::Required("File",
				 ECommandArgumentType::String,
				 "The path of the file from the project's directory, with \"/\" between its names. It begins with "
				 "\"Source/\" and ends in \".h\" or \".cpp\", as \"Source/Enemies/Ghost.cpp\" does, and leads nowhere "
				 "out of Source, neither by \"..\" nor by a link. None of its names is one that Windows takes for a "
				 "device, as \"con\" and \"com1.cpp\" are. Script.List names the files that there are."),
				FCommandParameter::Required("Text",
					ECommandArgumentType::String,
					"Everything that the file is to hold, at most 4 MiB as UTF-8. It is written as it is given, with "
					"its line breaks."),
				FCommandParameter::Optional("Overwrite",
					ECommandArgumentType::Boolean,
					"True to replace the file if it is there already. False if left out.")},
			ECommandEffect::LeavesScene},
		WriteScript);

	Registry.Register(
		{"Script.Read",
			"Returns everything that a file of the C++ scripts of the open project holds (\"Text\"). Fails if the file "
			"is not there, is longer than 4 MiB or is not UTF-8 text.",
			{FCommandParameter::Required("File",
				ECommandArgumentType::String,
				"The path of the file from the project's directory, as Script.List gives it: \"Source/Mover.h\". One "
				"that ends in capitals, as \"Source/Door.CPP\", is refused.")},
			ECommandEffect::LeavesScene},
		ReadScript);

	Registry.Register(
		{"Script.Delete",
			"Deletes a file of the C++ scripts of the open project for good: deleting is no step of the history, and "
			"Edit.Undo does not bring the file back. The folder that it was in stays. A class that was written in it "
			"stays loaded, with its components, until the scripts have been built and loaded without it. Fails if the "
			"file is not there.",
			{FCommandParameter::Required("File",
				ECommandArgumentType::String,
				"The path of the file from the project's directory, as Script.List gives it: \"Source/Mover.h\". One "
				"that ends in capitals, as \"Source/Door.CPP\", is refused. The two files of a script are deleted one "
				"by one.")},
			ECommandEffect::LeavesScene},
		DeleteScript);

	Registry.Register(
		{"Script.Build",
			"Builds the C++ scripts of the open project with the compiler that built the engine, and waits for the "
			"build up to WaitSeconds. \"State\" is \"Succeeded\" once it has ended well: \"Classes\" are then the "
			"names of the classes that were built, in the order of their bytes, and \"Warnings\" what the compiler "
			"warned of. They are not loaded yet: \"Reload\" is \"Waits\" where the editor tries to load them, and the "
			"scene with them, before the next command of an agent's session is carried out, and \"WaitsForGame\" where "
			"that waits until the game stops. Script.GetStatus says whether they were loaded, for as long as no build "
			"is begun after this one. \"State\" is \"Building\" where the build has not ended in time: it goes on, and "
			"Script.GetStatus waits for it with a WaitSeconds of its own; \"Reload\" is then there only where the "
			"scripts of a build before still wait. A build that fails is a failure of this command, whose sentence "
			"names the first error, or says that the build was ended because it took longer than it may, and whose "
			"details have every error and warning (\"Diagnostics\"), each with its \"Severity\", its \"Message\" and, "
			"where it names them, its \"File\", a path from the project's directory if it is in there, its \"Line\", "
			"its \"Column\" and its \"Code\", and what the build wrote (\"Log\"); the scripts that were loaded before "
			"stay. Each is also in the editor's log, in the category LogScripts. Building is no step of the history, "
			"and is allowed while a game plays. Fails, and begins no build, if another one runs, if the project has no "
			"scripts, or if the CMake, the compiler or the sources that the engine was built with are not there any "
			"more.",
			{FCommandParameter::Optional("WaitSeconds",
				ECommandArgumentType::Number,
				"How long to wait for the build to end, in seconds, from 0 to 600. 60 if left out. A build of a few "
				"scripts often takes less than a minute.")},
			ECommandEffect::LeavesScene},
		BuildScripts);

	Registry.Register(
		{"Script.GetStatus",
			"Returns how the C++ scripts of the open project stand, after waiting up to WaitSeconds for a build that "
			"runs. \"State\" is the first of these that holds: \"Building\" while a build runs; \"Failed\" where the "
			"last build failed, with the \"Error\", the \"Diagnostics\" and the \"Log\" that Script.Build failed with; "
			"\"Succeeded\" where what was built still waits to be loaded, with what Script.Build returns then; "
			"\"LoadFailed\" where it could not be loaded, or what was built before the project was opened no longer "
			"fits, as after the engine was built with other headers or with another compiler, or the project was "
			"moved, with the reason (\"Error\") and the classes that are loaded all the same (\"Classes\"), which are "
			"often those of the scripts before: build the scripts again, or look into the log; \"Loaded\" where the "
			"scripts are loaded, with their \"Classes\"; and \"NotBuilt\" where none are and no build was begun. The "
			"names of the classes are in the order of their bytes; with \"Succeeded\" they are those that wait, and "
			"otherwise those that are loaded. \"Reload\" is there whenever newer scripts wait to be loaded, "
			"\"WaitsForGame\" until the game stops and \"Waits\" otherwise. \"Stale\", which is always there, is about "
			"the scripts that are loaded: true if the files of the scripts are not the ones that they were built from, "
			"or none are loaded, and false where there is neither a file nor a loaded script.",
			{FCommandParameter::Optional("WaitSeconds",
				ECommandArgumentType::Number,
				"How long to wait for a build that runs to end, in seconds, from 0 to 600. 0, which only looks, if "
				"left out.")},
			ECommandEffect::LeavesScene},
		GetScriptStatus);

	Registry.Register(
		{"Script.List",
			"Lists the C++ scripts of the open project. \"Files\" are the paths of the .h and .cpp files in its Source "
			"directory and the folders below it, in the order of their paths, compared byte for byte, in which "
			"\"Source/Zebra.h\" comes before \"Source/apple.h\". \"Classes\" are the classes of the scripts that are "
			"loaded, each with its \"Name\" and the class that it derives from (\"Base\"), a class after its base "
			"class: those of the build that was loaded last, whatever the files say by now, and none where none was "
			"loaded. \"Stale\" is true if the files are not the ones that the scripts that are loaded were built from, "
			"or none are loaded, so that Script.Build is needed; it is false where there is neither a file nor a "
			"loaded script.",
			{},
			ECommandEffect::LeavesScene},
		ListScripts);

	Registry.Register(
		{"Script.ListApi",
			"Lists what a C++ script can use of the engine, class by class (\"Classes\"): the classes of the engine "
			"and those of the scripts that are loaded, a class after its base class. The classes of plugins are not "
			"listed, as scripts are built against the engine alone. Each class has its \"Name\", its base class "
			"(\"Base\", null for WObject), whether no object can be made of it (\"Abstract\"), and what it adds to its "
			"base: \"Functions\", those that scripts call, each with its \"Name\", its \"Kind\", \"Pure\" for one that "
			"changes nothing and \"Callable\" for any other, its \"Category\", its \"Parameters\" with \"Name\" and "
			"\"Type\", and with \"Out\": true where the function returns a value through one, and the type that it "
			"\"Returns\", null for none; and \"Properties\", each with its \"Name\", its \"Type\", its \"Access\", "
			"\"ReadOnly\" or \"ReadWrite\", and its \"Category\". What a class inherits is listed with its base class. "
			"Script.ReadEngineHeader gives the header of a class, which also says what each function does and which "
			"events a script can override. Needs no project.",
			{FCommandParameter::Optional("Class",
				ECommandArgumentType::String,
				"The name of the one class to list, as \"WEntity\". All of them if left out, which is a long list.")},
			ECommandEffect::LeavesScene},
		ListScriptApi);

	Registry.Register(
		{"Script.ReadEngineHeader",
			"Returns everything that a header of the engine holds (\"Text\"), and the path that it was asked for by "
			"(\"Header\"). A script includes a header by the same path, and only the headers below the Engine/Public "
			"directory of the engine's sources, which are the ones that this reads. The headers of the components are "
			"in folders by area: \"Scene/Component.h\", \"Physics/RigidBodyComponent.h\", "
			"\"Rendering/CameraComponent.h\". Fails if the engine's sources are not where they were when the engine "
			"was built, or if there is no such header. Needs no project.",
			{FCommandParameter::Required("Header",
				ECommandArgumentType::String,
				"The path of the header as an #include names it, with \"/\" between its names: \"Scripting/Script.h\". "
				"It ends in \".h\", and leads nowhere out of Engine/Public, neither by \"..\" nor by a link.")},
			ECommandEffect::LeavesScene},
		ReadEngineHeader);
}
