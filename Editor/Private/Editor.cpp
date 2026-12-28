#include "Editor.h"

#include "Assets/AssetManager.h"
#include "Assets/SceneAssetHold.h"
#include "Audio/AudioAdvance.h"
#include "Audio/AudioEngine.h"
#include "Commands/AssetCommands.h"
#include "Commands/CommandEffect.h"
#include "Commands/CommandWhilePlaying.h"
#include "Commands/ComponentCommands.h"
#include "Commands/EditCommands.h"
#include "Commands/EditorCommands.h"
#include "Commands/EntityCommands.h"
#include "Commands/LogCommands.h"
#include "Commands/PlayCommands.h"
#include "Commands/PluginCommands.h"
#include "Commands/ProjectCommands.h"
#include "Commands/PropertyCommands.h"
#include "Commands/SceneCommands.h"
#include "Commands/ScriptCommands.h"
#include "Commands/SelectionCommands.h"
#include "Commands/ViewportCommands.h"
#include "Core/FileHelper.h"
#include "Json/JsonFormat.h"
#include "Json/JsonValue.h"
#include "Json/JsonWriter.h"
#include "Logging/Log.h"
#include "Math/Vector.h"
#include "Math/WorldSector.h"
#include "Object/Class.h"
#include "Object/ClassObjectCount.h"
#include "Object/GarbageCollector.h"
#include "Object/ObjectGlobals.h"
#include "Physics/PhysicsBackends.h"
#include "Plugins/PluginDescriptor.h"
#include "Plugins/PluginManager.h"
#include "Rendering/CameraComponent.h"
#include "Rendering/CameraView.h"
#include "Scene/Entity.h"
#include "Scene/PlayServices.h"
#include "Scene/PlaySession.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "Scripting/GameModule.h"
#include "Scripting/GameModuleRemains.h"
#include "Scripting/GameModuleStamp.h"
#include "Scripts/BuildDiagnostic.h"
#include "Scripts/BuildDiagnosticSeverity.h"
#include "Scripts/ScriptBuildCommands.h"
#include "Scripts/ScriptBuildDescription.h"
#include "Scripts/ScriptSourceList.h"

#include <algorithm>
#include <cstddef>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

constinit FLogCategory LogEditor("LogEditor", ELogVerbosity::Log);
constinit FLogCategory LogScripts("LogScripts", ELogVerbosity::Log);

namespace
{
	/** A state of the history in its two parts (FEditor::WriteState). */
	struct FStateParts
	{
		/** The scene, as one line of compact JSON. */
		std::string_view SceneText;

		/** The kept assets that differ from what they were when the history began; empty if none does. */
		std::string_view AssetText;
	};

	/** Says why a command that cannot be given while a game plays (ECommandWhilePlaying::Refused) is refused. */
	std::string DescribeRefusalWhilePlaying(std::string_view CommandName)
	{
		return std::format(
			"{} cannot be given while a game plays, because it would act on what waits unchanged until "
			"the game stops: the scene being edited, its file, its history, the project, a material or a prefab. "
			"Play.Stop stops the game.",
			CommandName);
	}

	/** Divides a state of the history at its first line break, which only the scene's compact JSON comes before. */
	FStateParts SplitState(std::string_view State)
	{
		const std::size_t LineBreak = State.find('\n');
		if (LineBreak == std::string_view::npos)
		{
			return {State, std::string_view()};
		}
		return {State.substr(0, LineBreak), State.substr(LineBreak + 1)};
	}

	/** Makes no plugin active, which cannot fail. */
	void DeactivatePlugins()
	{
		std::string Error;
		const bool bIsDeactivated = FPluginManager::Activate({}, Error);
		WW_CHECKF(bIsDeactivated, "The plugins could not all be deactivated: {}", Error);
	}

	/** Returns those of the plugins that a project enables which this build has, in the order given. */
	std::vector<std::string> FindPluginsInBuild(const std::vector<std::string>& Plugins)
	{
		const std::vector<FPluginDescriptor> Available = FPluginManager::GetAvailable();
		std::vector<std::string> InBuild;
		for (const std::string& Plugin : Plugins)
		{
			const bool bIsInBuild = std::ranges::any_of(
				Available, [&Plugin](const FPluginDescriptor& Descriptor) { return Descriptor.Name == Plugin; });
			if (bIsInBuild)
			{
				InBuild.push_back(Plugin);
			}
		}
		return InBuild;
	}

	/**
	 * Makes the plugins that a project enables and this build has the active ones (D-118). A plugin that the project
	 * enables and this build does not have is warned about, and stays in the project's list. If those that it has
	 * cannot all be activated, none is, with an error that says why: what is active is then still closed under
	 * dependencies.
	 */
	void ActivateProjectPlugins(const FProject& Project)
	{
		const std::vector<std::string> InBuild = FindPluginsInBuild(Project.GetPlugins());
		for (const std::string& Plugin : Project.GetPlugins())
		{
			if (std::ranges::find(InBuild, Plugin) == InBuild.end())
			{
				WW_LOG(LogEditor,
					Warning,
					"The project \"{}\" enables the plugin {}, which is not in this build. It stays enabled in the "
					"project, and the components of its classes are kept as they are.",
					Project.GetName(),
					Plugin);
			}
		}

		std::string Error;
		if (!FPluginManager::Activate(InBuild, Error))
		{
			WW_LOG(LogEditor, Error, "No plugin of the project \"{}\" is active: {}", Project.GetName(), Error);
			// A refusal leaves the plugins of the project that was open before active, and they are not this one's.
			DeactivatePlugins();
		}
	}

	/** Warns of everything that a game module left behind, which has been let go of, whether or not it is unloaded. */
	void WarnOfRemains(const FGameModuleRemains& Remains, const std::vector<WClass*>& Classes)
	{
		for (std::size_t Index = 0; Index < Classes.size(); ++Index)
		{
			const FClassObjectCount& Count = Remains.Objects[Index];
			if (Count.ObjectCount > 0)
			{
				WW_LOG(LogScripts,
					Warning,
					"The scripts kept objects of the class {}: {}, {} of them in the root set. They were destroyed.",
					Classes[Index]->GetName(),
					Count.ObjectCount,
					Count.RootedObjectCount);
			}
		}
		if (Remains.SinkCount > 0)
		{
			WW_LOG(LogScripts,
				Warning,
				"The scripts had added sinks to the log: {}. They were removed.",
				Remains.SinkCount);
		}
		if (Remains.bHadFatalErrorHandler)
		{
			WW_LOG(LogScripts,
				Warning,
				"The scripts had set the handler of fatal errors. The default handler took its place.");
		}
	}

	/** Checks that a module was built from the scripts of a project, whatever its stamp calls their directory. */
	bool CheckSourceDirectory(
		const std::filesystem::path& BuiltDirectory, const FProject& Project, std::string& OutError)
	{
		const std::optional<FGameModuleStamp> Stamp = FGameModuleStamp::LoadFromFile(
			BuiltDirectory / FFileHelper::PathFromUtf8(FGameModuleStamp::FileName), OutError);
		if (!Stamp.has_value())
		{
			return false;
		}
		// A directory that is not there, on either side, is an error here and so another directory.
		std::error_code Error;
		const std::filesystem::path Source = Project.GetSourceDirectory();
		if (!std::filesystem::equivalent(FFileHelper::PathFromUtf8(Stamp->SourceDirectory), Source, Error) || Error)
		{
			OutError = std::format(
				"the game module in '{}' was built from the scripts in '{}', and those of the project are in '{}'",
				FFileHelper::PathToUtf8(BuiltDirectory),
				Stamp->SourceDirectory,
				FFileHelper::PathToUtf8(Source));
			return false;
		}
		return true;
	}

	/** Writes an error or a warning of a build of the scripts to the log, as "Source/Mover.cpp(14): C2065: ...". */
	void LogDiagnostic(const FBuildDiagnostic& Diagnostic)
	{
		std::string Text = Diagnostic.File;
		if (!Diagnostic.File.empty())
		{
			Text += Diagnostic.Line > 0 ? std::format("({}): ", Diagnostic.Line) : ": ";
		}
		if (!Diagnostic.Code.empty())
		{
			Text += Diagnostic.Code + ": ";
		}
		Text += Diagnostic.Message;
		if (Diagnostic.Severity == EBuildDiagnosticSeverity::Error)
		{
			WW_LOG(LogScripts, Error, "{}", Text);
		}
		else
		{
			WW_LOG(LogScripts, Warning, "{}", Text);
		}
	}
}

FEditor::FEditor()
	: Audio(FAudioEngine::CreateOffline(EAudioAdvance::ByGameFrames))
	, ScriptBuildDescriptionFile(FScriptBuildDescription::GetEngineFile())
	, LogSink(std::make_shared<FMemoryLogSink>())
{
	// Before anything else, so that whatever the editor does is in its log.
	FLog::AddSink(LogSink);

	FEditorCommands::Register(Commands);
	FEditCommands::Register(Commands);
	FProjectCommands::Register(Commands);
	FAssetCommands::Register(Commands);
	FSceneCommands::Register(Commands);
	FEntityCommands::Register(Commands);
	FComponentCommands::Register(Commands);
	FPropertyCommands::Register(Commands);
	FSelectionCommands::Register(Commands);
	FViewportCommands::Register(Commands);
	FLogCommands::Register(Commands);
	FPlayCommands::Register(Commands);
	FPluginCommands::Register(Commands);
	FScriptCommands::Register(Commands);

	WScene* const EmptyScene = NewObject<WScene>();
	EmptyScene->SetName(std::string(DefaultSceneName));
	SetScene(*EmptyScene, std::filesystem::path());
}

FEditor::~FEditor()
{
	// A game ends before anything else goes, its components told, and the scene being edited is back to be destroyed.
	if (IsPlaying())
	{
		StopPlay();
	}

	// Changes that were not saved are given up, and what the editor kept is left to the collector.
	EditedAssets.ReleaseAll();

	// Destroy takes the scene out of the root set. A scene that something else destroyed already is no longer there.
	if (WScene* const CurrentScene = Scene.Get())
	{
		CurrentScene->Destroy();
	}

	// The scripts are this editor's too: the next one loads those of its own project.
	std::string UnloadError;
	if (GameModule != nullptr && !UnloadScripts(UnloadError))
	{
		WW_LOG(LogScripts, Error, "The scripts stay loaded until the program ends: {}.", UnloadError);
	}

	// The content directory and the active plugins were this editor's project's (D-118), and nothing that the next
	// editor or test does is to find them. Without a project, the plugins are left as whoever activated them has them.
	if (Project.has_value())
	{
		FAssetManager::SetContentDirectory(std::filesystem::path());
		DeactivatePlugins();
	}

	FLog::RemoveSink(LogSink);
}

void FEditor::ClearLog()
{
	LogSink->Clear();
}

FAudioEngine& FEditor::GetAudio() const
{
	return *Audio;
}

void FEditor::OpenAudioDevice(EAudioDeviceBackends Backends)
{
	WW_CHECKF(!IsPlaying(), "The editor cannot open a sound device while a game plays in its audio engine");

	std::string Error;
	std::unique_ptr<FAudioEngine> WithDevice = FAudioEngine::CreateWithDevice(Backends, Error);
	if (WithDevice == nullptr)
	{
		// The engine without a device stays, so that a game plays as it would with one, and is only not heard.
		WW_LOG(LogEditor, Warning, "Games are not heard: {}.", Error);
		return;
	}
	Audio = std::move(WithDevice);
}

FCommandResult FEditor::ExecuteCommand(std::string_view Name, const FJsonValue& Arguments)
{
	// Looked up before the command runs: a description found afterwards might not be the one that ran.
	const FCommandDescription* const Description = Commands.Find(Name);
	const bool bCanChange = Description != nullptr && Description->Effect != ECommandEffect::LeavesScene;
	const bool bIsRefused =
		IsPlaying() && Description != nullptr && Description->WhilePlaying == ECommandWhilePlaying::Refused;

	FCommandResult Result = bIsRefused ? FCommandResult::Failure(DescribeRefusalWhilePlaying(Name))
									   : Commands.Execute(*this, Name, Arguments);
	if (Result.HasSucceeded())
	{
		WW_LOG(LogEditor, Verbose, "Command {} succeeded", Name);
	}
	else
	{
		// A warning: something was asked for that did not happen. Whoever reads the log for what went wrong, in
		// the window or with Log.Read, finds it among that.
		WW_LOG(LogEditor, Warning, "Command {} failed: {}", Name, Result.GetError());
	}

	// Whatever the command changed is a step, whether it succeeded or not: a command that fails should leave the
	// scene and the assets as they were, and if one does not, what it left behind can at least be undone. Inside a step
	// that takes several commands, it is that step's to record.
	if (bCanChange && !OpenStepName.has_value())
	{
		RecordChanges(Name);
	}
	// A command may have moved the origin of the scene that is shown. One that showed another scene has had that
	// scene's origin noted (SetScene), and nothing is moved for it.
	FollowSceneOrigin();
	return Result;
}

WScene& FEditor::GetScene() const
{
	WScene* const CurrentScene = Scene.Get();
	WW_CHECKF(CurrentScene != nullptr, "The editor's scene was destroyed by something other than the editor");
	return *CurrentScene;
}

void FEditor::SetScene(WScene& NewScene, std::filesystem::path NewScenePath)
{
	// The game was one of the scene that goes. Stopping it destroys its copy, which is then no scene to edit.
	if (IsPlaying())
	{
		StopPlay();
	}
	WW_CHECKF(IsValid(&NewScene), "The editor cannot edit a scene that has been destroyed");

	ScenePath = std::move(NewScenePath);
	if (Scene.Get() == &NewScene)
	{
		return;
	}

	ReplaceScene(NewScene);
	// What was done to the assets can no longer be undone either; what is not saved is still to be saved.
	EditedAssets.BeginHistory();
	History.Reset(WriteState());
	// A step that was open was a step of the scene that is gone.
	OpenStepName.reset();

	// The identifiers of the old scene's entities mean nothing in the new one, or other entities.
	SelectedEntityIds.clear();
	SelectedIdsToBeGivenOut.clear();
	HiddenEntityIds.clear();
	CopiedEntities.Forget();
	// Another scene is another world, which has nothing to do with the one before: the camera keeps its numbers, as a
	// camera moved by the shift between the two origins would look at the new scene from where the old one's sector is,
	// and is measured from the new scene's origin from now on.
	CameraOrigin = NewScene.GetWorldOrigin();
}

void FEditor::SetScenePath(std::filesystem::path NewScenePath)
{
	ScenePath = std::move(NewScenePath);
}

EPlayState FEditor::GetPlayState() const
{
	if (!IsPlaying())
	{
		return EPlayState::Stopped;
	}
	return PlaySession->IsPaused() ? EPlayState::Paused : EPlayState::Playing;
}

FInputState* FEditor::GetPlayInput()
{
	return PlaySession != nullptr ? &PlaySession->GetInput() : nullptr;
}

const FInputState* FEditor::GetPlayInput() const
{
	return PlaySession != nullptr ? &PlaySession->GetInput() : nullptr;
}

void FEditor::StartPlay()
{
	WW_CHECKF(!IsPlaying(), "A game was started in the editor while one was playing already");

	// The game plays the scene as the history has it: what changed without a command is a step first, and a step
	// that is open ends, so that the history's current state is what the scene and the kept assets write down as.
	EndStep();
	RecordChanges(DirectChangeStepName);

	// An undo can leave the identifier of an entity that is gone among the selected, and the copy would give that
	// identifier to the next entity that the game makes, selected from the start.
	SetSelection(GetSelection());

	std::string Error;
	WScene* const Copy = FSceneSerializer::LoadFromText(SplitState(History.GetCurrentState()).SceneText, Error);
	// The state was written by WriteState, so only a mistake in the engine can make it unreadable.
	WW_CHECKF(Copy != nullptr, "The scene being edited could not be copied to play a game in: {}", Error);

	// The scene being edited stays in the root set, set aside; the session keeps the copy alive.
	EditedScene = Scene;
	Scene = Copy;
	// The physics comes from the active plugins, and a game without such a plugin plays without it.
	FPlayServices Services;
	Services.PhysicsBackend = FPhysicsBackends::FindActive();
	Services.Audio = Audio.get();
	// The copy is measured from the origin of the scene being edited, and a component that asks for another as it
	// begins play has it at the end of the first frame: the camera follows then.
	PlaySession = std::make_unique<FPlaySession>(*Copy, WScene::DefaultFrameSeconds, Services);
	WW_LOG(LogEditor, Log, "The game began, in a copy of the scene \"{}\".", Copy->GetName());
}

void FEditor::PausePlay()
{
	WW_CHECKF(IsPlaying(), "A game was paused in the editor while none was playing");
	PlaySession->Pause();
}

void FEditor::ResumePlay()
{
	WW_CHECKF(IsPlaying(), "A game was resumed in the editor while none was playing");
	PlaySession->Resume();
}

void FEditor::AdvancePlay(double ElapsedSeconds)
{
	if (IsPlaying())
	{
		PlaySession->Advance(ElapsedSeconds);
		// A frame of the game may have moved its origin.
		FollowSceneOrigin();
	}
}

void FEditor::StepPlay(int32 FrameCount)
{
	WW_CHECKF(IsPlaying(), "A game was played a frame at a time in the editor while none was playing");
	PlaySession->Step(FrameCount);
	FollowSceneOrigin();
}

void FEditor::StopPlay()
{
	WW_CHECKF(IsPlaying(), "A game was stopped in the editor while none was playing");

	// A step that was begun during the game is one of the copy, which goes: it is no step of the history.
	OpenStepName.reset();

	const WScene& Played = PlaySession->GetScene();
	const int64 PlayedFrameCount = Played.GetPlayedFrameCount();
	const double PlayedSeconds = Played.GetPlayedSeconds();
	// Ends the game, every component of the copy that began play told, and destroys the copy.
	PlaySession.reset();

	WScene* const Edited = EditedScene.Get();
	WW_CHECKF(
		Edited != nullptr, "The scene being edited was destroyed by something other than the editor during a game");
	Scene = Edited;
	EditedScene.Reset();

	// What only the game had is selected no more: the scene being edited gives its identifiers out again. Nor is it
	// found by entities that were copied in the game and are pasted after it.
	SetSelection(GetSelection());
	CopiedEntities.NoteGameStopped(Edited->GetNextId());
	// The game may have moved its origin, and the scene being edited is measured from the one that it was.
	FollowSceneOrigin();
	WW_LOG(
		LogEditor, Log, "The game ended at frame {}, after {} seconds of game time.", PlayedFrameCount, PlayedSeconds);
}

void FEditor::SetProject(FProject NewProject)
{
	// A game ends in the project it was played in: its components end play before anything of the project is given up.
	if (IsPlaying())
	{
		StopPlay();
	}

	// The assets that the editor keeps are of the content directory that is given up, and are given up with it.
	// So is what is built of the scripts of the project before.
	ScriptBuild.reset();
	BuildSources.reset();
	WaitingModuleDirectory.reset();
	ScriptLoadError.clear();
	// The scripts that are loaded are of other files than the new project's until its own are.
	LoadedSources.reset();
	EditedAssets.ReleaseAll();
	FAssetManager::SetContentDirectory(NewProject.GetContentDirectory());
	Project = std::move(NewProject);
	bHasNewProject = true;
	NoteContentChange();

	// The active plugins are the project's, as the content directory is: a scene of the project finds their classes.
	ActivateProjectPlugins(*Project);

	// Another editor may have written the settings since this one read them: what it remembered is kept.
	ReadSettings();
	Settings.AddRecentProject(Project->GetFile());
	WriteSettings();

	// The scene of another project, or of none, has nothing to do with this one's assets.
	WScene* const EmptyScene = NewObject<WScene>();
	EmptyScene->SetName(std::string(DefaultSceneName));
	SetScene(*EmptyScene, std::filesystem::path());
	RefreshScriptsState();
}

bool FEditor::StartScriptBuild(std::string& OutError)
{
	if (!Project.has_value())
	{
		OutError = "no project is open, so there are no scripts to build";
		return false;
	}
	if (ScriptBuild != nullptr && ScriptBuild->IsRunning())
	{
		OutError = "the scripts are being built already";
		return false;
	}
	// Before the build reads any of them: what is written while it runs is newer than what is on the list.
	std::unique_ptr<FScriptSourceList> Sources =
		std::make_unique<FScriptSourceList>(FScriptSourceList::FindCurrent(*Project));
	std::unique_ptr<FScriptBuild> NewBuild =
		FScriptBuild::Start(ScriptBuildDescriptionFile, *Project, LongestScriptBuildSeconds, OutError);
	if (NewBuild == nullptr)
	{
		return false;
	}
	ScriptBuild = std::move(NewBuild);
	BuildSources = std::move(Sources);
	return true;
}

void FEditor::AdvanceScriptBuild()
{
	if (ScriptBuild == nullptr || !ScriptBuild->IsRunning())
	{
		return;
	}
	ScriptBuild->Update();
	if (ScriptBuild->IsRunning())
	{
		return;
	}
	for (const FBuildDiagnostic& Diagnostic : ScriptBuild->GetDiagnostics())
	{
		LogDiagnostic(Diagnostic);
	}
	if (ScriptBuild->GetState() == EScriptBuildState::Succeeded)
	{
		WaitingModuleDirectory = ScriptBuild->GetBuiltDirectory();
		std::string Error;
		if (!BuildSources->SaveTo(*WaitingModuleDirectory, Error))
		{
			WW_LOG(LogScripts,
				Warning,
				"The list of the files that the scripts were built from was not written, so that they may be taken to "
				"be out of date: {}.",
				Error);
		}
	}
	RefreshScriptsState();
}

void FEditor::RefreshScriptsState()
{
	ScriptsState = FScriptsState();
	if (!Project.has_value())
	{
		return;
	}
	const FScriptSourceList Current = FScriptSourceList::FindCurrent(*Project);
	ScriptsState.bHasSources = !Current.Files.empty();
	const bool bIsAnythingThere = ScriptsState.bHasSources || GameModule != nullptr;
	ScriptsState.bIsStale = bIsAnythingThere && (LoadedSources == nullptr || *LoadedSources != Current);
}

void FEditor::ReadLoadedSources(const std::filesystem::path& BuiltDirectory)
{
	std::string Error;
	std::optional<FScriptSourceList> Sources = FScriptSourceList::LoadFrom(BuiltDirectory, Error);
	LoadedSources = Sources.has_value() ? std::make_unique<FScriptSourceList>(std::move(*Sources)) : nullptr;
	if (!Error.empty())
	{
		WW_LOG(LogScripts,
			Warning,
			"The list of the files that the scripts were built from was not read, so that they are taken to be out of "
			"date: {}.",
			Error);
	}
}

void FEditor::SetScriptBuildDescription(std::filesystem::path File, double LongestSeconds)
{
	ScriptBuildDescriptionFile = std::move(File);
	LongestScriptBuildSeconds = LongestSeconds;
}

void FEditor::Update()
{
	WW_CHECKF(!IsInUiFrame(), "The editor was updated while its user interface was drawn");
	AdvanceScriptBuild();

	// A game plays objects of the classes that would go, a step is a change that the user is in the middle of, and a
	// build that runs may be writing the very files.
	const bool bIsBuilding = ScriptBuild != nullptr && ScriptBuild->IsRunning();
	if (IsPlaying() || IsStepOpen() || bIsBuilding)
	{
		return;
	}
	if (std::exchange(bHasNewProject, false))
	{
		TakeUpProjectScripts();
		RefreshScriptsState();
	}
	if (WaitingModuleDirectory.has_value())
	{
		const std::filesystem::path BuiltDirectory = *std::exchange(WaitingModuleDirectory, std::nullopt);
		// Why it was not loaded is in the log, and stays to be asked for.
		std::string Error;
		LoadGameModule(BuiltDirectory, Error);
	}
}

bool FEditor::LoadGameModule(const std::filesystem::path& BuiltDirectory, std::string& OutError)
{
	WW_CHECKF(!IsInUiFrame(), "The scripts were loaded while the user interface was drawn");
	WW_CHECKF(!IsPlaying(), "The scripts were loaded while a game played");

	std::string Error;
	bool bIsLoaded = false;
	if (!Project.has_value())
	{
		Error = "no project is open, whose scripts a game module could be";
	}
	else
	{
		// Everything that can be told without letting go of the scripts that are loaded is asked first.
		bIsLoaded = FGameModule::CheckBuild(BuiltDirectory, GameModule.get(), Error) &&
			CheckSourceDirectory(BuiltDirectory, *Project, Error) && ReloadScripts(BuiltDirectory, Error);
	}
	if (!bIsLoaded)
	{
		WW_LOG(LogScripts, Error, "The scripts were not loaded: {}.", Error);
		OutError = Error;
	}
	else
	{
		// The scripts are those of the project that is open now.
		bHasNewProject = false;
		ReadLoadedSources(BuiltDirectory);
	}
	// Where the scripts before stay, or are there again, so does the list of the files that they were built from.
	if (GameModule == nullptr)
	{
		LoadedSources.reset();
	}
	ScriptLoadError = bIsLoaded ? std::string() : std::move(Error);
	RefreshScriptsState();
	return bIsLoaded;
}

bool FEditor::SetProjectPlugins(std::vector<std::string> Plugins, std::string& OutError)
{
	WW_CHECKF(Project.has_value(), "The plugins of a project were changed while no project was open");
	// A game plays the classes that were there when it began; the project waits until it stops, as the scene does.
	WW_CHECKF(!IsPlaying(), "The plugins of the project were changed while a game played");

	FProject Changed = *Project;
	Changed.SetPlugins(std::move(Plugins));

	// The plugins first: a library that cannot be loaded is the likelier failure, and leaves the active plugins and
	// the file as they were.
	const std::vector<std::string> PreviouslyActive = FPluginManager::GetActive();
	if (!FPluginManager::Activate(FindPluginsInBuild(Changed.GetPlugins()), OutError))
	{
		return false;
	}
	if (!Changed.Save(OutError))
	{
		// They were active a moment ago, so their libraries are loaded and they need nothing that is not among them.
		std::string Error;
		const bool bIsReactivated = FPluginManager::Activate(PreviouslyActive, Error);
		WW_CHECKF(bIsReactivated, "The plugins that were active could not be activated again: {}", Error);
		return false;
	}

	Project = std::move(Changed);
	NoteContentChange();
	ReloadScene();
	return true;
}

void FEditor::ReloadScene()
{
	WW_CHECKF(!IsPlaying(), "The scene being edited was loaded again while a game played");

	// The history's current state has to be what the scene and the kept assets write down as, as before a game: what
	// changed without a command is a step first, and a step that is open ends.
	EndStep();
	RecordChanges(DirectChangeStepName);
	// As an undo loads a state, but the current one: the scene is the same scene, made with the classes that exist now.
	RestoreState(History.GetCurrentState());
}

bool FEditor::ReloadScripts(const std::optional<std::filesystem::path>& BuiltDirectory, std::string& OutError)
{
	// As before a scene is loaded again: the history's current state is what the scene writes down as.
	EndStep();
	RecordChanges(DirectChangeStepName);

	// The assets that the scene uses stay loaded until it is back: a file that another program writes at this moment
	// would leave a reference to it empty, and one that it has written since would be read again (D-097).
	const FSceneAssetHold AssetHold(GetScene());

	// The scene goes before the classes of its components do. Nothing is noted of the empty one that takes its place:
	// what is selected, hidden and copied is of the scene that comes back.
	ReplaceScene(*NewObject<WScene>());
	const std::filesystem::path PreviousFile =
		GameModule != nullptr ? GameModule->GetLoadedFile() : std::filesystem::path();
	bool bIsDone = UnloadScripts(OutError);
	if (bIsDone && BuiltDirectory.has_value())
	{
		// A project that was opened by a relative path has one, and a library is loaded by its whole path. Where the
		// system does not say what the working directory is, the load refuses the relative one.
		std::error_code ErrorCode;
		const std::filesystem::path Intermediate =
			std::filesystem::absolute(Project->GetIntermediateDirectory(), ErrorCode);
		const std::filesystem::path LoadDirectory =
			(ErrorCode ? Project->GetIntermediateDirectory() : Intermediate) / "Scripts" / "Loaded";
		GameModule = FGameModule::Load(*BuiltDirectory, LoadDirectory, OutError);
		bIsDone = GameModule != nullptr;
		if (!bIsDone && !PreviousFile.empty())
		{
			// The scripts that were there a moment ago are there again, from the copy that they were loaded from,
			// unless they are of the project that was open before.
			std::string Error;
			if (CheckSourceDirectory(PreviousFile.parent_path(), *Project, Error))
			{
				GameModule = FGameModule::Load(PreviousFile.parent_path(), LoadDirectory, Error);
			}
			if (GameModule == nullptr)
			{
				OutError += std::format("; nor can the scripts before be loaded again: {}", Error);
			}
		}
	}

	// With the classes that there are now, whichever those are.
	RestoreState(History.GetCurrentState());
	return bIsDone;
}

void FEditor::TakeUpProjectScripts()
{
	std::string Error;
	if (GameModule != nullptr && !ReloadScripts(std::nullopt, Error))
	{
		// Nothing of the project can be loaded beside them. A load that its next build asks for tries again.
		WW_LOG(LogScripts, Error, "The scripts of the project that was open before stay loaded: {}.", Error);
		ScriptLoadError = std::move(Error);
		return;
	}

	// What a build has made in the meantime is in the same place, and whoever loads it says what is wrong with it.
	const std::optional<std::filesystem::path> LastBuild =
		WaitingModuleDirectory.has_value() ? std::nullopt : FindLastScriptBuild();
	if (!LastBuild.has_value())
	{
		return;
	}
	if (FGameModule::CheckBuild(*LastBuild, GameModule.get(), Error) &&
		CheckSourceDirectory(*LastBuild, *Project, Error))
	{
		WaitingModuleDirectory = LastBuild;
		return;
	}
	// A warning and no error, as nothing need have gone wrong: the engine may have been built with other headers or
	// another compiler since, the project may have been moved, or a plugin that came to the build may have a class of
	// the name of one of the scripts'.
	WW_LOG(
		LogScripts, Warning, "The scripts that were built last are not loaded, and have to be built again: {}.", Error);
	ScriptLoadError = std::move(Error);
}

std::optional<std::filesystem::path> FEditor::FindLastScriptBuild() const
{
	// Without the description nothing can have been built. A build that is asked for says what is wrong with it.
	std::string Error;
	const std::optional<FScriptBuildDescription> Description =
		FScriptBuildDescription::LoadFromFile(ScriptBuildDescriptionFile, Error);
	if (!Description.has_value())
	{
		return std::nullopt;
	}
	std::filesystem::path BuiltDirectory = FScriptBuildCommands::GetBuiltDirectory(*Description, *Project);
	// The stamp is what the programs of a build write last. The list of the sources, which the editor writes after
	// them, may be missing.
	std::error_code ErrorCode;
	if (!std::filesystem::is_regular_file(
			BuiltDirectory / FFileHelper::PathFromUtf8(FGameModuleStamp::FileName), ErrorCode))
	{
		return std::nullopt;
	}
	return BuiltDirectory;
}

bool FEditor::UnloadScripts(std::string& OutError)
{
	// What nothing keeps goes first, so that what is let go of after it is what the scripts left behind. A module is
	// not loaded while a collection is in progress either, and this ends one.
	FGarbageCollector::CollectGarbage();
	if (GameModule == nullptr)
	{
		return true;
	}
	WarnOfRemains(GameModule->LetGo(), GameModule->GetClasses());
	FGarbageCollector::CollectGarbage();
	if (!GameModule->Unload(OutError))
	{
		return false;
	}
	GameModule.reset();
	return true;
}

void FEditor::NoteContentChange()
{
	++ContentRevision;
}

std::vector<FProject> FEditor::FindRecentProjects() const
{
	std::vector<FProject> RecentProjects;
	for (const std::filesystem::path& File : Settings.GetRecentProjects())
	{
		// Why a project cannot be opened does not matter here: it is not one to offer.
		std::string IgnoredError;
		if (std::optional<FProject> RecentProject = FProject::Open(File, IgnoredError))
		{
			RecentProjects.push_back(std::move(*RecentProject));
		}
	}
	return RecentProjects;
}

void FEditor::SetSettingsFile(std::filesystem::path File)
{
	SettingsFile = std::move(File);
	ReadSettings();
}

void FEditor::SetUiLayout(std::string Layout)
{
	// The layout that is remembered already is in the file already, unless it could not be written there when it was
	// given: it is then written now, as when a user interface gives it for the last time before the editor ends.
	if (Layout == Settings.GetUiLayout() && !bHasUnwrittenUiLayout)
	{
		return;
	}

	// Another editor may have written the settings since this one read them: what it remembered is kept.
	ReadSettings();
	Settings.SetUiLayout(std::move(Layout));
	bHasUnwrittenUiLayout = !WriteSettings();
}

void FEditor::ReadSettings()
{
	// Settings that were never written are no failure: the editor has not remembered anything yet.
	std::error_code ErrorCode;
	if (SettingsFile.empty() || !std::filesystem::exists(SettingsFile, ErrorCode))
	{
		return;
	}

	std::string Error;
	std::optional<FEditorSettings> Loaded = FEditorSettings::Load(SettingsFile, Error);
	if (Loaded.has_value())
	{
		Settings = std::move(*Loaded);
		// What is remembered now is what the file holds, its layout too.
		bHasUnwrittenUiLayout = false;
	}
	else
	{
		WW_LOG(LogEditor, Warning, "The editor's settings were not read: {}", Error);
	}
}

bool FEditor::WriteSettings() const
{
	if (SettingsFile.empty())
	{
		return true;
	}

	std::string Error;
	const bool bIsWritten = Settings.Save(SettingsFile, Error);
	if (!bIsWritten)
	{
		WW_LOG(LogEditor, Warning, "The editor's settings were not written: {}", Error);
	}
	return bIsWritten;
}

std::vector<int64> FEditor::GetSelection() const
{
	const WScene& CurrentScene = GetScene();
	std::vector<int64> Selection;
	for (const int64 EntityId : SelectedEntityIds)
	{
		if (CurrentScene.FindEntityById(EntityId) != nullptr)
		{
			Selection.push_back(EntityId);
		}
	}
	return Selection;
}

bool FEditor::IsSelected(int64 EntityId) const
{
	const bool bIsAmongSelected = std::ranges::find(SelectedEntityIds, EntityId) != SelectedEntityIds.end();
	return bIsAmongSelected && GetScene().FindEntityById(EntityId) != nullptr;
}

void FEditor::SetSelection(const std::vector<int64>& EntityIds)
{
	const WScene& CurrentScene = GetScene();
	SelectedEntityIds.clear();
	SelectedIdsToBeGivenOut.clear();
	for (const int64 EntityId : EntityIds)
	{
		const bool bIsNew = std::ranges::find(SelectedEntityIds, EntityId) == SelectedEntityIds.end();
		if (bIsNew && CurrentScene.FindEntityById(EntityId) != nullptr)
		{
			SelectedEntityIds.push_back(EntityId);
		}
	}
}

std::vector<int64> FEditor::GetHiddenEntities() const
{
	// A game shows everything: what is hidden is hidden in the scene being edited, which waits while it plays.
	std::vector<int64> Hidden;
	if (IsPlaying())
	{
		return Hidden;
	}
	const WScene& CurrentScene = GetScene();
	for (const int64 EntityId : HiddenEntityIds)
	{
		if (CurrentScene.FindEntityById(EntityId) != nullptr)
		{
			Hidden.push_back(EntityId);
		}
	}
	return Hidden;
}

bool FEditor::IsHidden(int64 EntityId) const
{
	const bool bIsAmongHidden = std::ranges::find(HiddenEntityIds, EntityId) != HiddenEntityIds.end();
	return !IsPlaying() && bIsAmongHidden && GetScene().FindEntityById(EntityId) != nullptr;
}

bool FEditor::IsLeftOutOfViewport(int64 EntityId) const
{
	if (IsPlaying())
	{
		return false;
	}
	// The entities above one that exists exist too, so being among the hidden identifiers is being hidden.
	for (const WEntity* Entity = GetScene().FindEntityById(EntityId); Entity != nullptr; Entity = Entity->GetParent())
	{
		if (std::ranges::find(HiddenEntityIds, Entity->GetId()) != HiddenEntityIds.end())
		{
			return true;
		}
	}
	return false;
}

void FEditor::SetHiddenEntities(const std::vector<int64>& EntityIds)
{
	WW_CHECKF(!IsPlaying(), "Entities of the scene being edited were hidden while a game played");
	const WScene& CurrentScene = GetScene();
	// What is set is which of the entities that are there are hidden. The identifiers of hidden entities that are
	// deleted stay: an undo that brings one back brings it back hidden, whatever was hidden or shown meanwhile.
	std::erase_if(
		HiddenEntityIds, [&CurrentScene](int64 EntityId) { return CurrentScene.FindEntityById(EntityId) != nullptr; });
	for (const int64 EntityId : EntityIds)
	{
		const bool bIsNew = std::ranges::find(HiddenEntityIds, EntityId) == HiddenEntityIds.end();
		if (bIsNew && CurrentScene.FindEntityById(EntityId) != nullptr)
		{
			HiddenEntityIds.push_back(EntityId);
		}
	}
}

void FEditor::NoteCopiedEntities(const FJsonValue& Document)
{
	if (IsPlaying())
	{
		CopiedEntities.NoteCopiedInGame(Document, GetScene().GetNextId());
	}
	else
	{
		CopiedEntities.NoteCopied(Document, GetScene().GetNextId());
	}
}

int64 FEditor::FindSharedIdLimit(const FJsonValue& Document) const
{
	return CopiedEntities.FindSharedIdLimit(Document);
}

void FEditor::SetViewportCamera(const FViewportCamera& NewCamera)
{
	WW_CHECKF(NewCamera.IsValid(), "The camera of the viewport was given numbers that no picture can be drawn from");
	ViewportCamera = NewCamera;
}

bool FEditor::IsGameCameraShown() const
{
	return IsPlaying() && GetScene().FindGameCamera() != nullptr;
}

FCameraView FEditor::GetPictureView() const
{
	if (IsPlaying())
	{
		const WCameraComponent* const GameCamera = GetScene().FindGameCamera();
		if (GameCamera != nullptr)
		{
			return GameCamera->MakeView();
		}
	}
	return ViewportCamera.GetView();
}

void FEditor::SetGizmoSettings(const FGizmoSettings& NewSettings)
{
	WW_CHECKF(NewSettings.IsValid(), "The gizmo of the viewport was given a step that is no number or out of range");
	GizmoSettings = NewSettings;
}

std::filesystem::path FEditor::ResolveFilePath(const std::filesystem::path& Path) const
{
	if (Project.has_value() && !Path.empty() && Path.is_relative())
	{
		return Project->GetContentDirectory() / Path;
	}
	return Path;
}

std::string FEditor::MakeProjectPath(const std::filesystem::path& File) const
{
	if (Project.has_value() && File.is_absolute())
	{
		// A path that leads out of the content directory begins with "..", and is no path within it.
		const std::filesystem::path Relative = File.lexically_relative(Project->GetContentDirectory());
		const bool bIsInContent = !Relative.empty() && Relative.native().front() != '.';
		if (bIsInContent)
		{
			// A name that no text can hold names nothing of the project, and is shown as well as text can show it.
			const std::optional<std::string> Text = FFileHelper::ConvertPathToUtf8(Relative);
			if (Text.has_value())
			{
				return *Text;
			}
		}
	}
	return FFileHelper::PathToUtf8(File);
}

void FEditor::BeginStep(std::string StepName)
{
	WW_CHECKF(!OpenStepName.has_value(),
		"The step '{}' of the history was begun while the step '{}' was still open",
		StepName,
		*OpenStepName);

	// What changed without a command before the step is not part of it.
	RecordChanges(DirectChangeStepName);
	OpenStepName = std::move(StepName);
}

void FEditor::EndStep()
{
	if (OpenStepName.has_value())
	{
		const std::string StepName = std::move(*OpenStepName);
		OpenStepName.reset();
		RecordChanges(StepName);
	}
}

std::optional<std::string> FEditor::Undo()
{
	// The history waits until the game stops, as the scene being edited does.
	if (IsPlaying())
	{
		return std::nullopt;
	}

	// What an open step has changed so far is what there is to undo.
	EndStep();
	RecordChanges(DirectChangeStepName);
	if (!History.CanUndo())
	{
		return std::nullopt;
	}

	std::string StepName = History.GetUndoStepNames().front();
	RestoreState(History.Undo());
	return StepName;
}

std::optional<std::string> FEditor::Redo()
{
	if (IsPlaying())
	{
		return std::nullopt;
	}

	// A change made since the undo is a step that takes the place of the ones that could have been redone.
	EndStep();
	RecordChanges(DirectChangeStepName);
	if (!History.CanRedo())
	{
		return std::nullopt;
	}

	std::string StepName = History.GetRedoStepNames().front();
	RestoreState(History.Redo());
	return StepName;
}

std::string FEditor::WriteState() const
{
	std::string State = FJsonWriter::Write(FSceneSerializer::SaveToJson(GetScene()), EJsonFormat::Compact);
	const std::string Assets = EditedAssets.WriteState();
	if (!Assets.empty())
	{
		State += '\n';
		State += Assets;
	}
	return State;
}

void FEditor::RecordChanges(std::string_view StepName)
{
	// What a game changes is the copy's, which goes when the game stops: the history waits, as the scene being edited
	// does.
	if (IsPlaying())
	{
		return;
	}
	if (History.Record(std::string(StepName), WriteState()))
	{
		// No redo can bring back what the last undo or redo took away any longer, and the scene gives its identifiers
		// to the entities that it makes next.
		std::erase_if(SelectedEntityIds,
			[this](int64 EntityId)
			{ return std::ranges::find(SelectedIdsToBeGivenOut, EntityId) != SelectedIdsToBeGivenOut.end(); });
		SelectedIdsToBeGivenOut.clear();
		CopiedEntities.NoteStepRecorded();
	}
}

void FEditor::RestoreState(const std::string& State)
{
	const FStateParts Parts = SplitState(State);

	// The assets first: the scene that is loaded next finds them by their paths, as the objects that the editor keeps.
	EditedAssets.RestoreState(Parts.AssetText);

	std::string Error;
	WScene* const Restored = FSceneSerializer::LoadFromText(Parts.SceneText, Error);
	// The state was written by WriteState, so only a mistake in the engine can make it unreadable.
	WW_CHECKF(Restored != nullptr, "A state of the undo history could not be loaded: {}", Error);
	ReplaceScene(*Restored);

	// What is selected and not there now stays selected, for a redo or an undo that brings it back; but the
	// identifiers that the scene is still to give out may go to entities that it makes next (see RecordChanges).
	SelectedIdsToBeGivenOut.clear();
	for (const int64 EntityId : SelectedEntityIds)
	{
		if (EntityId >= Restored->GetNextId())
		{
			SelectedIdsToBeGivenOut.push_back(EntityId);
		}
	}
	// Of what is hidden, what the scene is still to give the identifier of out again is let go of at once, unlike what
	// is selected: an entity that a redo brings back with such an identifier is shown again, and none that the scene
	// makes next can be found hidden.
	std::erase_if(HiddenEntityIds, [Restored](int64 EntityId) { return EntityId >= Restored->GetNextId(); });
	// Entities that were copied find what the scene has in this state, and nothing that it makes from here on.
	CopiedEntities.NoteStateRestored(Restored->GetNextId());

	// The history's current state has to be what the scene and the assets now write down as, or the next command
	// would seem to have changed them. It is the same text unless something does not survive being saved and loaded
	// exactly, or an asset's value could not be put back.
	History.ReplaceCurrentState(WriteState());
	// A state may be of the scene measured from another origin, as one before or after Scene.SetWorldOrigin.
	FollowSceneOrigin();
}

void FEditor::FollowSceneOrigin()
{
	const FWorldSector SceneOrigin = GetScene().GetWorldOrigin();
	if (SceneOrigin == CameraOrigin)
	{
		return;
	}

	const std::optional<FVector> Shift = FWorldSector::FindShift(CameraOrigin, SceneOrigin);
	CameraOrigin = SceneOrigin;
	if (Shift.has_value())
	{
		// A finite place moved by at most 2^53 metres is finite, so the camera stays one that a picture is drawn from.
		ViewportCamera.Location += *Shift;
	}
	else
	{
		// Where the two origins are too far apart for a shift, so is any place in the one from the other's: the camera
		// begins again where a new one is, in sight of the new origin.
		ViewportCamera = FViewportCamera();
	}
}

void FEditor::ReplaceScene(WScene& NewScene)
{
	WScene* const OldScene = Scene.Get();
	NewScene.AddToRoot();
	Scene = &NewScene;
	if (OldScene != nullptr)
	{
		OldScene->Destroy();
	}
}
