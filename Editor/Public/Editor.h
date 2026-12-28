#pragma once

#include "CoreMinimal.h"

#include "Assets/AssetPictures.h"
#include "Assets/EditedAssets.h"
#include "Audio/AudioDeviceBackends.h"
#include "Commands/CommandRegistry.h"
#include "Commands/CommandResult.h"
#include "EditorGraphics.h"
#include "History/CopiedEntities.h"
#include "History/UndoHistory.h"
#include "Logging/MemoryLogSink.h"
#include "Math/WorldSector.h"
#include "Object/WeakObjectPtr.h"
#include "Play/PlayState.h"
#include "Project/Project.h"
#include "Rendering/CameraView.h"
#include "Rendering/SceneViewMode.h"
#include "Scripts/ScriptBuild.h"
#include "Scripts/ScriptsState.h"
#include "Settings/EditorSettings.h"
#include "Viewport/GizmoSettings.h"
#include "Viewport/ViewportCamera.h"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class FAudioEngine;
class FGameModule;
class FInputState;
class FJsonValue;
class FPlaySession;
class WScene;
struct FScriptSourceList;

/** Log category of the editor. */
extern EDITOR_API FLogCategory LogEditor;

/** Log category of the scripts of a project in the editor: their builds and what becomes of the module they make. */
extern EDITOR_API FLogCategory LogScripts;

/**
 * The editor without its windows: the scene being edited and the commands that change it.
 *
 * Everything the editor does is a command (see FCommandRegistry), and ExecuteCommand is how the user interface, the
 * tests and the agent interface all make it do something. An FEditor needs no window, graphics card or user, so
 * the whole of the editor's behaviour can be driven and tested unattended.
 *
 * An editor always has a scene: an empty one called "Untitled" to begin with. The editor keeps its scene alive.
 * It may have a project (FProject), which is where the assets that scenes refer to are, and which says which plugins
 * are active. It knows which entities of the scene are selected, the ones that the user is working on. It knows from
 * where the scene is looked at: the camera of the viewport, which is the user's eye and not something in the scene.
 * It knows how the gizmo is set that things are moved with in the viewport. It remembers the entities that were
 * copied last, so that pasting them finds what they refer to (FCopiedEntities). It remembers which projects were
 * opened last, and how its user interface was laid out (FEditorSettings), from one run to the next if it is given a
 * file to keep that in. It keeps what is logged while it exists, for the user and for an agent to read. And it has
 * the one render device that whatever draws for it draws with, which it opens only when something first draws
 * (GetGraphics), and draws pictures of assets with it (GetAssetPictures).
 *
 * Every change to the scene can be undone. After each command that can change the scene (ECommandEffect), the
 * editor writes the scene down, and if it differs from what it was, that is a step of the history; Undo and Redo
 * put the scene of an earlier or later step back. A command therefore has nothing to do to be undoable. Undo and Redo,
 * and ReloadScene and LoadGameModule, by which the classes that exist change, replace the scene object with one that
 * was loaded from what was written down, so its entities and components are new objects with the identifiers they had:
 * refer to them by identifier, not by pointer, from one command to the next.
 *
 * The editor also changes assets that it can save, material files, and keeps them while their changes are not saved
 * or can be undone (FEditedAssets). What is written down after a command is the scene and the assets that differ from
 * what they were, so that a change to a material is a step of the same history; Undo and Redo put an asset's values
 * back on the object that every component which refers to it shares, and never write its file.
 *
 * The editor plays the game in a copy of the scene being edited (StartPlay). While a game exists, the copy is the
 * scene that is shown and that commands act on; the scene being edited waits, untouched, and is the editor's scene
 * again, the same object, when the game stops. What a game changes is no step of the history, and goes with the
 * copy. The sounds of a game are played in the editor's audio engine (GetAudio), which has no sound device and mixes
 * the samples of each frame that the game plays, unless the editor is told to open one (OpenAudioDevice), as the
 * editor in its window is.
 *
 * The editor builds the scripts of its project in the background (StartScriptBuild): Update, which is called between
 * two frames of the user interface and between two messages of an agent, looks how far the build has got
 * (AdvanceScriptBuild), and loads the game module that it made in the place of the one that is loaded (LoadGameModule),
 * while the scene stays what it is. A command that waits for a build looks too, and loads nothing.
 *
 * Create and destroy an editor on the main thread.
 */
class FEditor
{
public:
	/** The name of a new scene that was not given one. */
	static constexpr std::string_view DefaultSceneName = "Untitled";

	/** The name of a step of the history that is a change made without a command, to the scene or to a kept asset. */
	static constexpr std::string_view DirectChangeStepName = "Direct change";

	/** Creates an editor with an empty scene and the editor's own commands. */
	EDITOR_API FEditor();

	/**
	 * Stops a game that plays, gives up the assets that the editor keeps, as SetProject does, destroys the editor's
	 * scene, and gives up the content directory of its project. An editor that has a project leaves no plugin active
	 * (FPluginManager); one that has none leaves the active plugins as they are. Scripts that are loaded are unloaded,
	 * once garbage was collected and what they left behind was let go of with a warning for each (LoadGameModule).
	 * Where that is refused, they stay loaded until the program ends, and an error says why.
	 */
	EDITOR_API ~FEditor();

	FEditor(const FEditor&) = delete;
	FEditor& operator=(const FEditor&) = delete;

	/** Returns the editor's commands. Register a command here to add something the editor can do. */
	FCommandRegistry& GetCommands()
	{
		return Commands;
	}

	const FCommandRegistry& GetCommands() const
	{
		return Commands;
	}

	/**
	 * Carries out a command on this editor; see FCommandRegistry::Execute. If the command can change the scene or the
	 * assets that the editor changes (ECommandEffect), and either is different afterwards, the difference becomes a
	 * step of the history, named after the command, that Undo can undo; while a game exists, nothing is a step. While
	 * a game plays, a command that says it cannot be given then (ECommandWhilePlaying::Refused) fails with a sentence
	 * that says why, and does nothing.
	 *
	 * @param Arguments A JSON object with one member per argument, or JSON null for no arguments.
	 */
	EDITOR_API FCommandResult ExecuteCommand(std::string_view Name, const FJsonValue& Arguments);

	/**
	 * Returns the scene that the editor shows and that commands act on: the scene being edited, or while a game
	 * exists, the game's copy of it. Do not keep the reference from one command to the next: Undo, Redo, SetScene,
	 * ReloadScene, LoadGameModule, StartPlay and StopPlay replace the scene object.
	 */
	EDITOR_API WScene& GetScene() const;

	/**
	 * Makes another scene the one being edited, and destroys the scene it replaces with everything in it. The
	 * history starts anew: what was done to the old scene can no longer be undone. A game that plays is stopped
	 * first.
	 *
	 * @param NewScene A valid scene, which is not the copy of a game that this call stops. The editor keeps it alive
	 * from now on. Only the editor may destroy it.
	 * @param NewScenePath The file NewScene was loaded from; empty for a scene that has no file yet.
	 */
	EDITOR_API void SetScene(WScene& NewScene, std::filesystem::path NewScenePath);

	/** Returns whether a game plays in the editor, and whether it is paused. */
	EDITOR_API EPlayState GetPlayState() const;

	/** Returns true while a game exists, playing or paused. */
	bool IsPlaying() const
	{
		return PlaySession != nullptr;
	}

	/**
	 * Returns the input of the game's play session (FPlaySession::GetInput), which the game reads, or null while no
	 * game exists. Keep no pointer to it from one command or frame to the next: a game that stops and starts in between
	 * has a new one, in which nothing is down. Nothing in the editor lets go of what it holds but the viewport panel,
	 * when it stops feeding the game (D-132); a pause does not.
	 */
	EDITOR_API FInputState* GetPlayInput();

	/** Returns the input of the game's play session, or null while no game exists, to be read. */
	EDITOR_API const FInputState* GetPlayInput() const;

	/**
	 * Begins a game in a copy of the scene being edited, made from what the history keeps of it: what a saved file
	 * of the scene would hold, with the same identifiers. Every component of the copy begins play. The game's physics
	 * comes from the backend of the active plugins (FPhysicsBackends::FindActive), and without one the game plays
	 * without physics; its sounds are played in the editor's audio engine (GetAudio), which pausing the game pauses
	 * where it has a device (FPlaySession::Pause). From now until the game stops, GetScene is the copy, a change to it
	 * is no step of the history, and Undo and Redo do nothing. A change made without a command before the game is a
	 * step first, and an open step is ended. Identifiers of entities that are gone are dropped from what is selected,
	 * which carries into the game.
	 *
	 * A fatal error while a game exists.
	 */
	EDITOR_API void StartPlay();

	/**
	 * Pauses the game: real time no longer passes for it (AdvancePlay), and it goes on only a frame at a time
	 * (StepPlay). An audio engine with a device falls silent until the game is resumed, and the frames played meanwhile
	 * are not heard; one without mixes them. A fatal error while no game exists.
	 */
	EDITOR_API void PausePlay();

	/** Lets a paused game go on as real time passes. A fatal error while no game exists. */
	EDITOR_API void ResumePlay();

	/**
	 * Lets real time pass for a game that plays: plays the frames that the time makes due, at most five at once
	 * (FPlaySession::Advance). Does nothing without a game or while it is paused. The editor's window calls it in
	 * every frame, and nothing else does, so that in an agent's session and in a test a game goes on only by
	 * StepPlay.
	 *
	 * @param ElapsedSeconds The real time since the last call.
	 */
	EDITOR_API void AdvancePlay(double ElapsedSeconds);

	/**
	 * Plays frames of the game now, whether it is paused or not, and leaves it paused or not as it was.
	 *
	 * @param FrameCount How many frames to play: at least one. Anything else, or no game, is a fatal error.
	 */
	EDITOR_API void StepPlay(int32 FrameCount);

	/**
	 * Stops the game: every component of the copy that began play ends it, the copy is destroyed with whatever the
	 * game changed, and the scene being edited is the editor's scene again, the very object it was, untouched. An
	 * open step, begun during the game, is dropped. What is selected carries back, without what only the game had.
	 * The camera of the viewport, the view mode and the gizmo stay as the game left them.
	 *
	 * A fatal error while no game exists.
	 */
	EDITOR_API void StopPlay();

	/**
	 * Undoes the last step of the history: puts the scene back as it was before it. A change made to the scene
	 * without a command since the last step is a step of its own, called DirectChangeStepName, and is what is undone.
	 *
	 * @return The name of the step that was undone, or nothing if there was no step to undo or a game exists.
	 */
	EDITOR_API std::optional<std::string> Undo();

	/**
	 * Redoes the step that was undone last: puts the scene back as it was after it. Nothing can be redone once the
	 * scene has changed since the undo.
	 *
	 * @return The name of the step that was redone, or nothing if there was no step to redo or a game exists.
	 */
	EDITOR_API std::optional<std::string> Redo();

	/**
	 * Begins a step of the history that is made of several commands. Until EndStep the commands that are given
	 * change the scene as always but are not steps by themselves, and EndStep makes everything that has changed
	 * one step with the given name: what the user did as one thing, such as deleting three entities or dragging
	 * one across the viewport, is undone as one thing. A change made since the last step is a step of its own
	 * first, as it is before an undo.
	 *
	 * Steps do not nest: beginning one while another is open is a fatal error. Undo and Redo while no game exists, a
	 * scene that replaces the one being edited, and the beginning and end of a game end an open step. A step during a
	 * game records nothing, and Undo and Redo, which do nothing then, leave it open.
	 */
	EDITOR_API void BeginStep(std::string StepName);

	/**
	 * Ends the step that BeginStep began: what has changed since is one step of the history, or none if nothing
	 * has. Does nothing if no step is open.
	 */
	EDITOR_API void EndStep();

	/** Returns true between BeginStep and what ends the step. */
	bool IsStepOpen() const
	{
		return OpenStepName.has_value();
	}

	/** Returns the steps that can be undone and redone. */
	const FUndoHistory& GetHistory() const
	{
		return History;
	}

	/** Returns the assets that the editor changes; FEditedAssets::SetProperty is the one way to change one. */
	FEditedAssets& GetEditedAssets()
	{
		return EditedAssets;
	}

	const FEditedAssets& GetEditedAssets() const
	{
		return EditedAssets;
	}

	/** Returns the file the scene was opened from or last saved to. Empty for a scene that has no file yet. */
	const std::filesystem::path& GetScenePath() const
	{
		return ScenePath;
	}

	/** Records the file the scene now belongs to, after it has been saved there. */
	EDITOR_API void SetScenePath(std::filesystem::path NewScenePath);

	/**
	 * Returns the identifiers of the selected entities, in the order they were selected. What is shown for one
	 * entity, as its properties are, is shown for the last of them. An entity that no longer exists is not among
	 * them, and is selected again if an undo or a redo brings it back, unless a game began or stopped in the
	 * meantime: what is selected carries into a game and back by identifier, and the identifiers that no entity has
	 * then are dropped. Nor once a step of the history is recorded after the undo or redo that took away an entity
	 * that was made after the state it went back to: no redo brings that entity back then, and the scene gives its
	 * identifier to the next entity that it makes, which is not selected for it.
	 */
	EDITOR_API std::vector<int64> GetSelection() const;

	/** Returns true if the entity with the given identifier exists and is selected. */
	EDITOR_API bool IsSelected(int64 EntityId) const;

	/**
	 * Selects the given entities and no others. What is selected is not part of the scene: selecting is not a step
	 * of the history, and a scene that replaces the one being edited (SetScene) starts with nothing selected.
	 *
	 * @param EntityIds The identifiers of the entities, in the order they count as selected. An identifier that is
	 * given more than once counts where it is given first, and one that no entity of the scene has is ignored.
	 */
	EDITOR_API void SetSelection(const std::vector<int64>& EntityIds);

	/**
	 * Returns the identifiers of the entities that the viewport leaves out of the scene being edited, with everything
	 * below them, in the order they were hidden: what its picture, a picture that Viewport.Capture takes, a click and
	 * a drop leave out (FSceneRenderer::HiddenEntities). None while a game plays, which shows everything. An entity
	 * that is deleted is not among them, and is hidden again when an undo brings it back, whatever was hidden or
	 * shown while it was gone: it then counts before the entities that were set hidden meanwhile. One that an undo
	 * takes back to before it was made is let go of at once, as the scene gives its identifier out again: a redo that
	 * makes it once more makes it shown.
	 */
	EDITOR_API std::vector<int64> GetHiddenEntities() const;

	/** Returns true if the entity with the given identifier exists and is hidden itself, not only below a hidden one.
	 */
	EDITOR_API bool IsHidden(int64 EntityId) const;

	/**
	 * Returns true if the viewport leaves the entity with the given identifier out: the entity exists, and it or an
	 * entity above it is hidden. Never while a game plays.
	 */
	EDITOR_API bool IsLeftOutOfViewport(int64 EntityId) const;

	/**
	 * Hides the given entities and shows every other entity of the scene. What is remembered of hidden entities that
	 * are deleted stays as it is, for the undo that brings one back. What is hidden is not part of the scene: hiding is
	 * not a step of the history, and a scene that replaces the one being edited (SetScene) starts with nothing hidden.
	 * A game cannot be hidden in: calling this while a game plays is a fatal error.
	 *
	 * @param EntityIds The identifiers of the entities, in the order they count as hidden. An identifier that is given
	 * more than once counts once, where it is given first, and one that no entity of the scene has is ignored.
	 */
	EDITOR_API void SetHiddenEntities(const std::vector<int64>& EntityIds);

	/**
	 * Remembers a document of entities as the one that was copied last from the scene that the editor shows: what
	 * Entity.Copy calls with what it returns. Pasting that document finds what it names outside itself, the parents of
	 * its entities and what their properties refer to, for as long as the identifiers mean what they meant
	 * (FCopiedEntities). The editor forgets it when another scene replaces the one being edited (SetScene).
	 *
	 * @param Document What FSceneSerializer::SaveEntitiesToJson returned for entities of GetScene.
	 */
	EDITOR_API void NoteCopiedEntities(const FJsonValue& Document);

	/**
	 * Returns how far the identifiers that a document of entities names outside itself can be followed in the scene
	 * that the editor shows: what FSceneSerializer::LoadEntitiesFromJson takes as its SharedIdLimit when the document
	 * is pasted.
	 *
	 * @return 0, which lets none be followed, for every document but the one that was copied last, unchanged.
	 */
	EDITOR_API int64 FindSharedIdLimit(const FJsonValue& Document) const;

	/**
	 * Returns the point of view from which the viewport shows the scene, in the places of the scene that it shows:
	 * measured from that scene's world origin. For as long as the same scene is shown, the game's copy of it included,
	 * the camera stays where it is in the world: when the scene comes to be measured from another origin, by a command,
	 * a frame of a game or its end, an undo or a redo, the camera is moved by the shift between the two (D-131), or put
	 * where a new camera is where the two are too far apart for a shift. When another scene is shown, which is another
	 * world, the camera keeps its numbers.
	 */
	const FViewportCamera& GetViewportCamera() const
	{
		return ViewportCamera;
	}

	/**
	 * Moves the camera of the viewport. It is the user's point of view and not part of the scene, so moving it is
	 * not a step of the history, and it keeps its numbers when another scene is opened.
	 *
	 * @param NewCamera A valid camera (FViewportCamera::IsValid), in the places of the scene that is shown. Anything
	 * else is a fatal error.
	 */
	EDITOR_API void SetViewportCamera(const FViewportCamera& NewCamera);

	/**
	 * Returns whether the viewport and Viewport.Capture show the scene through the camera of a game: while a game
	 * exists, playing or paused, and has a camera that has begun play (WScene::FindGameCamera, D-133).
	 */
	EDITOR_API bool IsGameCameraShown() const;

	/**
	 * Returns the point of view from which the viewport's picture and Viewport.Capture are drawn, in the places of the
	 * scene that is shown: the game's camera's view (WCameraComponent::MakeView) while it is shown (IsGameCameraShown),
	 * and otherwise the viewport's camera's. Always a valid view.
	 */
	EDITOR_API FCameraView GetPictureView() const;

	/** Returns how the viewport shades the scene. */
	ESceneViewMode GetViewMode() const
	{
		return ViewMode;
	}

	/** Makes the viewport shade the scene in another way. Like the camera, this is not part of the scene. */
	void SetViewMode(ESceneViewMode NewViewMode)
	{
		ViewMode = NewViewMode;
	}

	/** Returns how the gizmo of the viewport is set: what dragging it does, along which axes, and in what steps. */
	const FGizmoSettings& GetGizmoSettings() const
	{
		return GizmoSettings;
	}

	/**
	 * Sets the gizmo of the viewport. Like the camera, this is how the user works and not part of the scene: it is
	 * not a step of the history, and it stays as it is when another scene is opened.
	 *
	 * @param NewSettings Valid settings (FGizmoSettings::IsValid). Anything else is a fatal error.
	 */
	EDITOR_API void SetGizmoSettings(const FGizmoSettings& NewSettings);

	/** Returns the project being worked on, or null while none is open. */
	const FProject* GetProject() const
	{
		return Project.has_value() ? &*Project : nullptr;
	}

	/**
	 * Makes a project the one being worked on. It first stops a game that plays, and gives up the assets that the
	 * editor keeps (FEditedAssets): changes to them that were not saved are lost, each asset put back to what its file
	 * says, with one warning in the log that names them. Its content directory then becomes the directory that asset
	 * paths are relative to (FAssetManager), and the scene is replaced by an empty one, with a history that starts
	 * anew. A build of the scripts of the project before is ended if it runs, and forgotten (GetScriptBuild), with a
	 * module that waits to be loaded (AreScriptsWaiting). The editor gives the content directory up again when it is
	 * destroyed. The project becomes the first of the projects that the settings remember as opened last.
	 *
	 * The scripts are left to the next Update in which no game exists, no step is open and no build of scripts runs,
	 * as this may be asked for while the user interface is drawn: until then those of the project before are loaded.
	 * That Update unloads them, and loads what was built last from the new project's scripts, if there is such a
	 * build and it fits. Where the scripts of the project before cannot be unloaded, they stay, with an error, and
	 * nothing of the new project is loaded until a load succeeds.
	 *
	 * The plugins that the project enables (FProject::GetPlugins) and this build has become exactly the active ones
	 * (FPluginManager), in place of those that were active. A plugin that the project enables and this build does not
	 * have, as one that it names in other capitals, is warned about and stays in the project's list. If the plugins
	 * cannot all be activated, as where the system cannot load a library, none of them is active, and an error says
	 * why. The editor makes no plugin active when it is destroyed with a project open (D-118). SetProjectPlugins
	 * changes which plugins the open project enables.
	 */
	EDITOR_API void SetProject(FProject NewProject);

	/**
	 * Changes which plugins the open project enables, which is what Plugin.Enable and Plugin.Disable do (D-119): those
	 * of them that this build has become exactly the active ones, the project file is written with them, the content
	 * revision changes, as for every command that writes the project file, and the scene is loaded again (ReloadScene),
	 * so that the components of the classes of a plugin that is now active are real and those of one that is no longer
	 * active are kept as missing components with their data.
	 *
	 * Fails, and changes nothing, if the plugins cannot be activated, as where one depends on a plugin that is not
	 * among them or the system cannot load a library, or if the project file cannot be written: the plugins that were
	 * active are then active again.
	 *
	 * A fatal error while no project is open, while a game exists, and for names that are not valid names of plugins
	 * or are given twice (FProject::SetPlugins).
	 *
	 * @param Plugins The plugins that the project is to enable, in any order. Those that this build does not have stay
	 * in the project's list and are not activated.
	 * @param OutError Receives the reason on failure.
	 * @return True if the project enables the plugins now.
	 */
	EDITOR_API bool SetProjectPlugins(std::vector<std::string> Plugins, std::string& OutError);

	/**
	 * Begins to build the scripts of the project that is open into its game module (FScriptBuild), in the background:
	 * Update and AdvanceScriptBuild advance the build, and once it has succeeded, Update loads the module that it made,
	 * or leaves it for a later call (AreScriptsWaiting). GetScriptBuild gives the build, which says how far it has got.
	 *
	 * @param OutError Set to a sentence that says why if no build was begun: no project is open, a build runs already,
	 *		  or FScriptBuild::Start refuses. The build before is then still the one that GetScriptBuild gives.
	 */
	EDITOR_API bool StartScriptBuild(std::string& OutError);

	/** Returns the build that runs, or the last that has ended; null if none was begun since the project was opened. */
	const FScriptBuild* GetScriptBuild() const
	{
		return ScriptBuild.get();
	}

	/**
	 * Has the builds that begin from now on built with what another file than the engine's own says, and ended after
	 * another time. For tests, which build with a program that stands in for CMake.
	 *
	 * @param File The file, as FScriptBuildDescription reads it.
	 * @param LongestSeconds How long a build may take before it is ended (FScriptBuild::Start).
	 */
	EDITOR_API void SetScriptBuildDescription(
		std::filesystem::path File, double LongestSeconds = FScriptBuild::TimeLimitSeconds);

	/**
	 * Returns the file that says what the engine was built with (FScriptBuildDescription), which the builds that begin
	 * from now on read, and Script.ReadEngineHeader for where the engine's sources are.
	 */
	const std::filesystem::path& GetScriptBuildDescriptionFile() const
	{
		return ScriptBuildDescriptionFile;
	}

	/**
	 * Looks how far the build of the scripts that runs has got, without waiting for it (FScriptBuild::Update), and
	 * loads and unloads nothing, so that code which holds objects of the scene may call it, and the user interface
	 * while it is drawn. Script.Build and Script.GetStatus call it again and again while they wait, and Update calls it
	 * first. Does nothing while no build runs.
	 *
	 * The call that finds that the build has ended writes each of its errors and warnings to the log, as an Error or a
	 * Warning of LogScripts, and finds the state of the scripts again (GetScriptsState). Where the build succeeded, its
	 * module waits for Update from then on (AreScriptsWaiting), and the list of the files that it was built from, as
	 * they were when the build began, is written beside it (D-140), with a warning where it cannot be.
	 */
	EDITOR_API void AdvanceScriptBuild();

	/**
	 * Returns whether the project has scripts to build and whether those that are loaded are out of date, as was found
	 * last: when a project was opened, a build ended or scripts were loaded or unloaded, and by RefreshScriptsState.
	 */
	const FScriptsState& GetScriptsState() const
	{
		return ScriptsState;
	}

	/**
	 * Finds the state of the scripts again, which walks the project's Source directory: for whoever writes or removes a
	 * file of the scripts, or has to know what another program has done to them. Never call it in every frame.
	 */
	EDITOR_API void RefreshScriptsState();

	/**
	 * Does what has to be done where no code further up the stack holds an object of the scene: advances a build of the
	 * scripts (AdvanceScriptBuild), and once a build has succeeded loads the module that it made (LoadGameModule),
	 * or leaves it for a later call (AreScriptsWaiting). After another project was opened (SetProject), it unloads the
	 * scripts of the one before and loads those that were built last from the new one's, as soon as no game exists, no
	 * step is open and no build runs. A build that does not fit, as one from before the engine was built with other
	 * headers or another compiler or the project was moved, is not loaded, with a warning to LogScripts, and
	 * GetScriptLoadError says why. The editor's window calls it at the beginning of every frame, the agent server
	 * after every message and the frame of a test of the user interface before it draws (D-139). A fatal error while
	 * the user interface is drawn (IsInUiFrame).
	 */
	EDITOR_API void Update();

	/**
	 * Returns whether a build has succeeded whose module is still to be loaded: while a game exists, while a step of
	 * the history is open (BeginStep), as during a drag of the gizmo, and while another build runs. The first Update
	 * after these have ended tries to load it, also where the other build has failed, and GetScriptLoadError says why
	 * where it was not loaded.
	 */
	bool AreScriptsWaiting() const
	{
		return WaitingModuleDirectory.has_value();
	}

	/**
	 * Loads the scripts of the open project from a game module that was built (FGameModule), in the place of those that
	 * are loaded: what Update does with the module of a build that has succeeded, and how a test loads one without a
	 * build. The scene being edited is loaded again with the classes of the new scripts from what the history keeps of
	 * it, as ReloadScene loads it: what is saved of each component is kept by the names of its properties, a property
	 * that is new has its default value, one that is gone is dropped with a warning, and a component whose class is
	 * gone is kept as a missing component with its data. What is selected, hidden and copied, the camera, what a
	 * material has that is not saved, and what can be undone and redone are kept; a change made without a command is a
	 * step first, an open step ends, and the load is no step. The assets that the scene refers to stay loaded, and no
	 * file of theirs is read again.
	 *
	 * Garbage is collected. What the scripts before left behind then, objects of their classes that something keeps,
	 * and sinks and a handler of fatal errors that they gave the log, is let go of (FGameModule::LetGo), with a warning
	 * to LogScripts for each.
	 *
	 * A module is refused with the scripts and the scene untouched where no project is open, where
	 * FGameModule::CheckBuild refuses it, and where it was built from another directory than the project's sources
	 * (FProject::GetSourceDirectory), however either is spelt. Where the scripts that are loaded cannot be unloaded,
	 * because a class that is not theirs derives from one of them, they stay, without what they had left behind, which
	 * has been let go of by then, and where the system cannot load the new ones, those before are loaded again; if
	 * these cannot be either, no scripts are loaded, and their components are missing ones. The scene is loaded again
	 * in each of these cases. Whatever the reason, it is logged as an error to LogScripts.
	 *
	 * A fatal error while a game exists and while the user interface is drawn (IsInUiFrame).
	 *
	 * @param BuiltDirectory The whole path of the directory with the module's library and its stamp.
	 * @param OutError Set to a sentence that says why if the module was not loaded.
	 * @return True if the scripts are those of the module now.
	 */
	EDITOR_API bool LoadGameModule(const std::filesystem::path& BuiltDirectory, std::string& OutError);

	/**
	 * Returns the scripts that are loaded, for whoever asks for their classes, or null while none are. Nobody keeps the
	 * pointer beyond the command or the frame that asked: an Update can put another module in this one's place.
	 */
	const FGameModule* GetGameModule() const
	{
		return GameModule.get();
	}

	/**
	 * Returns the sentence that says why the scripts that were given to LoadGameModule last, by Update or by anything
	 * else, were not loaded, or why the last build of the project that was opened was not, or why the scripts of the
	 * project before could not be unloaded for it; empty if the last were loaded, or if there were none since the
	 * project was opened.
	 */
	const std::string& GetScriptLoadError() const
	{
		return ScriptLoadError;
	}

	/** Returns whether the editor's user interface is being drawn at this moment (FScopedUiFrame). */
	bool IsInUiFrame() const
	{
		return bIsInUiFrame;
	}

	/**
	 * Loads the scene being edited again from what the history keeps of it, after the classes that exist have
	 * changed: a component whose class is not found is kept as a missing component, with its data (D-117), and one
	 * that was missing is made of its class where the class is found now. Whatever makes the classes of plugins be
	 * found or not calls this afterwards, as SetProjectPlugins does; LoadGameModule, by which classes go from memory,
	 * loads the scene again itself.
	 *
	 * A change made without a command is a step first, and an open step ends, as before a game; the load itself is no
	 * step. What is selected, what is hidden, what was copied, what a material has that is not saved, and what can be
	 * undone and redone are kept. The scene object is replaced, with all its entities and components, which keep their
	 * identifiers. A fatal error while a game exists.
	 */
	EDITOR_API void ReloadScene();

	/**
	 * Returns a number that changes whenever what the project's content holds may have changed through the editor:
	 * another project was opened, or a command wrote the project file or a file of the content. Whoever shows the
	 * content reads it again when the number is not the one it read it at. A file that another program changes changes
	 * nothing here.
	 */
	int64 GetContentRevision() const
	{
		return ContentRevision;
	}

	/**
	 * Says that what the project's content holds may have changed: what a command that writes the project file or a
	 * file of the content calls, and one that writes a file of the project's Source directory does not (D-140).
	 */
	EDITOR_API void NoteContentChange();

	/** Returns what the editor remembers from one run to the next; see SetSettingsFile. */
	const FEditorSettings& GetSettings() const
	{
		return Settings;
	}

	/**
	 * Returns those of the projects that were opened last which are still there to be opened, the most recent
	 * first: what to offer a user who wants to go on where they left off. A project that was moved or deleted
	 * since is not among them, but is not forgotten either, and is back when its file is.
	 *
	 * The project files are read to find out. Ask when the answer is needed, not in every frame.
	 */
	EDITOR_API std::vector<FProject> FindRecentProjects() const;

	/**
	 * Has the editor keep its settings in a file: they are read from it now, if it is there, and written to it
	 * whenever they change. Before they change they are read again, so that what another editor has written
	 * there in the meantime is not lost.
	 *
	 * An editor that is given no file remembers for as long as it exists and no longer. That is what a test or a
	 * tool wants; the settings of the person who is logged in (FEditorSettings::GetUserFile) are for the editor
	 * that this person works in.
	 *
	 * A file that cannot be read as settings, or cannot be written, is reported in the log as a warning. The
	 * editor then goes on with what it remembers, and one that could not be read is replaced when the settings
	 * next change.
	 *
	 * @param File The file, which need not exist yet. An empty path ends the keeping of settings in a file.
	 */
	EDITOR_API void SetSettingsFile(std::filesystem::path File);

	/**
	 * Has the editor remember how its user interface is laid out (FEditorSettings::GetUiLayout): what the user
	 * interface calls when its layout has changed, so that the next one is laid out the same. Like a project that is
	 * opened, the layout is written to the file that the settings are kept in at once, after the file was read again.
	 * A layout that is the one remembered already writes nothing, unless it could not be written when it was given:
	 * it is then written now, so that a file that could not be written for a moment holds what the user interface
	 * gives when it is destroyed.
	 *
	 * @param Layout The layout as the user interface wrote it (FUiLayoutText), or a text of nothing for none.
	 */
	EDITOR_API void SetUiLayout(std::string Layout);

	/**
	 * Returns what has been logged while this editor exists, by the editor and by the engine: the most recent
	 * messages, which the Output Log shows and the command Log.Read returns. That a command failed, and why, is
	 * among them.
	 */
	const FMemoryLogSink& GetLog() const
	{
		return *LogSink;
	}

	/** Forgets what has been logged so far. What is logged from now on is kept as before. */
	EDITOR_API void ClearLog();

	/**
	 * Returns the editor's render device: what its window, and anything else that draws for the editor, draws with.
	 * It is opened the first time something draws, and kept until the editor is destroyed.
	 */
	FEditorGraphics& GetGraphics()
	{
		return Graphics;
	}

	const FEditorGraphics& GetGraphics() const
	{
		return Graphics;
	}

	/** Returns what draws the pictures of assets, as Asset.Capture returns them, with the stage it keeps for them. */
	FAssetPictures& GetAssetPictures()
	{
		return AssetPictures;
	}

	/**
	 * Returns the audio engine that the games of the editor play their sounds in (D-129): one without a device, which
	 * the frames of the game mix (EAudioAdvance::ByGameFrames), until OpenAudioDevice gives the editor one with a
	 * device. Do not keep the reference beyond a call of OpenAudioDevice, which can replace the engine.
	 */
	EDITOR_API FAudioEngine& GetAudio() const;

	/**
	 * Opens a sound device, through which the games of the editor are heard from then on: the editor's audio engine is
	 * replaced by one with the device. Where none can be opened, the editor keeps the engine that it has and warns
	 * once, to LogEditor, that its games are not heard. Only the editor in its window on the desktop opens one: a test,
	 * an agent's session and a screenshot do not, so that they are the same on every machine and make no sound.
	 *
	 * A fatal error while a game exists, whose sounds play in the engine that it was given.
	 *
	 * @param Backends The ways to a device that may be tried.
	 */
	EDITOR_API void OpenAudioDevice(EAudioDeviceBackends Backends);

	/**
	 * Returns the file that a path given to a command means: a relative path is relative to the content directory
	 * of the project, if one is open, so that a scene can be named as "Scenes/Level1.json". Any other path is
	 * returned as it is.
	 */
	EDITOR_API std::filesystem::path ResolveFilePath(const std::filesystem::path& Path) const;

	/**
	 * Returns the text that names a file to a command, and to the user: its path relative to the content
	 * directory of the project, with forward slashes, if the file is inside that directory, and its whole path
	 * otherwise. ResolveFilePath makes the file of it again, unless a name in the path is one that no text can hold,
	 * with half of a surrogate pair in it on Windows or bytes that are not UTF-8 elsewhere: such a file is named by
	 * its whole path as FFileHelper::PathToUtf8 writes it, with U+FFFD, also inside the content directory, and that
	 * text names another file (D-099).
	 */
	EDITOR_API std::string MakeProjectPath(const std::filesystem::path& File) const;

private:
	friend class FScopedUiFrame;

	/**
	 * Returns what the history keeps of a state: the scene written down, everything that is saved with it, as one
	 * line of compact JSON, and, if any kept asset differs from what it was when the history began, a line break
	 * and those assets (FEditedAssets::WriteState). Compact JSON has no line break, so the first one divides the two.
	 */
	std::string WriteState() const;

	/** Makes what has changed in the scene and in the kept assets since the last step a step of the history. */
	void RecordChanges(std::string_view StepName);

	/** Puts the kept assets back as a state of the history describes them, and replaces the scene with its scene. */
	void RestoreState(const std::string& State);

	/** Makes NewScene the scene being edited and destroys the one it replaces. */
	void ReplaceScene(WScene& NewScene);

	/**
	 * Unloads the scripts that are loaded, loads those of a module that was built, if one is given, or those before
	 * again where the new ones cannot be, and loads the scene again with whatever classes there are then (see
	 * LoadGameModule, which has made the checks).
	 */
	bool ReloadScripts(const std::optional<std::filesystem::path>& BuiltDirectory, std::string& OutError);

	/** Unloads the scripts of the project before, and has those that were built last wait, if they fit. */
	void TakeUpProjectScripts();

	/** Reads the list of the files that the module in a directory was built from, with a warning where it cannot be. */
	void ReadLoadedSources(const std::filesystem::path& BuiltDirectory);

	/** Returns the directory with what was built last from the scripts of the open project; nothing if nothing was. */
	std::optional<std::filesystem::path> FindLastScriptBuild() const;

	/**
	 * Collects garbage, lets go of what the scripts that are loaded have left behind, with a warning for each, and
	 * unloads them. Nothing of the editor may hold an object of theirs.
	 *
	 * @param OutError Set to the reason if they cannot be unloaded.
	 * @return True if no scripts are loaded, also where none were.
	 */
	bool UnloadScripts(std::string& OutError);

	/**
	 * Moves the camera of the viewport to the world origin of the scene that is shown, if it is measured from another:
	 * by the shift between the two, or to where a new camera is where FWorldSector::FindShift gives none, as after a
	 * game whose copy travelled further than a shift reaches. Called after whatever can change the origin of the scene
	 * that is shown, or show the scene being edited again in the place of the game's copy: a command, the frames of a
	 * game, its end, an undo, a redo and a reload. Another scene that is shown is no move of the origin: SetScene notes
	 * its origin as the camera's (CameraOrigin), and the camera keeps its numbers.
	 */
	void FollowSceneOrigin();

	/** Reads the settings from their file, if they are kept in one and it is there. */
	void ReadSettings();

	/**
	 * Writes the settings to their file, if they are kept in one, and logs a warning if they cannot be written.
	 *
	 * @return True if the file holds the settings now, or they are kept in none.
	 */
	bool WriteSettings() const;

	FCommandRegistry Commands;

	FUndoHistory History;

	/** The assets that the editor has changed, and keeps while the history or their unsaved changes need them. */
	FEditedAssets EditedAssets;

	/** See GetContentRevision. */
	int64 ContentRevision = 0;

	/** The name of the step that BeginStep began and nothing has ended yet. */
	std::optional<std::string> OpenStepName;

	/**
	 * The scene that is shown: the scene being edited, or the game's copy of it while a game exists. It is in the
	 * root set, which is what keeps it alive; this is how to find it.
	 */
	TWeakObjectPtr<WScene> Scene;

	/**
	 * The audio engine that the games play their sounds in; see GetAudio. Before the game, so that it outlives the game
	 * when the editor is destroyed.
	 */
	std::unique_ptr<FAudioEngine> Audio;

	/** The game that plays in a copy of the scene being edited; null while there is none. */
	std::unique_ptr<FPlaySession> PlaySession;

	/** The scene being edited while a game exists, set aside in the root set until the game stops; null otherwise. */
	TWeakObjectPtr<WScene> EditedScene;

	std::filesystem::path ScenePath;

	/** The identifiers of the selected entities, some of which may no longer exist; see GetSelection. */
	std::vector<int64> SelectedEntityIds;

	/** The identifiers of the hidden entities, some of which may no longer exist; see GetHiddenEntities. */
	std::vector<int64> HiddenEntityIds;

	/**
	 * The selected identifiers that the last undo or redo took from the scene, and that the scene will give out again:
	 * kept for a redo that brings their entities back, and dropped as soon as a step is recorded, after which none can,
	 * so that an entity made later does not turn out to be selected.
	 */
	std::vector<int64> SelectedIdsToBeGivenOut;

	/** The entities that were copied last, and how far their identifiers can still be followed. */
	FCopiedEntities CopiedEntities;

	FViewportCamera ViewportCamera;

	/**
	 * The world origin that the camera of the viewport is measured from: that of the scene that is shown, as
	 * FollowSceneOrigin last followed it or SetScene noted it for another scene.
	 */
	FWorldSector CameraOrigin;

	ESceneViewMode ViewMode = ESceneViewMode::Lit;

	FGizmoSettings GizmoSettings;

	std::optional<FProject> Project;

	FEditorSettings Settings;

	/** The file the settings are kept in; empty if they are kept nowhere. */
	std::filesystem::path SettingsFile;

	/**
	 * True if the layout that is remembered could not be written to the settings file when it was given, and the file
	 * has not been read since: SetUiLayout then writes it when it is given again.
	 */
	bool bHasUnwrittenUiLayout = false;

	/** The build of the project's scripts that runs or has ended last; null if there was none. */
	std::unique_ptr<FScriptBuild> ScriptBuild;

	/** The files that ScriptBuild was begun with; null if there was no build. */
	std::unique_ptr<FScriptSourceList> BuildSources;

	/** The scripts that are loaded; null while none are. */
	std::unique_ptr<FGameModule> GameModule;

	/** The files that the scripts that are loaded were built from; null where no scripts are, or nothing says it. */
	std::unique_ptr<FScriptSourceList> LoadedSources;

	/** See GetScriptsState. */
	FScriptsState ScriptsState;

	/** The directory with the module that the next Update which can loads; see AreScriptsWaiting. */
	std::optional<std::filesystem::path> WaitingModuleDirectory;

	/** Whether a project was opened whose scripts the next Update which can takes up; see SetProject. */
	bool bHasNewProject = false;

	/** See GetScriptLoadError. */
	std::string ScriptLoadError;

	/** See SetScriptBuildDescription. */
	std::filesystem::path ScriptBuildDescriptionFile;
	double LongestScriptBuildSeconds = FScriptBuild::TimeLimitSeconds;

	/** See IsInUiFrame. */
	bool bIsInUiFrame = false;

	/** The one render device that whatever draws for the editor draws with. */
	FEditorGraphics Graphics;

	/** What draws the pictures of assets; see GetAssetPictures. */
	FAssetPictures AssetPictures;

	/** Where the log's messages are kept for GetLog. The log has it for as long as the editor exists. */
	std::shared_ptr<FMemoryLogSink> LogSink;
};
