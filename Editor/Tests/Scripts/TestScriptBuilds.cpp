#include "Scripts/TestScriptBuilds.h"

#include "Core/FileHelper.h"
#include "Core/FileStamp.h"
#include "Editor.h"
#include "Json/JsonReader.h"
#include "Json/JsonWriter.h"
#include "Platform/NativeLibrary.h"
#include "Plugins/PluginManager.h"
#include "Project/Project.h"
#include "Scripting/GameModule.h"
#include "Scripting/GameModuleStamp.h"
#include "Scripts/ScriptBuild.h"
#include "Scripts/ScriptBuildDescription.h"

#include <doctest/doctest.h>

#include <chrono>
#include <optional>
#include <sstream>
#include <system_error>
#include <thread>
#include <utility>

namespace
{
	/** The files through which a test and the stand-in speak, in the project's Intermediate/Scripts. */
	constexpr std::string_view StepsFileName = "StandInSteps.txt";
	constexpr std::string_view RunsFileName = "StandInRuns.txt";
	constexpr std::string_view AppendedFileName = "StandInAppended.txt";

	/** Asks a question until its answer is yes, for a minute at most. */
	template <typename TQuestion>
	bool WaitUntil(TQuestion&& Question)
	{
		constexpr int32 LongestCount = 6000;
		for (int32 Count = 0; Count < LongestCount; ++Count)
		{
			if (Question())
			{
				return true;
			}
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}
		return false;
	}

	std::string ReadText(const std::filesystem::path& File)
	{
		std::string Text;
		std::string Error;
		const bool bIsRead = FFileHelper::LoadFileToString(File, Text, Error);
		REQUIRE_MESSAGE(bIsRead, Error);
		return Text;
	}

	void WriteText(std::string_view Text, const std::filesystem::path& File)
	{
		std::string Error;
		const bool bIsWritten = FFileHelper::SaveStringToFile(Text, File, Error);
		REQUIRE_MESSAGE(bIsWritten, Error);
	}

	FJsonValue ParseJson(const std::string& Text)
	{
		FJsonValue Value;
		std::string Error;
		const bool bIsParsed = FJsonReader::Parse(Text, Value, Error);
		REQUIRE_MESSAGE(bIsParsed, Error);
		return Value;
	}

	std::filesystem::path GetStandIn()
	{
#if defined(_WIN32)
		constexpr const char* FileName = "ProcessTestProgram.exe";
#else
		constexpr const char* FileName = "ProcessTestProgram";
#endif
		return FNativeLibrary::GetEngineLibraryPath().parent_path() / "TestPrograms" / FileName;
	}
}

FScriptBuildTest::FScriptBuildTest()
	: ProjectDirectory(Directory.GetPath() / FFileHelper::PathFromUtf8(ProjectName))
	, DescriptionFile(Directory.GetPath() / "GameModule.json")
	, Description(ParseJson(ReadText(FScriptBuildDescription::GetEngineFile())))
{
	std::string Error;
	const std::optional<FProject> Project = FProject::Create(ProjectDirectory, "Tower", Error);
	REQUIRE_MESSAGE(Project.has_value(), Error);
	WriteText("#pragma once\n", Project->GetSourceDirectory() / "Door.h");
	SetDescriptionValue("CMake", FFileHelper::PathToUtf8(GetStandIn()));
}

FScriptBuildTest::~FScriptBuildTest()
{
	if (FGameModule::IsLoaded())
	{
		FAIL_CHECK("scripts are loaded while the project of a test is removed: make the project before the editor");
	}
}

void FScriptBuildTest::OpenIn(FEditor& Editor) const
{
	std::string Error;
	std::optional<FProject> Project = FProject::Open(ProjectDirectory, Error);
	REQUIRE_MESSAGE(Project.has_value(), Error);
	Editor.SetProject(std::move(*Project));
	Editor.SetScriptBuildDescription(DescriptionFile);
}

std::filesystem::path FScriptBuildTest::GetScriptsDirectory() const
{
	return ProjectDirectory / "Intermediate" / "Scripts";
}

void FScriptBuildTest::SetDescriptionValue(std::string_view Key, std::string_view Value)
{
	Description.SetMember(std::string(Key), FJsonValue(std::string(Value)));
	WriteDescription();
}

void FScriptBuildTest::WriteDescription() const
{
	WriteText(FJsonWriter::Write(Description), DescriptionFile);
}

void FScriptBuildTest::MoveProject(FEditor& Editor)
{
	const std::filesystem::path NewDirectory = Directory.GetPath() / "Moved";
	// Another program, as a virus scanner, may have a file open for a moment that a build has just written, and Windows
	// renames no directory above such a file.
	std::error_code Error;
	const bool bIsMoved = WaitUntil(
		[this, &NewDirectory, &Error]()
		{
			std::filesystem::rename(ProjectDirectory, NewDirectory, Error);
			return !Error;
		});
	REQUIRE_MESSAGE(bIsMoved, FFileHelper::DescribeError(Error));
	ProjectDirectory = NewDirectory;
	OpenIn(Editor);
}

void FScriptBuildTest::SetSteps(const std::vector<std::string>& Steps) const
{
	std::string Text;
	for (const std::string& Step : Steps)
	{
		Text += Step;
		Text += '\n';
	}
	WriteText(Text, GetScriptsDirectory() / StepsFileName);
}

std::vector<std::string> FScriptBuildTest::ReadRuns() const
{
	const std::filesystem::path File = GetScriptsDirectory() / RunsFileName;
	std::vector<std::string> Runs;
	if (std::filesystem::exists(File))
	{
		std::istringstream Lines(ReadText(File));
		std::string Line;
		while (std::getline(Lines, Line))
		{
			Runs.push_back(Line);
		}
	}
	return Runs;
}

std::filesystem::path FScriptBuildTest::StageModule(std::string_view Name) const
{
	const std::filesystem::path Staged = Directory.GetPath() / FFileHelper::PathFromUtf8(Name);
	StageGameModule(Name, Staged, ProjectDirectory / "Source");
	return Staged;
}

std::uintmax_t FScriptBuildTest::GetAppendedSize() const
{
	std::error_code Error;
	const std::uintmax_t Size = std::filesystem::file_size(GetScriptsDirectory() / AppendedFileName, Error);
	return Error ? 0 : Size;
}

void FScriptBuildTest::WaitForAppending() const
{
	const std::uintmax_t Size = GetAppendedSize();
	REQUIRE(WaitUntil([this, Size]() { return GetAppendedSize() > Size; }));
}

bool FScriptBuildTest::HasStoppedAppending() const
{
	// A program that is ended may write a last line; one that runs writes one every twentieth of a second.
	std::this_thread::sleep_for(std::chrono::milliseconds(500));
	const std::uintmax_t Size = GetAppendedSize();
	std::this_thread::sleep_for(std::chrono::seconds(1));
	return GetAppendedSize() == Size;
}

void FScriptBuildTest::UpdateUntilEnded(FEditor& Editor)
{
	REQUIRE(Editor.GetScriptBuild() != nullptr);
	REQUIRE(WaitUntil(
		[&Editor]()
		{
			Editor.Update();
			return !Editor.GetScriptBuild()->IsRunning();
		}));
}

void FScriptBuildTest::StageGameModule(
	std::string_view Name, const std::filesystem::path& BuiltDirectory, const std::filesystem::path& SourceDirectory)
{
	const std::filesystem::path Original =
		FNativeLibrary::GetEngineLibraryPath().parent_path() / "TestGameModules" / FFileHelper::PathFromUtf8(Name);
	REQUIRE_MESSAGE(
		std::filesystem::is_regular_file(Original / FGameModuleStamp::FileName), "the test game modules are not built");
	std::filesystem::create_directories(BuiltDirectory);
	for (const std::filesystem::directory_entry& Entry : std::filesystem::directory_iterator(Original))
	{
		const std::filesystem::path Copy = BuiltDirectory / Entry.path().filename();
		std::filesystem::copy_file(Entry.path(), Copy, std::filesystem::copy_options::overwrite_existing);
		// The stamp has the time of the library, by which the engine tells one that another build left.
		std::filesystem::last_write_time(Copy, Entry.last_write_time());
	}

	const std::filesystem::path StampFile = BuiltDirectory / FGameModuleStamp::FileName;
	FJsonValue Stamp = ParseJson(ReadText(StampFile));
	const std::optional<std::string> Source = FFileHelper::ConvertPathToUtf8(SourceDirectory);
	REQUIRE(Source.has_value());
	Stamp.SetMember("SourceDirectory", FJsonValue(*Source));
	WriteText(FJsonWriter::Write(Stamp), StampFile);
}

void SpoilLibrary(const std::filesystem::path& BuiltDirectory)
{
	std::string Error;
	const std::filesystem::path Library =
		BuiltDirectory / FFileHelper::PathFromUtf8(FPluginManager::GetLibraryFileName(FGameModule::LibraryName));
	REQUIRE_MESSAGE(FFileHelper::SaveStringToFile("This is no library.\n", Library, Error), Error);
	const std::filesystem::path StampFile = BuiltDirectory / FGameModuleStamp::FileName;
	std::optional<FGameModuleStamp> Stamp = FGameModuleStamp::LoadFromFile(StampFile, Error);
	REQUIRE_MESSAGE(Stamp.has_value(), Error);
	const FFileStamp LibraryStamp = FFileStamp::Read(Library);
	Stamp->LibrarySize = LibraryStamp.Size;
	Stamp->LibraryWriteTimeSeconds = LibraryStamp.GetWriteTimeSeconds();
	REQUIRE_MESSAGE(FFileHelper::SaveStringToFile(Stamp->ToText(), StampFile, Error), Error);
}

std::filesystem::path GetLastBuildDirectory(const FScriptBuildTest& Build)
{
	std::string Error;
	const std::optional<FScriptBuildDescription> Description =
		FScriptBuildDescription::LoadFromFile(FScriptBuildDescription::GetEngineFile(), Error);
	REQUIRE_MESSAGE(Description.has_value(), Error);
	return Build.GetScriptsDirectory() / "Binaries" / FFileHelper::PathFromUtf8(Description->Configuration);
}

void LeaveLastBuild(const FScriptBuildTest& Build, std::string_view Name)
{
	FScriptBuildTest::StageGameModule(Name, GetLastBuildDirectory(Build), Build.GetProjectDirectory() / "Source");
}
