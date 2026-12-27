#include "Assets/AssetPictureResult.h"
#include "Assets/AssetPictures.h"
#include "Assets/EditedAssets.h"
#include "Commands/CommandResult.h"
#include "Core/FileHelper.h"
#include "Core/FileStamp.h"
#include "Editor.h"
#include "Input/Key.h"
#include "Json/JsonValue.h"
#include "Logging/LogMessage.h"
#include "Logging/LogVerbosity.h"
#include "Math/Vector.h"
#include "Object/Class.h"
#include "Object/GarbageCollector.h"
#include "Object/Object.h"
#include "Object/ObjectGlobals.h"
#include "Object/WeakObjectPtr.h"
#include "Platform/NativeLibrary.h"
#include "Plugins/PluginManager.h"
#include "Project/Project.h"
#include "Reflection/Function.h"
#include "Rendering/Image.h"
#include "Rendering/Material.h"
#include "Rendering/StaticMeshComponent.h"
#include "Scene/Component.h"
#include "Scene/Entity.h"
#include "Scene/MissingComponent.h"
#include "Scene/Scene.h"
#include "Scripting/GameModule.h"
#include "Scripting/GameModuleStamp.h"
#include "Scripts/ScriptBuild.h"
#include "Scripts/ScriptBuildDescription.h"
#include "Scripts/TestScriptBuilds.h"
#include "TestEditorGraphics.h"
#include "TestEditorObjects.h"
#include "TestSupport/FatalErrorException.h"
#include "TestSupport/ScopedLogCapture.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "TestSupport/ScopedTestPlugins.h"
#include "Ui/ScopedUiFrame.h"
#include "Ui/TestEditorUi.h"
#include "Viewport/TestViewportCamera.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <format>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

// The game modules of the engine's tests are what is loaded here: Second is First after somebody went on writing, with
// another StepLength and one property more in WTestGameMover, a class more and the others gone (D-136).

namespace
{
	/** Gives an editor a command, which has to succeed, and returns its result. */
	FJsonValue Execute(FEditor& Editor, std::string_view Command, std::string_view ArgumentText)
	{
		const FCommandResult Result = Editor.ExecuteCommand(Command, ParseTestJson(ArgumentText));
		REQUIRE_MESSAGE(Result.HasSucceeded(), Result.GetError());
		return Result.GetValue();
	}

	/** Creates an entity with a component of a class of the scripts, by commands. Returns the component's identifier.
	 */
	int64 AddScript(FEditor& Editor, std::string_view EntityName, std::string_view ClassName)
	{
		Execute(Editor, "Entity.Create", std::format(R"({{"Name": "{}"}})", EntityName));
		const WEntity* const Entity = Editor.GetScene().FindEntityByName(std::string(EntityName));
		REQUIRE(Entity != nullptr);
		Execute(Editor, "Component.Add", std::format(R"({{"Entity": {}, "Class": "{}"}})", Entity->GetId(), ClassName));
		REQUIRE(Entity->GetComponents().size() == 1);
		return Entity->GetComponents().front()->GetId();
	}

	void SetProperty(FEditor& Editor, int64 ObjectId, std::string_view Property, std::string_view Value)
	{
		Execute(Editor,
			"Object.SetProperty",
			std::format(R"({{"Object": {}, "Property": "{}", "Value": {}}})", ObjectId, Property, Value));
	}

	/** Returns the value of a property as JSON text. */
	std::string GetProperty(FEditor& Editor, int64 ObjectId, std::string_view Property)
	{
		return WriteTestJson(Execute(
			Editor, "Object.GetProperty", std::format(R"({{"Object": {}, "Property": "{}"}})", ObjectId, Property)));
	}

	WComponent& GetComponent(const FEditor& Editor, int64 ComponentId)
	{
		WComponent* const Component = Editor.GetScene().FindComponentById(ComponentId);
		REQUIRE(Component != nullptr);
		return *Component;
	}

	/** Returns the class and the data of a component whose class is missing, or nothing for one that is of its class.
	 */
	std::string DescribeMissing(const FEditor& Editor, int64 ComponentId)
	{
		const WMissingComponent* const Missing = Cast<WMissingComponent>(&GetComponent(Editor, ComponentId));
		return Missing == nullptr
			? std::string()
			: Missing->GetMissingClassName() + ": " + WriteTestJson(Missing->GetSavedProperties());
	}

	/** Calls a function without parameters of a component by its name, as a node calls it. */
	void CallFunction(WComponent& Component, std::string_view Name)
	{
		const FFunction* const Function = Component.GetClass()->FindFunction(Name);
		REQUIRE(Function != nullptr);
		Function->Invoke(&Component, {}, nullptr);
	}

	/** Returns the warnings and errors of a category in an editor's log, oldest first, as "Warning: Text". */
	std::vector<std::string> FindProblems(const FEditor& Editor, std::string_view Category)
	{
		std::vector<std::string> Problems;
		for (const FLogMessage& Message : Editor.GetLog().GetMessages())
		{
			const bool bIsProblem =
				Message.Verbosity == ELogVerbosity::Warning || Message.Verbosity == ELogVerbosity::Error;
			if (bIsProblem && Message.Category == Category)
			{
				Problems.push_back(
					(Message.Verbosity == ELogVerbosity::Error ? "Error: " : "Warning: ") + Message.Text);
			}
		}
		return Problems;
	}

	std::string ToText(const std::filesystem::path& Path)
	{
		return FFileHelper::PathToUtf8(Path);
	}

	/** Puts a text in the place of the library of a module, with a stamp that is true of it. */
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

	/** Loads the scripts of a module in an editor, which has to succeed. */
	void LoadInto(FEditor& Editor, const std::filesystem::path& BuiltDirectory)
	{
		std::string Error;
		const bool bIsLoaded = Editor.LoadGameModule(BuiltDirectory, Error);
		REQUIRE_MESSAGE(bIsLoaded, Error);
		CHECK(Editor.GetScriptLoadError().empty());
	}

	/** Returns the directory in which a build of a project leaves its module. */
	std::filesystem::path GetLastBuildDirectory(const FScriptBuildTest& Build)
	{
		std::string Error;
		const std::optional<FScriptBuildDescription> Description =
			FScriptBuildDescription::LoadFromFile(FScriptBuildDescription::GetEngineFile(), Error);
		REQUIRE_MESSAGE(Description.has_value(), Error);
		return Build.GetScriptsDirectory() / "Binaries" / FFileHelper::PathFromUtf8(Description->Configuration);
	}

	/** Leaves a module of the engine's tests as what was built last from the scripts of a project. */
	void LeaveLastBuild(const FScriptBuildTest& Build, std::string_view Name)
	{
		FScriptBuildTest::StageGameModule(Name, GetLastBuildDirectory(Build), Build.GetProjectDirectory() / "Source");
	}

	/** Registers a class of the test, WTestOutsideMover, that derives from WTestGameMover of the scripts. */
	WClass* RegisterOutsideMover()
	{
		FNativeClassDescription Description;
		Description.Name = "WTestOutsideMover";
		Description.Size = sizeof(WComponent);
		Description.Alignment = alignof(WComponent);
		Description.GetSuperClass = []
		{
			return WClass::FindByName("WTestGameMover");
		};
		return WClass::RegisterNativeClass(Description);
	}

	/** An editor with a project whose scripts are the game modules of the engine's tests. */
	struct FScriptReloadTest
	{
		FScriptReloadTest()
		{
			// No case leaves its scripts to the next.
			REQUIRE_FALSE(FGameModule::IsLoaded());
			Build.OpenIn(Editor);
		}

		/** Loads a module of the engine's tests, as a build of the project leaves it. */
		void Load(std::string_view Name)
		{
			LoadInto(Editor, Build.StageModule(Name));
		}

		/** Gives the editor a module that it has to refuse. Returns the reason, which has to be kept and logged. */
		std::string FindRefusal(const std::filesystem::path& BuiltDirectory)
		{
			Editor.ClearLog();
			std::string Error;
			CHECK_FALSE(Editor.LoadGameModule(BuiltDirectory, Error));
			CHECK(Editor.GetScriptLoadError() == Error);
			CHECK(FindProblems(Editor, "LogScripts") ==
				std::vector<std::string>{"Error: The scripts were not loaded: " + Error + "."});
			return Error;
		}

		/** Builds with the stand-in for CMake, which leaves a module of the engine's tests, until the build has ended.
		 */
		void RunBuild(std::string_view Name)
		{
			Build.SetSteps({"Build Copy " + ToText(Build.StageModule(Name))});
			std::string Error;
			const bool bHasStarted = Editor.StartScriptBuild(Error);
			REQUIRE_MESSAGE(bHasStarted, Error);
			FScriptBuildTest::UpdateUntilEnded(Editor);
			REQUIRE((Editor.GetScriptBuild()->GetState() == EScriptBuildState::Succeeded));
		}

		// The editor goes first, and unloads the scripts before the project's directory is removed.
		FScopedEditorTest EditorTest;
		FScriptBuildTest Build;
		FEditor Editor;
	};

	/** The class of RegisterOutsideMover, for as long as this exists. */
	class FScopedOutsideMover
	{
	public:
		FScopedOutsideMover()
			: Classes{RegisterOutsideMover()}
		{
		}

		~FScopedOutsideMover()
		{
			WClass::UnregisterClasses(Classes);
		}

		FScopedOutsideMover(const FScopedOutsideMover&) = delete;
		FScopedOutsideMover& operator=(const FScopedOutsideMover&) = delete;

	private:
		std::vector<WClass*> Classes;
	};
}

TEST_SUITE("FEditor scripts")
{
	TEST_CASE("Scripts that are loaded in the place of others keep the scene, what is selected and the history")
	{
		FScriptReloadTest Test;
		FEditor& Editor = Test.Editor;
		Test.Load("First");
		const int64 Mover = AddScript(Editor, "Door", "WTestGameMover");
		const int64 Door = GetComponent(Editor, Mover).GetOwner()->GetId();
		SetProperty(Editor, Mover, "StepLength", "3.5");
		const int64 Untouched = AddScript(Editor, "Crate", "WTestGameMover");
		const int64 Crate = GetComponent(Editor, Untouched).GetOwner()->GetId();
		Editor.SetSelection({Crate, Door});
		Editor.SetHiddenEntities({Crate});
		const FJsonValue Copied = Execute(Editor, "Entity.Copy", std::format(R"({{"Entities": [{}]}})", Door));
		const int64 SharedIdLimit = Editor.FindSharedIdLimit(Copied);
		REQUIRE(SharedIdLimit > 0);
		FViewportCamera Camera = Editor.GetViewportCamera();
		Camera.Location = FVector(4.0, 5.0, 6.0);
		Editor.SetViewportCamera(Camera);
		const std::vector<std::string> UndoNames = Editor.GetHistory().GetUndoStepNames();
		const TWeakObjectPtr<WScene> SceneBefore = &Editor.GetScene();
		// An object that nothing keeps is not what the scripts left behind.
		NewObject(WClass::FindByName("WTestGameRootedObject"));
		Editor.ClearLog();

		Test.Load("Second");

		CHECK(SceneBefore.Get() == nullptr);
		CHECK(WClass::FindByName("WTestGameCounter") == nullptr);
		CHECK(WClass::FindByName("WTestGameNew") != nullptr);
		CHECK(GetComponent(Editor, Mover).GetClass() == WClass::FindByName("WTestGameMover"));
		CHECK(GetComponent(Editor, Mover).GetOwner()->GetId() == Door);
		CHECK(GetProperty(Editor, Mover, "StepLength") == "3.5");
		CHECK(GetProperty(Editor, Mover, "bMovesUp") == "false");
		// What was saved is kept, also where it is what a new component had before.
		CHECK(GetProperty(Editor, Untouched, "StepLength") == "1.0");
		CHECK(Editor.GetSelection() == std::vector<int64>{Crate, Door});
		CHECK(Editor.GetHiddenEntities() == std::vector<int64>{Crate});
		CHECK(Editor.FindSharedIdLimit(Copied) == SharedIdLimit);
		CHECK(Editor.GetViewportCamera() == Camera);
		CHECK(Editor.GetHistory().GetUndoStepNames() == UndoNames);
		CHECK_FALSE(Editor.GetHistory().CanRedo());
		CHECK(FindProblems(Editor, "LogScripts").empty());
		CHECK(FindProblems(Editor, "LogScene").empty());

		// The load is no step, also not one that the next command finds.
		SetProperty(Editor, Mover, "bMovesUp", "true");
		CHECK(Editor.GetHistory().GetUndoStepNames().size() == UndoNames.size() + 1);
	}

	TEST_CASE("Each value of a property that the new scripts do not have is warned about once, and is gone")
	{
		FScriptReloadTest Test;
		Test.Load("Second");
		const int64 First = AddScript(Test.Editor, "Door", "WTestGameMover");
		const int64 Second = AddScript(Test.Editor, "Crate", "WTestGameMover");
		SetProperty(Test.Editor, Second, "bMovesUp", "true");
		Test.Editor.ClearLog();

		Test.Load("First");

		const std::vector<std::string> Warnings = FindProblems(Test.Editor, "LogScene");
		REQUIRE(Warnings.size() == 2);
		for (const std::string& Warning : Warnings)
		{
			CAPTURE(Warning);
			CHECK(Warning.find("bMovesUp") != std::string::npos);
		}
		CHECK(GetProperty(Test.Editor, First, "StepLength") == "2.0");

		Test.Editor.ClearLog();
		Test.Load("Second");
		CHECK(FindProblems(Test.Editor, "LogScene").empty());
		CHECK(GetProperty(Test.Editor, Second, "bMovesUp") == "false");
	}

	TEST_CASE("A component whose class the new scripts do not have is kept with its data, and is back with its class")
	{
		FScriptReloadTest Test;
		Test.Load("First");
		const int64 Component = AddScript(Test.Editor, "Door", "WTestGameOnlyFirst");
		SetProperty(Test.Editor, Component, "Note", R"("mind the step")");

		Test.Load("Second");
		CHECK(DescribeMissing(Test.Editor, Component) == R"(WTestGameOnlyFirst: {"Note":"mind the step"})");

		Test.Load("First");
		CHECK(DescribeMissing(Test.Editor, Component).empty());
		CHECK(GetComponent(Test.Editor, Component).GetClass()->GetName() == "WTestGameOnlyFirst");
		CHECK(GetProperty(Test.Editor, Component, "Note") == R"("mind the step")");
	}

	TEST_CASE("What was done before the scripts were loaded again is undone and redone after it")
	{
		FScriptReloadTest Test;
		Test.Load("First");
		const int64 Mover = AddScript(Test.Editor, "Door", "WTestGameMover");
		SetProperty(Test.Editor, Mover, "StepLength", "3.0");
		SetProperty(Test.Editor, Mover, "StepLength", "4.0");
		REQUIRE(Test.Editor.Undo().has_value());

		Test.Load("Second");

		CHECK(GetProperty(Test.Editor, Mover, "StepLength") == "3.0");
		CHECK(Test.Editor.Redo().has_value());
		CHECK(GetProperty(Test.Editor, Mover, "StepLength") == "4.0");
		CHECK(Test.Editor.Undo().has_value());
		CHECK(Test.Editor.Undo().has_value());
		CHECK(GetProperty(Test.Editor, Mover, "StepLength") == "1.0");
		CHECK(GetComponent(Test.Editor, Mover).GetClass() == WClass::FindByName("WTestGameMover"));
	}

	TEST_CASE("The assets that the scene uses stay loaded while scripts are, and are let go of with the scene after")
	{
		FScriptReloadTest Test;
		Test.Load("First");
		Execute(Test.Editor, "Asset.CreateMaterial", R"({"Path": "Red.wwmaterial"})");
		const int64 Mesh = AddScript(Test.Editor, "Door", "WStaticMeshComponent");
		SetProperty(Test.Editor, Mesh, "Material", R"("Red.wwmaterial")");
		const TWeakObjectPtr<WMaterial> Material =
			Cast<WStaticMeshComponent>(&GetComponent(Test.Editor, Mesh))->Material.Get();
		REQUIRE(Material.IsValid());
		const std::string State = Test.Editor.GetHistory().GetCurrentState();
		// As while another program writes the file: it cannot be read at this moment.
		REQUIRE(std::filesystem::remove(Test.Build.GetProjectDirectory() / "Content" / "Red.wwmaterial"));
		Test.Editor.ClearLog();

		Test.Load("Second");

		REQUIRE(Material.IsValid());
		CHECK(Cast<WStaticMeshComponent>(&GetComponent(Test.Editor, Mesh))->Material.Get() == Material.Get());
		CHECK(FindProblems(Test.Editor, "LogScene").empty());
		CHECK(FindProblems(Test.Editor, "LogAssets").empty());
		CHECK(Test.Editor.GetHistory().GetCurrentState() == State);

		// The load keeps nothing of its own once it is done.
		Execute(Test.Editor, "Scene.New", "{}");
		FGarbageCollector::CollectGarbage();
		CHECK_FALSE(Material.IsValid());
	}

	TEST_CASE("A change of a material that is not saved stays while scripts are loaded, and can be undone after")
	{
		FScriptReloadTest Test;
		Test.Load("First");
		Execute(Test.Editor, "Asset.CreateMaterial", R"({"Path": "Red.wwmaterial"})");
		const auto GetRoughness = [&Test]()
		{
			const FJsonValue Values = Execute(Test.Editor, "Asset.GetProperties", R"({"Asset": "Red.wwmaterial"})");
			return Values.FindMember("Properties")->FindMember("Roughness")->GetNumber();
		};
		const double Before = GetRoughness();
		REQUIRE(Before != 0.25);
		Execute(
			Test.Editor, "Asset.SetProperty", R"({"Asset": "Red.wwmaterial", "Property": "Roughness", "Value": 0.25})");

		Test.Load("Second");

		CHECK(GetRoughness() == 0.25);
		CHECK(Test.Editor.GetEditedAssets().HasUnsavedChanges("Red.wwmaterial"));
		CHECK(Test.Editor.Undo() == "Asset.SetProperty");
		CHECK(GetRoughness() == Before);
		CHECK_FALSE(Test.Editor.GetEditedAssets().HasUnsavedChanges("Red.wwmaterial"));
	}

	TEST_CASE("A change without a command and an open step are steps before scripts are loaded, which are none")
	{
		FScriptReloadTest Test;
		Test.Editor.BeginStep("Build a House");
		Test.Editor.GetScene().CreateEntity("House");
		Test.Load("First");
		CHECK_FALSE(Test.Editor.IsStepOpen());
		CHECK(Test.Editor.GetScene().FindEntityByName("House") != nullptr);
		CHECK(Test.Editor.GetHistory().GetUndoStepNames() == std::vector<std::string>{"Build a House"});

		Test.Editor.GetScene().CreateEntity("Garden");
		Test.Load("Second");
		CHECK(Test.Editor.GetScene().FindEntityByName("Garden") != nullptr);
		CHECK(Test.Editor.GetHistory().GetUndoStepNames() ==
			std::vector<std::string>{std::string(FEditor::DirectChangeStepName), "Build a House"});
	}

	TEST_CASE("What the scripts left behind is let go of with a warning for each, and the new ones are loaded")
	{
		FScriptReloadTest Test;
		Test.Load("First");
		const int64 Rooter = AddScript(Test.Editor, "Door", "WTestGameRooter");

		SUBCASE("An object that a game has put into the root set")
		{
			SetProperty(Test.Editor, Rooter, "bRootsAnObject", "true");
			Test.Editor.StartPlay();
			Test.Editor.StopPlay();
			Test.Editor.ClearLog();
			Test.Load("Second");
			CHECK(FindProblems(Test.Editor, "LogScripts") ==
				std::vector<std::string>{
					"Warning: The scripts kept objects of the class WTestGameRootedObject: 1, 1 of "
					"them in the root set. They were destroyed."});
		}
		SUBCASE("Sinks of the log")
		{
			CallFunction(GetComponent(Test.Editor, Rooter), "AddOwnSink");
			CallFunction(GetComponent(Test.Editor, Rooter), "AddMemorySink");
			Test.Editor.ClearLog();
			Test.Load("Second");
			CHECK(FindProblems(Test.Editor, "LogScripts") ==
				std::vector<std::string>{"Warning: The scripts had added sinks to the log: 2. They were removed."});
		}
		SUBCASE("A handler of fatal errors")
		{
			CallFunction(GetComponent(Test.Editor, Rooter), "SetFatalErrorHandler");
			Test.Editor.ClearLog();
			Test.Load("Second");
			CHECK(FindProblems(Test.Editor, "LogScripts") ==
				std::vector<std::string>{
					"Warning: The scripts had set the handler of fatal errors. The default handler "
					"took its place."});
		}
		CHECK(WClass::FindByName("WTestGameNew") != nullptr);
		CHECK(WClass::FindByName("WTestGameRootedObject") == nullptr);
	}

	TEST_CASE("Scripts from which a class that is not theirs derives stay loaded, with the scene, and the load fails")
	{
		FScriptReloadTest Test;
		Test.Load("First");
		const int64 Mover = AddScript(Test.Editor, "Door", "WTestGameMover");
		const std::filesystem::path Second = Test.Build.StageModule("Second");
		{
			const FScopedOutsideMover Outside;
			CHECK(Test.FindRefusal(Second) ==
				"the game module cannot be unloaded: the class WTestOutsideMover, which is not its own, derives from "
				"its class WTestGameMover");
			CHECK(WClass::FindByName("WTestGameNew") == nullptr);
			CHECK(WClass::FindByName("WTestGameCounter") != nullptr);
			CHECK(GetComponent(Test.Editor, Mover).GetClass() == WClass::FindByName("WTestGameMover"));
			CHECK(GetProperty(Test.Editor, Mover, "StepLength") == "1.0");
		}

		// Nothing keeps them any longer, and the reason of the last failure is forgotten.
		LoadInto(Test.Editor, Second);
		CHECK(WClass::FindByName("WTestGameNew") != nullptr);
	}

	TEST_CASE("Scripts that cannot be unloaded have been made to let go of what they left behind all the same")
	{
		FScriptReloadTest Test;
		Test.Load("First");
		const int64 Rooter = AddScript(Test.Editor, "Door", "WTestGameRooter");
		CallFunction(GetComponent(Test.Editor, Rooter), "AddOwnSink");
		const std::filesystem::path Second = Test.Build.StageModule("Second");
		const FScopedOutsideMover Outside;
		Test.Editor.ClearLog();

		std::string Error;
		CHECK_FALSE(Test.Editor.LoadGameModule(Second, Error));

		CHECK(FindProblems(Test.Editor, "LogScripts") ==
			std::vector<std::string>{"Warning: The scripts had added sinks to the log: 1. They were removed.",
				"Error: The scripts were not loaded: the game module cannot be unloaded: the class WTestOutsideMover, "
				"which is not its own, derives from its class WTestGameMover."});
		CHECK(WClass::FindByName("WTestGameNew") == nullptr);
		CHECK(GetComponent(Test.Editor, Rooter).GetClass() == WClass::FindByName("WTestGameRooter"));
	}

	TEST_CASE("Where the system cannot load the new scripts, those before are loaded again")
	{
		FScriptReloadTest Test;
		const std::filesystem::path NoLibrary = Test.Build.StageModule("Second");
		SpoilLibrary(NoLibrary);

		// There are none before.
		const std::string Reason = Test.FindRefusal(NoLibrary);
		CHECK(Reason.starts_with("cannot load the library '"));
		CHECK_FALSE(FGameModule::IsLoaded());

		Test.Load("First");
		const int64 Mover = AddScript(Test.Editor, "Door", "WTestGameMover");
		const std::string ReasonAfterFirst = Test.FindRefusal(NoLibrary);
		CHECK(ReasonAfterFirst.starts_with("cannot load the library '"));
		CHECK(ReasonAfterFirst.find("the scripts before") == std::string::npos);
		CHECK(WClass::FindByName("WTestGameCounter") != nullptr);
		CHECK(GetComponent(Test.Editor, Mover).GetClass() == WClass::FindByName("WTestGameMover"));

		// The copy that they were loaded from is one that they can be loaded from no more: no scripts are loaded.
		const std::filesystem::path Loaded = Test.Build.GetScriptsDirectory() / "Loaded";
		int32 StampCount = 0;
		for (const std::filesystem::directory_entry& Entry : std::filesystem::directory_iterator(Loaded))
		{
			StampCount += std::filesystem::remove(Entry.path() / FGameModuleStamp::FileName) ? 1 : 0;
		}
		REQUIRE(StampCount == 1);
		const std::string ReasonOfBoth = Test.FindRefusal(NoLibrary);
		CHECK(ReasonOfBoth.starts_with("cannot load the library '"));
		CHECK(ReasonOfBoth.find("; nor can the scripts before be loaded again: cannot open '") != std::string::npos);
		CHECK_FALSE(FGameModule::IsLoaded());
		CHECK(DescribeMissing(Test.Editor, Mover) == R"(WTestGameMover: {"StepLength":1.0})");

		Test.Load("Second");
		CHECK(DescribeMissing(Test.Editor, Mover).empty());
	}

	TEST_CASE("The scripts of the project before do not come back where those of the project that is open fail")
	{
		FScriptReloadTest Test;
		Test.Load("First");
		const FScriptBuildTest Other;
		Other.OpenIn(Test.Editor);
		const std::filesystem::path NoLibrary = Other.StageModule("Second");
		SpoilLibrary(NoLibrary);
		CHECK(Test.FindRefusal(NoLibrary).find("; nor can the scripts before be loaded again: the game module in '") !=
			std::string::npos);
		CHECK_FALSE(FGameModule::IsLoaded());
	}

	TEST_CASE("A module that is not the project's is refused, and the scripts and the scene are left alone")
	{
		FScriptReloadTest Test;
		Test.Load("First");
		const WScene* const Scene = &Test.Editor.GetScene();
		const std::string Source = ToText(Test.Build.GetProjectDirectory() / "Source");
		const FScopedTempDirectory Directory;
		const auto CheckRefused = [&](const std::filesystem::path& Built, const std::string& BuiltFrom)
		{
			CHECK(Test.FindRefusal(Built) ==
				"the game module in '" + ToText(Built) + "' was built from the scripts in '" + BuiltFrom +
					"', and those of the project are in '" + Source + "'");
			CHECK(&Test.Editor.GetScene() == Scene);
			CHECK(WClass::FindByName("WTestGameCounter") != nullptr);
		};

		// As the engine's build left it, from the sources of the engine's tests.
		std::string Error;
		const std::filesystem::path AsBuilt =
			FNativeLibrary::GetEngineLibraryPath().parent_path() / "TestGameModules" / "Second";
		const std::optional<FGameModuleStamp> Stamp =
			FGameModuleStamp::LoadFromFile(AsBuilt / FGameModuleStamp::FileName, Error);
		REQUIRE_MESSAGE(Stamp.has_value(), Error);
		CheckRefused(AsBuilt, Stamp->SourceDirectory);

		// Of another project, whose sources are there.
		const std::optional<FProject> Other = FProject::Create(Directory.GetPath() / "Other", "Other", Error);
		REQUIRE_MESSAGE(Other.has_value(), Error);
		const std::filesystem::path OfOther = Directory.GetPath() / "OfOther";
		FScriptBuildTest::StageGameModule("Second", OfOther, Other->GetSourceDirectory());
		CheckRefused(OfOther, *FFileHelper::ConvertPathToUtf8(Other->GetSourceDirectory()));

		// Of a directory that is gone.
		const std::filesystem::path OfGone = Directory.GetPath() / "OfGone";
		FScriptBuildTest::StageGameModule("Second", OfGone, Directory.GetPath() / "Gone");
		CheckRefused(OfGone, *FFileHelper::ConvertPathToUtf8(Directory.GetPath() / "Gone"));
	}

	TEST_CASE("A module whose sources are the project's under another spelling is loaded")
	{
		FScriptReloadTest Test;
		const FScopedTempDirectory Directory;
		const std::filesystem::path Built = Directory.GetPath() / "Built";
		FScriptBuildTest::StageGameModule("First", Built, Test.Build.GetProjectDirectory() / "." / "Source");
		LoadInto(Test.Editor, Built);
		CHECK(WClass::FindByName("WTestGameCounter") != nullptr);
	}

	TEST_CASE("A module that does not fit is refused before anything is let go of")
	{
		FScriptReloadTest Test;
		Test.Load("First");
		const WScene* const Scene = &Test.Editor.GetScene();
		const std::filesystem::path Second = Test.Build.StageModule("Second");
		std::filesystem::remove(Second / FGameModuleStamp::FileName);
		CHECK(Test.FindRefusal(Second).starts_with("cannot open '"));
		CHECK(Test.FindRefusal("Relative").starts_with("the directory of a game module must be a whole path"));
		CHECK(&Test.Editor.GetScene() == Scene);
		CHECK(WClass::FindByName("WTestGameCounter") != nullptr);
	}

	TEST_CASE("Without a project no scripts are loaded, and the reason of a failure goes with its project")
	{
		FScriptReloadTest Test;
		{
			FEditor Empty;
			std::string Error;
			CHECK_FALSE(Empty.LoadGameModule(Test.Build.StageModule("First"), Error));
			CHECK(Error == "no project is open, whose scripts a game module could be");
			CHECK(Empty.GetScriptLoadError() == Error);
			CHECK_FALSE(FGameModule::IsLoaded());
		}

		CHECK_FALSE(Test.FindRefusal("Relative").empty());
		Test.Build.OpenIn(Test.Editor);
		CHECK(Test.Editor.GetScriptLoadError().empty());
	}

	TEST_CASE("The picture of a prefab with a script does not keep the scripts from being loaded again")
	{
		FScriptReloadTest Test;
		OpenValidatedGraphics(Test.Editor);
		Test.Load("First");
		std::string Error;
		REQUIRE_MESSAGE(FFileHelper::SaveStringToFile(
							R"({"Format": "WhiteWolfPrefab", "Version": 2, "Entities": [
			{"Id": 1, "Properties": {"Name": "Crate"}, "Components": [
				{"Id": 2, "Class": "WTestGameMover", "Properties": {"StepLength": 5.0}},
				{"Id": 3, "Class": "WStaticMeshComponent", "Properties": {"Mesh": "Engine/Shapes#Cube"}}]}]})",
							Test.Build.GetProjectDirectory() / "Content" / "Crate.wwprefab",
							Error),
			Error);
		FImage Picture;
		const EAssetPictureResult Result =
			Test.Editor.GetAssetPictures().Draw(Test.Editor.GetGraphics(), "Crate.wwprefab", 16, Picture, Error);
		REQUIRE_MESSAGE(Result == EAssetPictureResult::Drawn, Error);
		Test.Editor.ClearLog();

		Test.Load("Second");

		CHECK(WClass::FindByName("WTestGameNew") != nullptr);
		CHECK(FindProblems(Test.Editor, "LogScripts").empty());
	}

	TEST_CASE("The arrow of a value of a script puts back the value of the scripts that are loaded now")
	{
		const FScriptBuildTest Build;
		const std::filesystem::path First = Build.StageModule("First");
		const std::filesystem::path Second = Build.StageModule("Second");
		FEditorUiTest Test;
		Build.OpenIn(Test.Editor);
		LoadInto(Test.Editor, First);
		const int64 Mover = AddScript(Test.Editor, "Door", "WTestGameMover");
		Test.Editor.SetSelection({GetComponent(Test.Editor, Mover).GetOwner()->GetId()});
		const std::string Arrow = std::format("Details/{}/StepLength/Reset", Mover);

		// Several times, as a class that is registered may be put where the one before was or somewhere else.
		for (int32 Count = 0; Count < 4; ++Count)
		{
			const bool bIsFirst = Count % 2 == 0;
			CAPTURE(Count);
			LoadInto(Test.Editor, bIsFirst ? First : Second);
			SetProperty(Test.Editor, Mover, "StepLength", "9.0");
			Test.DrawFrames(3);
			Test.Click(Arrow);
			CHECK(GetProperty(Test.Editor, Mover, "StepLength") == (bIsFirst ? "1.0" : "2.0"));
			CHECK_FALSE(Test.HasItem(Arrow));
		}
	}

	TEST_CASE("Update loads what a build has made, each build in the place of the one before")
	{
		FScriptReloadTest Test;
		Test.RunBuild("First");
		CHECK_FALSE(Test.Editor.AreScriptsWaiting());
		CHECK(WClass::FindByName("WTestGameCounter") != nullptr);
		const int64 Mover = AddScript(Test.Editor, "Door", "WTestGameMover");
		const uint64 Revision = WClass::GetRegistryRevision();
		Test.Editor.Update();
		CHECK(WClass::GetRegistryRevision() == Revision);

		// The build writes over the files that the scripts were loaded from.
		Test.RunBuild("Second");
		CHECK_FALSE(Test.Editor.AreScriptsWaiting());
		CHECK(WClass::FindByName("WTestGameCounter") == nullptr);
		CHECK(GetProperty(Test.Editor, Mover, "bMovesUp") == "false");
		CHECK(Test.Editor.GetScriptLoadError().empty());
	}

	TEST_CASE("What a build has made waits for the game to stop, and is loaded by the Update after")
	{
		FScriptReloadTest Test;
		Test.Load("First");
		const int64 Mover = AddScript(Test.Editor, "Door", "WTestGameMover");
		Test.Editor.StartPlay();
		Test.RunBuild("Second");
		CHECK(Test.Editor.AreScriptsWaiting());
		Test.Editor.StepPlay(2);
		Test.Editor.PausePlay();
		Test.Editor.Update();
		CHECK(Test.Editor.AreScriptsWaiting());
		CHECK(WClass::FindByName("WTestGameCounter") != nullptr);
		CHECK(GetComponent(Test.Editor, Mover).GetOwner()->GetWorldLocation() == FVector(2.0, 0.0, 0.0));

		Test.Editor.StopPlay();
		CHECK(Test.Editor.AreScriptsWaiting());
		CHECK(WClass::FindByName("WTestGameCounter") != nullptr);

		Test.Editor.Update();
		CHECK_FALSE(Test.Editor.AreScriptsWaiting());
		CHECK(WClass::FindByName("WTestGameNew") != nullptr);
		CHECK(GetComponent(Test.Editor, Mover).GetClass() == WClass::FindByName("WTestGameMover"));
	}

	TEST_CASE("What a build has made waits for another build to end, and is loaded also where that one fails")
	{
		FScriptReloadTest Test;
		Test.Load("First");
		Test.Editor.StartPlay();
		Test.RunBuild("Second");
		Test.Build.SetSteps({"Build Sleep 20000"});
		Test.Editor.SetScriptBuildDescription(Test.Build.GetDescriptionFile(), 0.001);
		std::string Error;
		const bool bHasStarted = Test.Editor.StartScriptBuild(Error);
		REQUIRE_MESSAGE(bHasStarted, Error);
		REQUIRE(Test.Editor.GetScriptBuild()->IsRunning());
		CHECK(Test.Editor.AreScriptsWaiting());

		FScriptBuildTest::UpdateUntilEnded(Test.Editor);
		CHECK((Test.Editor.GetScriptBuild()->GetState() == EScriptBuildState::TimedOut));
		CHECK(Test.Editor.AreScriptsWaiting());
		Test.Editor.StopPlay();
		Test.Editor.Update();
		CHECK_FALSE(Test.Editor.AreScriptsWaiting());
		CHECK(WClass::FindByName("WTestGameNew") != nullptr);
	}

	TEST_CASE("Nothing is loaded while a build runs")
	{
		FScriptReloadTest Test;
		Test.Load("First");
		Test.Editor.StartPlay();
		Test.RunBuild("Second");
		Test.Build.SetSteps({"Build Sleep 20000"});
		std::string Error;
		const bool bHasStarted = Test.Editor.StartScriptBuild(Error);
		REQUIRE_MESSAGE(bHasStarted, Error);
		Test.Editor.StopPlay();
		Test.Editor.Update();
		REQUIRE(Test.Editor.GetScriptBuild()->IsRunning());
		CHECK(Test.Editor.AreScriptsWaiting());
		CHECK(WClass::FindByName("WTestGameCounter") != nullptr);
	}

	TEST_CASE("What a build has made waits for a drag of the gizmo to end")
	{
		const FScriptBuildTest Build;
		FEditorUiTest Test;
		Build.OpenIn(Test.Editor);
		LoadInto(Test.Editor, Build.StageModule("First"));
		LookFromFront(Test.Editor);
		const int64 Mover = AddScript(Test.Editor, "Door", "WTestGameMover");
		Test.Editor.SetSelection({GetComponent(Test.Editor, Mover).GetOwner()->GetId()});
		Test.DrawFrame();
		const FVector2D Handle = Test.RequireItem("Viewport/Gizmo/X").GetCenter();
		Test.HoldDragBetween(Handle, Handle + FVector2D(40.0, 0.0));
		REQUIRE(Test.Editor.IsStepOpen());

		Build.SetSteps({"Build Copy " + ToText(Build.StageModule("Second"))});
		std::string Error;
		const bool bHasStarted = Test.Editor.StartScriptBuild(Error);
		REQUIRE_MESSAGE(bHasStarted, Error);
		FScriptBuildTest::UpdateUntilEnded(Test.Editor);
		Test.MoveMouse(Handle + FVector2D(60.0, 0.0));
		CHECK(Test.Editor.IsStepOpen());
		CHECK(Test.Editor.AreScriptsWaiting());
		CHECK(WClass::FindByName("WTestGameCounter") != nullptr);

		Test.ReleaseMouseButton();
		CHECK_FALSE(Test.Editor.AreScriptsWaiting());
		CHECK(WClass::FindByName("WTestGameNew") != nullptr);
		CHECK(GetComponent(Test.Editor, Mover).GetOwner()->GetWorldLocation().x > 0.0);
		CHECK(Test.Editor.GetHistory().GetUndoStepNames().front() == "Move");
	}

	TEST_CASE("A game that is stopped from the toolbar while scripts wait is followed by them in the next frame")
	{
		const FScriptBuildTest Build;
		FEditorUiTest Test;
		Build.OpenIn(Test.Editor);
		LoadInto(Test.Editor, Build.StageModule("First"));
		AddScript(Test.Editor, "Door", "WTestGameMover");
		Test.Editor.StartPlay();
		Build.SetSteps({"Build Copy " + ToText(Build.StageModule("Second"))});
		std::string Error;
		const bool bHasStarted = Test.Editor.StartScriptBuild(Error);
		REQUIRE_MESSAGE(bHasStarted, Error);
		FScriptBuildTest::UpdateUntilEnded(Test.Editor);
		Test.DrawFrames(2);
		REQUIRE(Test.Editor.AreScriptsWaiting());

		Test.Click("Toolbar/Stop");

		CHECK_FALSE(Test.Editor.IsPlaying());
		CHECK_FALSE(Test.Editor.AreScriptsWaiting());
		CHECK(WClass::FindByName("WTestGameNew") != nullptr);
	}

	TEST_CASE("The end of the editor unloads the scripts, with a warning for what they left behind")
	{
		const FScopedEditorTest EditorTest;
		const FScriptBuildTest Build;
		const FScopedLogCapture Capture;
		{
			FEditor Editor;
			Build.OpenIn(Editor);
			LoadInto(Editor, Build.StageModule("First"));
			const int64 Rooter = AddScript(Editor, "Door", "WTestGameRooter");
			SetProperty(Editor, Rooter, "bRootsAnObject", "true");
			// The game is still played when the editor goes.
			Editor.StartPlay();
		}
		CHECK_FALSE(FGameModule::IsLoaded());
		CHECK(WClass::FindByName("WTestGameRooter") == nullptr);
		const std::vector<FLogMessage> Messages = Capture.GetMessages();
		CHECK(std::ranges::count_if(Messages,
				  [](const FLogMessage& Message)
				  { return Message.Category == "LogScripts" && Message.Verbosity == ELogVerbosity::Warning; }) == 1);
	}

	TEST_CASE("The scripts of a project that is opened take the place of those before at the next Update")
	{
		const FScriptBuildTest Other;
		FScriptReloadTest Test;
		Test.Load("First");
		AddScript(Test.Editor, "Door", "WTestGameMover");
		LeaveLastBuild(Other, "Second");
		Test.Editor.ClearLog();

		Other.OpenIn(Test.Editor);
		CHECK(WClass::FindByName("WTestGameCounter") != nullptr);
		CHECK(WClass::FindByName("WTestGameNew") == nullptr);

		Test.Editor.Update();
		CHECK(WClass::FindByName("WTestGameCounter") == nullptr);
		CHECK(WClass::FindByName("WTestGameNew") != nullptr);
		CHECK_FALSE(Test.Editor.AreScriptsWaiting());
		CHECK(Test.Editor.GetScriptLoadError().empty());
		CHECK(FindProblems(Test.Editor, "LogScripts").empty());
		CHECK(Test.Editor.GetScene().GetRootEntities().empty());

		// They are taken up once.
		const uint64 Revision = WClass::GetRegistryRevision();
		Test.Editor.Update();
		CHECK(WClass::GetRegistryRevision() == Revision);
	}

	TEST_CASE("The scripts of the project before are unloaded where the one that is opened has none that were built")
	{
		const FScriptBuildTest Other;
		FScriptReloadTest Test;
		Test.Load("First");
		// A directory in which no build came to its end.
		std::filesystem::create_directories(GetLastBuildDirectory(Other));
		Test.Editor.ClearLog();
		Other.OpenIn(Test.Editor);
		Test.Editor.Update();
		CHECK_FALSE(FGameModule::IsLoaded());
		CHECK(Test.Editor.GetScriptLoadError().empty());
		CHECK(FindProblems(Test.Editor, "LogScripts").empty());
	}

	TEST_CASE("Scripts that take the name of a class of a plugin are refused, and those that are loaded stay")
	{
		const FScopedTempDirectory PluginRoot;
		const std::filesystem::path PluginDirectory = PluginRoot.GetPath() / "Plugins";
		WriteUnloadablePlugin(PluginDirectory, "Taken", "[]", R"(["WTestGameNew"])");
		const FScopedTestPlugins Plugins(PluginDirectory);
		FScriptReloadTest Test;
		Test.Load("First");
		const std::filesystem::path Second = Test.Build.StageModule("Second");

		CHECK(Test.FindRefusal(Second) ==
			"the game module in '" + ToText(Second) +
				"' has a class WTestGameNew, and so has the plugin Taken, whether or not it is active");

		CHECK(FGameModule::IsLoaded());
		CHECK(WClass::FindByName("WTestGameOnlyFirst") != nullptr);
		CHECK(WClass::FindByName("WTestGameNew") == nullptr);
	}

	TEST_CASE("What was built last and does not fit is not loaded with the project, with a warning")
	{
		// No plugins, until a case has one come to the build.
		const FScopedTempDirectory PluginRoot;
		const std::filesystem::path PluginDirectory = PluginRoot.GetPath() / "Plugins";
		const FScopedTestPlugins Plugins(PluginDirectory);
		FScriptReloadTest Test;
		LeaveLastBuild(Test.Build, "First");
		const std::filesystem::path Built = GetLastBuildDirectory(Test.Build);
		std::string Expected;
		SUBCASE("A library that is not that of its stamp")
		{
			std::string Error;
			const std::filesystem::path Library =
				Built / FFileHelper::PathFromUtf8(FPluginManager::GetLibraryFileName(FGameModule::LibraryName));
			REQUIRE_MESSAGE(FFileHelper::SaveStringToFile("Another library.\n", Library, Error), Error);
			REQUIRE_FALSE(FGameModule::CheckBuild(Built, nullptr, Expected));
		}
		SUBCASE("Sources that are somewhere else, as before the project was moved")
		{
			FScriptBuildTest::StageGameModule("First", Built, Test.Build.GetProjectDirectory() / "Before");
			Expected = "the game module in '" + ToText(Built) + "' was built from the scripts in '" +
				*FFileHelper::ConvertPathToUtf8(Test.Build.GetProjectDirectory() / "Before") +
				"', and those of the project are in '" + ToText(Test.Build.GetProjectDirectory() / "Source") + "'";
		}
		SUBCASE("A class of the name of one of a plugin that has come to the build")
		{
			WriteUnloadablePlugin(PluginDirectory, "Taken", "[]", R"(["WTestGameOnlyFirst"])");
			FPluginManager::SetDirectory(PluginDirectory);
			Expected = "the game module in '" + ToText(Built) +
				"' has a class WTestGameOnlyFirst, and so has the plugin Taken, whether or not it is active";
		}
		Test.Editor.ClearLog();
		Test.Editor.Update();
		CHECK_FALSE(FGameModule::IsLoaded());
		CHECK_FALSE(Test.Editor.AreScriptsWaiting());
		CHECK(Test.Editor.GetScriptLoadError() == Expected);
		CHECK(FindProblems(Test.Editor, "LogScripts") ==
			std::vector<std::string>{
				"Warning: The scripts that were built last are not loaded, and have to be built again: " + Expected +
				"."});

		Test.RunBuild("Second");
		CHECK(WClass::FindByName("WTestGameNew") != nullptr);
		CHECK(Test.Editor.GetScriptLoadError().empty());
	}

	TEST_CASE("A build that ends before the scripts of the project are taken up and does not fit is complained of once")
	{
		FScriptReloadTest Test;
		const std::filesystem::path Unfit = Test.Build.StageModule("Second");
		SpoilLibrary(Unfit);
		std::string Error;
		REQUIRE_MESSAGE(FFileHelper::SaveStringToFile("{}", Unfit / FGameModuleStamp::FileName, Error), Error);
		Test.Build.SetSteps({"Build Copy " + ToText(Unfit)});
		const bool bHasStarted = Test.Editor.StartScriptBuild(Error);
		REQUIRE_MESSAGE(bHasStarted, Error);
		FScriptBuildTest::UpdateUntilEnded(Test.Editor);
		const std::vector<std::string> Problems = FindProblems(Test.Editor, "LogScripts");
		REQUIRE(Problems.size() == 1);
		CHECK(Problems[0] == "Error: The scripts were not loaded: " + Test.Editor.GetScriptLoadError() + ".");
	}

	TEST_CASE("The scripts of a project that is opened wait for a game, a step and a build that begin before an Update")
	{
		const FScriptBuildTest Other;
		FScriptReloadTest Test;
		Test.Load("First");
		LeaveLastBuild(Other, "Second");
		Other.OpenIn(Test.Editor);
		SUBCASE("A game")
		{
			Test.Editor.StartPlay();
			Test.Editor.Update();
			CHECK(WClass::FindByName("WTestGameCounter") != nullptr);
			Test.Editor.StopPlay();
		}
		SUBCASE("A step")
		{
			Test.Editor.BeginStep("Build a House");
			Test.Editor.Update();
			CHECK(WClass::FindByName("WTestGameCounter") != nullptr);
			Test.Editor.EndStep();
		}
		SUBCASE("A build, which fails")
		{
			Other.SetSteps({"Build Exit 1"});
			std::string Error;
			const bool bHasStarted = Test.Editor.StartScriptBuild(Error);
			REQUIRE_MESSAGE(bHasStarted, Error);
			// However soon the configure ends, the build that follows it runs after this.
			Test.Editor.Update();
			REQUIRE(Test.Editor.GetScriptBuild()->IsRunning());
			CHECK(WClass::FindByName("WTestGameCounter") != nullptr);
			FScriptBuildTest::UpdateUntilEnded(Test.Editor);
			CHECK((Test.Editor.GetScriptBuild()->GetState() == EScriptBuildState::Failed));
		}
		SUBCASE("A build, which succeeds")
		{
			LeaveLastBuild(Other, "First");
			Other.SetSteps({"Build Copy " + ToText(Other.StageModule("Second"))});
			std::string Error;
			const bool bHasStarted = Test.Editor.StartScriptBuild(Error);
			REQUIRE_MESSAGE(bHasStarted, Error);
			Test.Editor.Update();
			REQUIRE(Test.Editor.GetScriptBuild()->IsRunning());
			CHECK(WClass::FindByName("WTestGameCounter") != nullptr);
			FScriptBuildTest::UpdateUntilEnded(Test.Editor);
		}
		Test.Editor.Update();
		CHECK(WClass::FindByName("WTestGameCounter") == nullptr);
		CHECK(WClass::FindByName("WTestGameNew") != nullptr);
		CHECK(Test.Editor.GetScriptLoadError().empty());
	}

	TEST_CASE("Scripts of the project before that cannot be unloaded stay, with an error, until others are loaded")
	{
		const FScriptBuildTest Other;
		FScriptReloadTest Test;
		Test.Load("First");
		{
			// What was built last from the project that is opened fits, and is not looked at.
			LeaveLastBuild(Other, "Second");
			const FScopedOutsideMover Outside;
			Other.OpenIn(Test.Editor);
			Test.Editor.ClearLog();
			Test.Editor.Update();
			const std::string Reason = "the game module cannot be unloaded: the class WTestOutsideMover, which is not "
									   "its own, derives from its class WTestGameMover";
			CHECK(FindProblems(Test.Editor, "LogScripts") ==
				std::vector<std::string>{
					"Error: The scripts of the project that was open before stay loaded: " + Reason + "."});
			CHECK(Test.Editor.GetScriptLoadError() == Reason);
			CHECK_FALSE(Test.Editor.AreScriptsWaiting());
			CHECK(WClass::FindByName("WTestGameNew") == nullptr);
			CHECK(WClass::FindByName("WTestGameCounter") != nullptr);
		}
		LoadInto(Test.Editor, Other.StageModule("Second"));
		CHECK(WClass::FindByName("WTestGameCounter") == nullptr);
		CHECK(WClass::FindByName("WTestGameNew") != nullptr);
	}

	TEST_CASE("A project that is opened in its window has its scripts in the next frame")
	{
		const FScriptBuildTest Tower;
		const FScriptBuildTest Other;
		LeaveLastBuild(Tower, "First");
		LeaveLastBuild(Other, "Second");
		FEditorUiTest Test;
		Tower.OpenIn(Test.Editor);
		Test.DrawFrame();
		REQUIRE(WClass::FindByName("WTestGameCounter") != nullptr);
		AddScript(Test.Editor, "Door", "WTestGameMover");

		Test.Click("Menu/File");
		Test.Click("Menu/File/Open Project...");
		Test.Type(ToText(Other.GetProjectDirectory()));
		Test.PressKey(EKey::Enter);

		REQUIRE_FALSE(Test.HasItem("OpenProject/Path"));
		CHECK(WClass::FindByName("WTestGameCounter") == nullptr);
		const int64 New = AddScript(Test.Editor, "Crate", "WTestGameNew");
		Test.DrawFrame();
		CHECK(GetProperty(Test.Editor, New, "Number") == "7");
	}

	TEST_CASE("Play.Stop says whether scripts wait that were built during the game")
	{
		FScriptReloadTest Test;
		Test.Load("First");
		Execute(Test.Editor, "Play.Start", "{}");
		CHECK(Execute(Test.Editor, "Play.Stop", "{}").FindMember("ScriptsWaiting")->GetBoolean() == false);

		Execute(Test.Editor, "Play.Start", "{}");
		Test.RunBuild("Second");
		CHECK(Execute(Test.Editor, "Play.Stop", "{}").FindMember("ScriptsWaiting")->GetBoolean() == true);
		Test.Editor.Update();
		CHECK(WClass::FindByName("WTestGameNew") != nullptr);
	}

	// Leaves the classes of the scripts registered until the process ends, which no other test may find: the CTest
	// entry EditorTests.LeavesScriptsThatCannotBeUnloaded runs it alone (Editor/CMakeLists.txt).
	TEST_CASE(
		"An editor that ends while its scripts cannot be unloaded says so and leaves them loaded" * doctest::skip())
	{
		const FScopedEditorTest EditorTest;
		const FScriptBuildTest Build;
		const FScopedLogCapture Capture;
		const std::filesystem::path First = Build.StageModule("First");
		{
			FEditor Editor;
			Build.OpenIn(Editor);
			LoadInto(Editor, First);
			RegisterOutsideMover();
		}
		const std::vector<FLogMessage> Messages = Capture.GetMessages();
		const auto IsError = [](const FLogMessage& Message)
		{
			return Message.Category == "LogScripts" && Message.Verbosity == ELogVerbosity::Error;
		};
		REQUIRE(std::ranges::count_if(Messages, IsError) == 1);
		CHECK(std::ranges::find_if(Messages, IsError)->Text ==
			"The scripts stay loaded until the program ends: the game module cannot be unloaded: the class "
			"WTestOutsideMover, which is not its own, derives from its class WTestGameMover.");
		CHECK(WClass::FindByName("WTestGameMover") != nullptr);

		// The scripts of the next editor of the process are refused by the names of their classes.
		FEditor Next;
		Build.OpenIn(Next);
		std::string Error;
		CHECK_FALSE(Next.LoadGameModule(First, Error));
		CHECK(Error.find("has a class WTestGame") != std::string::npos);
		CHECK(Error.find(", and there is a class of that name") != std::string::npos);
	}

	TEST_CASE("Loading scripts is a fatal error while the user interface is drawn and while a game plays")
	{
		FScriptReloadTest Test;
		const std::filesystem::path First = Test.Build.StageModule("First");
		const FScopedLogCapture Capture;
		std::string Error;
		{
			const FScopedUiFrame Frame(Test.Editor);
			CHECK_THROWS_AS(Test.Editor.LoadGameModule(First, Error), FFatalErrorException);
		}
		Test.Editor.StartPlay();
		CHECK_THROWS_AS(Test.Editor.LoadGameModule(First, Error), FFatalErrorException);
		Test.Editor.StopPlay();
		CHECK_FALSE(FGameModule::IsLoaded());
	}
}
