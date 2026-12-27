#include "Assets/AssetReferenceContext.h"
#include "Commands/CommandResult.h"
#include "Core/FileHelper.h"
#include "Core/FileStamp.h"
#include "Editor.h"
#include "Json/JsonReader.h"
#include "Json/JsonValue.h"
#include "Json/JsonWriter.h"
#include "Object/Class.h"
#include "Object/GarbageCollector.h"
#include "Object/ObjectGlobals.h"
#include "Platform/Process.h"
#include "Plugins/PluginManager.h"
#include "Project/Project.h"
#include "Reflection/ObjectProperties.h"
#include "Scene/Component.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scripting/GameModule.h"
#include "Scripting/GameModuleStamp.h"
#include "Scripts/ScriptBuildCommands.h"
#include "Scripts/ScriptBuildDescription.h"
#include "TestEditorObjects.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
	/**
	 * How long one program may run, in seconds, before the test ends it and fails. A compile takes seconds; a machine
	 * that is busy with other builds takes longer.
	 */
	constexpr double LongestRunSeconds = 900.0;

	constexpr std::string_view ScriptHeader = R"(#pragma once

#include "CoreMinimal.h"

#include "Object/ObjectMacros.h"
#include "Scripting/Script.h"

WCLASS()
class WCompiledCounter : public WScript
{
	WW_DECLARE_CLASS(WCompiledCounter, WScript)

public:
	WPROPERTY()
	int32 TickCount = 40;

protected:
	void Tick(double DeltaSeconds) override;
};
)";

	// The parameter is not used, which the compiler warns of and which must not fail the build of a game.
	constexpr std::string_view ScriptSource = R"(#include "Counters/CompiledCounter.h"

void WCompiledCounter::Tick(double DeltaSeconds)
{
	++TickCount;
}
)";

	// A script that is added after a build. The header tool looks for headers in every build, so it is the source file,
	// without which the module is not linked, that says whether the build finds what is new.
	constexpr std::string_view AddedHeader = R"(#pragma once

#include "CoreMinimal.h"

#include "Object/ObjectMacros.h"
#include "Scripting/Script.h"

WCLASS()
class WCompiledDoor : public WScript
{
	WW_DECLARE_CLASS(WCompiledDoor, WScript)

protected:
	void BeginPlay() override;
};
)";

	constexpr std::string_view AddedSource = R"(#include "Doors/CompiledDoor.h"

void WCompiledDoor::BeginPlay()
{
	Super::BeginPlay();
}
)";

	void WriteText(std::string_view Text, const std::filesystem::path& File)
	{
		std::string Error;
		const bool bIsWritten = FFileHelper::SaveStringToFile(Text, File, Error);
		REQUIRE_MESSAGE(bIsWritten, Error);
	}

	std::string ReadText(const std::filesystem::path& File)
	{
		std::string Text;
		std::string Error;
		const bool bIsRead = FFileHelper::LoadFileToString(File, Text, Error);
		REQUIRE_MESSAGE(bIsRead, Error);
		return Text;
	}

	/**
	 * Makes a script of a project with Script.Create, as an agent does. The editor is gone when this returns, and has
	 * loaded no scripts.
	 */
	void CreateScript(FProject Project, std::string_view Name)
	{
		FEditor Editor;
		Editor.SetProject(std::move(Project));
		FJsonValue Arguments = FJsonValue::MakeObject();
		Arguments.SetMember("Name", Name);
		const FCommandResult Result = Editor.ExecuteCommand("Script.Create", Arguments);
		REQUIRE_MESSAGE(Result.HasSucceeded(), Result.GetError());
	}

	/** Runs a program to its end, which has to come in time and be a success. */
	void RunProgram(const FProcessDescription& Description)
	{
		std::string Error;
		const std::unique_ptr<FProcess> Process = FProcess::Start(Description, Error);
		REQUIRE_MESSAGE(Process != nullptr, Error);
		const bool bHasEnded = Process->Wait(LongestRunSeconds);
		INFO("What it wrote is in ", FFileHelper::PathToUtf8(Description.OutputFile));
		REQUIRE_MESSAGE(bHasEnded, "the program did not end in time");
		// What a compiler prints need not be UTF-8, and is shown as far as it is.
		REQUIRE_MESSAGE(Process->GetExitCode() == 0, ReadText(Description.OutputFile));
	}

	/** Returns whether a log has a warning of a parameter that is not used, at a file, in one line. */
	bool HasUnusedParameterWarning(const std::string& Log, const std::filesystem::path& File)
	{
		// The compiler of Windows names a file with backslashes.
		const std::string FileText = FFileHelper::PathToUtf8(std::filesystem::path(File).make_preferred());
		std::size_t Begin = 0;
		while (Begin < Log.size())
		{
			const std::size_t End = std::min(Log.find('\n', Begin), Log.size());
			const std::string_view Line = std::string_view(Log).substr(Begin, End - Begin);
			const bool bIsTheWarning = Line.find("warning C4100") != std::string_view::npos ||
				Line.find("-Wunused-parameter") != std::string_view::npos;
			if (bIsTheWarning && Line.find(FileText) != std::string_view::npos)
			{
				return true;
			}
			Begin = End + 1;
		}
		return false;
	}

	/** Returns the files of a directory and its folders, relative to it with forward slashes, in their order. */
	std::vector<std::string> ListFiles(const std::filesystem::path& Directory)
	{
		std::vector<std::string> Files;
		for (const std::filesystem::directory_entry& Entry : std::filesystem::recursive_directory_iterator(Directory))
		{
			if (Entry.is_regular_file())
			{
				const std::optional<std::string> File =
					FFileHelper::ConvertPathToUtf8(Entry.path().lexically_relative(Directory));
				REQUIRE(File.has_value());
				Files.push_back(*File);
			}
		}
		std::ranges::sort(Files);
		return Files;
	}

	/** Returns the names of the classes in the stamp of a built module, in the order of the alphabet. */
	std::vector<std::string> ReadStampedClasses(const std::filesystem::path& BuiltDirectory)
	{
		std::string Error;
		const std::optional<FGameModuleStamp> Stamp =
			FGameModuleStamp::LoadFromFile(BuiltDirectory / FGameModuleStamp::FileName, Error);
		REQUIRE_MESSAGE(Stamp.has_value(), Error);
		std::vector<std::string> Classes = Stamp->Classes;
		std::ranges::sort(Classes);
		return Classes;
	}

	/** Loads a module, which has to have these classes, plays two frames of a scene with its counter and unloads it. */
	void PlayModule(const std::filesystem::path& BuiltDirectory,
		const std::filesystem::path& LoadDirectory,
		const std::vector<std::string>& ExpectedClasses)
	{
		std::string Error;
		const std::unique_ptr<FGameModule> Module = FGameModule::Load(BuiltDirectory, LoadDirectory, Error);
		REQUIRE_MESSAGE(Module != nullptr, Error);
		std::vector<std::string> Classes;
		for (const WClass* const Class : Module->GetClasses())
		{
			Classes.push_back(Class->GetName());
		}
		std::ranges::sort(Classes);
		CHECK(Classes == ExpectedClasses);

		WScene* const Scene = NewObject<WScene>();
		Scene->AddToRoot();
		WComponent* const Counter = Scene->CreateEntity("Counter")->AddComponentOfClass("WCompiledCounter");
		CHECK(Counter != nullptr);
		if (Counter != nullptr)
		{
			Scene->BeginPlay();
			Scene->StepFrame();
			Scene->StepFrame();
			FAssetReferenceContext Context;
			CHECK(FJsonWriter::Write(FObjectProperties::Export(*Counter, Context), EJsonFormat::Compact) ==
				R"({"TickCount":42})");
			Scene->EndPlay();
		}
		Scene->Destroy();
		Scene->RemoveFromRoot();

		Module->LetGo();
		FGarbageCollector::CollectGarbage();
		const bool bIsUnloaded = Module->Unload(Error);
		REQUIRE_MESSAGE(bIsUnloaded, Error);
	}
}

TEST_SUITE("FScriptBuildCommands")
{
	// Runs the compiler, which takes too long for the run of all tests: the CTest entry
	// WhiteWolfEditor.BuildsScripts runs it, after its session with an agent (Editor/CMakeLists.txt).
	TEST_CASE("The scripts of a project are compiled into a module that the engine loads" * doctest::skip())
	{
		const FScopedEditorTest EditorTest;

		// What an earlier run left is removed here and not at the end, so that the logs of this one can be read.
		const std::filesystem::path Directory =
			FFileHelper::PathFromUtf8(WW_TEST_OUTPUT_DIRECTORY) / "GameModuleCompile";
		std::filesystem::remove_all(Directory);
		std::filesystem::create_directories(Directory);

		// Letters of another language, a space and square brackets, all of which a person's folder can have.
		std::string Error;
		const std::optional<FProject> Project =
			FProject::Create(Directory / FFileHelper::PathFromUtf8("Башня [1]"), "Tower", Error);
		REQUIRE_MESSAGE(Project.has_value(), Error);
		const std::filesystem::path Counters = Project->GetSourceDirectory() / "Counters";
		std::filesystem::create_directories(Counters);
		WriteText(ScriptHeader, Counters / "CompiledCounter.h");
		WriteText(ScriptSource, Counters / "CompiledCounter.cpp");
		// What the editor writes for a new script is built with it, as it is.
		CreateScript(*Project, "CompiledMover");

		// The engine's own build, but for a copy of the interface file, which this test may change.
		const std::filesystem::path InterfaceFile = Directory / "WhiteWolfEngine.wwinterface";
		FJsonValue EngineBuild;
		REQUIRE(FJsonReader::Parse(ReadText(FScriptBuildDescription::GetEngineFile()), EngineBuild, Error));
		const FJsonValue* const EngineInterface = EngineBuild.FindMember("EngineInterface");
		REQUIRE(EngineInterface != nullptr);
		REQUIRE(EngineInterface->IsString());
		WriteText(ReadText(FFileHelper::PathFromUtf8(EngineInterface->GetString())), InterfaceFile);
		EngineBuild.SetMember("EngineInterface", FJsonValue(*FFileHelper::ConvertPathToUtf8(InterfaceFile)));
		WriteText(FJsonWriter::Write(EngineBuild), Directory / "GameModule.json");
		const std::optional<FScriptBuildDescription> Description =
			FScriptBuildDescription::LoadFromFile(Directory / "GameModule.json", Error);
		REQUIRE_MESSAGE(Description.has_value(), Error);

		const FScriptBuildCommands Commands =
			FScriptBuildCommands::Make(*Description, *Project, FScriptBuildCommands::MakeCompilerServerName());
		std::filesystem::create_directories(Commands.Configure.WorkingDirectory);
		RunProgram(Commands.Configure);
		RunProgram(Commands.Build);

		const std::string Log = ReadText(Commands.BuildLogFile);
		CHECK_MESSAGE(HasUnusedParameterWarning(Log, Counters / "CompiledCounter.cpp"), Log);
		const std::vector<std::string> Sources = {
			"CompiledMover.cpp", "CompiledMover.h", "Counters/CompiledCounter.cpp", "Counters/CompiledCounter.h"};
		CHECK(ListFiles(Project->GetSourceDirectory()) == Sources);

		const std::filesystem::path LoadDirectory = Commands.Configure.WorkingDirectory / "Loaded";
		const std::vector<std::string> FirstClasses = {"WCompiledCounter", "WCompiledMover"};
		CHECK(ReadStampedClasses(Commands.BuiltDirectory) == FirstClasses);
		PlayModule(Commands.BuiltDirectory, LoadDirectory, FirstClasses);

		// A script that is added in another folder is built by the next build, before which the configure is not run
		// again, as CMake notices the script itself, in the build, and one that is taken away is gone after it.
		const std::filesystem::path Doors = Project->GetSourceDirectory() / "Doors";
		std::filesystem::create_directories(Doors);
		WriteText(AddedHeader, Doors / "CompiledDoor.h");
		WriteText(AddedSource, Doors / "CompiledDoor.cpp");
		RunProgram(Commands.Build);
		const std::vector<std::string> BothClasses = {"WCompiledCounter", "WCompiledDoor", "WCompiledMover"};
		CHECK(ReadStampedClasses(Commands.BuiltDirectory) == BothClasses);
		PlayModule(Commands.BuiltDirectory, LoadDirectory, BothClasses);

		REQUIRE(std::filesystem::remove(Doors / "CompiledDoor.h"));
		REQUIRE(std::filesystem::remove(Doors / "CompiledDoor.cpp"));
		RunProgram(Commands.Build);
		CHECK(ReadStampedClasses(Commands.BuiltDirectory) == FirstClasses);

		// Once the engine's headers have changed, the module is given a stamp of the new ones. Nothing here says that
		// a header did, so nothing is compiled, and the library is the one that was there.
		const std::filesystem::path Library = Commands.BuiltDirectory /
			FFileHelper::PathFromUtf8(FPluginManager::GetLibraryFileName(FGameModule::LibraryName));
		const FFileStamp LibraryStamp = FFileStamp::Read(Library);
		const std::string OtherInterface = "0123456789abcdef";
		WriteText(OtherInterface, InterfaceFile);
		RunProgram(Commands.Build);

		const std::optional<FGameModuleStamp> Stamp =
			FGameModuleStamp::LoadFromFile(Commands.BuiltDirectory / FGameModuleStamp::FileName, Error);
		REQUIRE_MESSAGE(Stamp.has_value(), Error);
		CHECK(Stamp->EngineInterface == OtherInterface);
		CHECK(FFileStamp::Read(Library) == LibraryStamp);
		CHECK(FGameModule::Load(Commands.BuiltDirectory, LoadDirectory, Error) == nullptr);
		CHECK(Error ==
			"the game module in '" + FFileHelper::PathToUtf8(Commands.BuiltDirectory) +
				"' was built for other headers of the engine: build it again");
	}
}
