#pragma once

#include "CoreMinimal.h"

#include "Commands/CommandResult.h"
#include "Math/Vector.h"
#include "Ui/UiExistingFile.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

class FEditor;
class FJsonValue;
class FUiClipboard;
struct FTransform;
struct FUiAsset;
struct FUiNewEntity;

/**
 * The commands that the widgets of the user interface give the editor.
 *
 * A widget does nothing to the scene itself: it gives the editor a command, the same one that an agent or a test
 * would give (D-040). What the user does as one thing is one step of the history, with a name that says what it
 * was (D-054); if the user was in the middle of something else, a change begun with BeginChange, that ends first.
 * A command that fails is reported by the editor in its log, which the user interface shows, so most of what is
 * here does not return whether it worked. What reads or writes files does: the user has to be told at once.
 */
class FUiCommands
{
public:
	/**
	 * Project.New: makes a project and has the editor work on it.
	 *
	 * @param Directory The project's own directory, which is made if it is not there.
	 * @param Name The project's name, which also names its file.
	 */
	static FCommandResult NewProject(FEditor& Editor, const std::string& Directory, const std::string& Name);

	/** Project.Open: has the editor work on the project in a project file, or in a directory that holds one. */
	static FCommandResult OpenProject(FEditor& Editor, const std::string& Path);

	/** Scene.New: replaces the scene being edited with an empty one. */
	static void NewScene(FEditor& Editor);

	/**
	 * Scene.Save: writes the scene to its own file. The result says why if the file was not written, which the
	 * user has to be told and not only the log.
	 */
	static FCommandResult SaveScene(FEditor& Editor);

	/** Scene.Save to a file, which becomes the scene's. A relative path is relative to the project's content. */
	static FCommandResult SaveSceneAs(FEditor& Editor, const std::string& Path);

	/**
	 * Asset.CreateMaterial: makes a material file in the project's content, with the values of a new material. The
	 * result says why if it was not made, which the user has to be told and not only the log.
	 */
	static FCommandResult CreateMaterial(FEditor& Editor, const std::string& Path);

	/**
	 * Asset.CreatePrefab: makes a prefab file in the project's content of an entity with everything below it. The
	 * result names the file, or says why it was not made, which the user has to be told and not only the log.
	 *
	 * @param EntityId The entity that becomes the prefab's root.
	 * @param Path The file, relative to the content directory.
	 * @param ExistingFile Whether a file that is there is written over (the command's Overwrite).
	 */
	static FCommandResult CreatePrefab(
		FEditor& Editor, int64 EntityId, const std::string& Path, EUiExistingFile ExistingFile);

	/**
	 * Asset.Import: copies a file into a folder of the project's content, with the files that a .gltf model keeps its
	 * data in, and makes the folder if it is not there. The result names the file in the project, or says why it was
	 * not imported, which the user has to be told and not only the log.
	 *
	 * @param Source The file, anywhere on this machine.
	 * @param Folder The folder, relative to the content directory; "" for its top.
	 */
	static FCommandResult ImportFile(FEditor& Editor, const std::string& Source, const std::string& Folder);

	/**
	 * Asset.CreateFolder: makes a folder of the project's content, and the folders above it that are not there. The
	 * result says why if it was not made, which the user has to be told and not only the log.
	 */
	static FCommandResult CreateFolder(FEditor& Editor, const std::string& Path);

	/**
	 * Asset.Save: writes a material whose changes are not saved to its file. The result says why if it was not
	 * written, which the user has to be told and not only the log.
	 */
	static FCommandResult SaveAsset(FEditor& Editor, const std::string& AssetPath);

	/** Scene.Open: replaces the scene being edited with the one in a file. */
	static FCommandResult OpenScene(FEditor& Editor, const std::string& Path);

	/**
	 * Plugin.Enable: enables a plugin for the project, with the plugins that it depends on, and loads the scene again
	 * with their classes. The result says why if nothing was changed, which the user has to be told and not only the
	 * log.
	 */
	static FCommandResult EnablePlugin(FEditor& Editor, const std::string& Name);

	/**
	 * Plugin.Disable: disables a plugin for the project, and loads the scene again without its classes. The result
	 * says why if nothing was changed, as when another plugin that the project enables depends on it, which the user
	 * has to be told and not only the log.
	 */
	static FCommandResult DisablePlugin(FEditor& Editor, const std::string& Name);

	/**
	 * Script.Create: makes a script in the project's Source directory, a class that derives from WScript, in two files.
	 * The result says why if it was not made, which the user has to be told and not only the log.
	 *
	 * @param Name The name of the class without the W that it begins with, as "Mover".
	 */
	static FCommandResult CreateScript(FEditor& Editor, const std::string& Name);

	/**
	 * Script.Build: begins to build the project's scripts, and waits for nothing: FEditor::Update has what the build
	 * made loaded. Only with scripts to build, and while no build runs.
	 */
	static void BuildScripts(FEditor& Editor);

	/** Scene.List: returns the scene files of the project, or none if no project is open. */
	static std::vector<std::string> ListScenes(FEditor& Editor);

	/**
	 * Asset.List: returns the asset files of the project, and the files of assets that the engine has built in,
	 * in the order of their names.
	 */
	static std::vector<std::string> ListAssetFiles(FEditor& Editor);

	/**
	 * Asset.Describe: returns the assets of a file, which is loaded for it if it is not loaded.
	 *
	 * @param OutError Receives the reason if the file cannot be loaded.
	 * @return The assets, or nothing if the file cannot be loaded.
	 */
	static std::optional<std::vector<FUiAsset>> DescribeAssetFile(
		FEditor& Editor, const std::string& File, std::string& OutError);

	/**
	 * Edit.Undo: ends a change that is under way (EndChange), and then undoes the last step of the history, if there
	 * is one and no game plays.
	 */
	static void Undo(FEditor& Editor);

	/**
	 * Edit.Redo: redoes the step that was undone last, if there is one, no game plays and no step is open: what an
	 * open step changes takes the place of what could be redone.
	 */
	static void Redo(FEditor& Editor);

	/**
	 * Play.Start: begins a game in a copy of the scene being edited. Ends a change that is under way first. Only
	 * while no game exists.
	 */
	static void StartPlay(FEditor& Editor);

	/** Play.Pause: pauses the game. Only while a game plays. */
	static void PausePlay(FEditor& Editor);

	/** Play.Resume: lets the paused game go on. Only while a game is paused. */
	static void ResumePlay(FEditor& Editor);

	/** Play.Step: plays frames of the game, paused or not. Only while a game exists. */
	static void StepPlay(FEditor& Editor, int32 FrameCount);

	/**
	 * Play.Stop: stops the game, and shows the scene being edited again as it was. Ends a change that is under way
	 * first. Only while a game exists.
	 */
	static void StopPlay(FEditor& Editor);

	/**
	 * Returns those of the entities that exist and are not below another of them, in the order they were given:
	 * the ones to act on when what is done to an entity is done to everything below it, as moving it is.
	 */
	static std::vector<int64> GetTopmostEntities(const FEditor& Editor, const std::vector<int64>& EntityIds);

	/** Selection.Set: selects the entities with the given identifiers and no others. */
	static void SetSelection(FEditor& Editor, const std::vector<int64>& EntityIds);

	/**
	 * Selection.Set: adds an entity to what is selected, as the last of it, or takes it out if it is selected
	 * already. What a click on an entity does while Ctrl is held.
	 */
	static void ToggleSelection(FEditor& Editor, int64 EntityId);

	/** Viewport.SetHidden: hides the given entities in the viewport, with what is below them, and shows every other. */
	static void SetHidden(FEditor& Editor, const std::vector<int64>& EntityIds);

	/**
	 * Viewport.SetHidden: hides an entity in the viewport that is shown there, or shows one that is hidden, as its eye
	 * in the outliner does. Not while a game plays, in which nothing is hidden.
	 */
	static void ToggleHidden(FEditor& Editor, int64 EntityId);

	/**
	 * Entity.Create: creates an entity and selects it.
	 *
	 * @param ParentId The entity it is attached to; at the root of the scene if not given.
	 * @return The identifier of the new entity, or nothing if the editor refused.
	 */
	static std::optional<int64> CreateEntity(FEditor& Editor, const std::string& Name, std::optional<int64> ParentId);

	/** Entity.Rename. */
	static void RenameEntity(FEditor& Editor, int64 EntityId, const std::string& Name);

	/**
	 * Entity.Delete for each of the entities, as one step. An entity that goes with one of the others, because it
	 * is below it, needs no command of its own.
	 */
	static void DeleteEntities(FEditor& Editor, const std::vector<int64>& EntityIds);

	/**
	 * Entity.Duplicate for each of the entities that is not below one of the others, as one step, and selects the
	 * copies.
	 */
	static void DuplicateEntities(FEditor& Editor, const std::vector<int64>& EntityIds);

	/**
	 * Entity.Duplicate for each of the entities, and selects the copies. It is no step by itself: during a change
	 * (BeginChange) it is part of that change, as the copies are that a drag of the gizmo makes before it moves
	 * them.
	 *
	 * @return The identifier of the copy of each of the entities, in their order, or nothing where the editor
	 * refused to copy one.
	 */
	static std::vector<std::optional<int64>> CopyEntities(FEditor& Editor, const std::vector<int64>& EntityIds);

	/**
	 * Entity.Copy: puts the entities that are not below one of the others on a clipboard, each with its components
	 * and with everything below it, as the text of a document of entities, which PasteEntitiesFromClipboard makes
	 * copies from, in this editor or in another. It is no step: nothing in the scene changes. If none of the entities
	 * exists, nothing is copied and the clipboard keeps what it holds.
	 */
	static void CopyEntitiesToClipboard(FEditor& Editor, FUiClipboard& Clipboard, const std::vector<int64>& EntityIds);

	/**
	 * Returns true if a clipboard holds what PasteEntitiesFromClipboard makes entities from: the text of a document
	 * of entities. Whether the editor can read all of it is found out by pasting it.
	 */
	static bool CanPasteEntities(const FUiClipboard& Clipboard);

	/**
	 * Entity.Paste: makes the entities of the document that a clipboard holds, and selects those of them that are not
	 * below another. One step, named "Paste". Does nothing if the clipboard holds anything else, as text that was
	 * copied in another program. A document that cannot be read as a whole the editor refuses, and logs why.
	 */
	static void PasteEntitiesFromClipboard(FEditor& Editor, const FUiClipboard& Clipboard);

	/**
	 * Entity.SetParent for each of the entities that is not below one of the others, as one step: they keep their
	 * places in the world.
	 *
	 * @param ParentId The new parent; the root of the scene if not given.
	 */
	static void AttachEntities(FEditor& Editor, const std::vector<int64>& EntityIds, std::optional<int64> ParentId);

	/**
	 * Returns true if AttachEntities can give the entities this parent: it is none of them and below none of them.
	 */
	static bool CanAttachEntities(
		const FEditor& Editor, const std::vector<int64>& EntityIds, std::optional<int64> ParentId);

	/**
	 * Entity.Create and what follows it: makes an entity where the viewport's camera looks, or where the camera is
	 * (FUiNewEntity::Place), with the component and the mesh that it is to begin with, and selects it. One step, named
	 * "Add" and what the entity is called.
	 *
	 * @param NewEntity What to make. It is written in the code, not by the user, so a class of component that
	 * cannot be added or a mesh that does not exist is a mistake there, and a fatal error.
	 */
	static void AddEntity(FEditor& Editor, const FUiNewEntity& NewEntity);

	/**
	 * Asset.Place: puts an asset down where a tile of the Content Browser was let go of on the viewport, resting on
	 * the surface there where there is one, and selects what was placed. One step, named "Place" and what the entity
	 * is called. A command that fails, as for a model that cannot be read, the editor logs, and what is selected stays.
	 *
	 * @param Normal Which way the surface faces, a unit long; nothing in the air.
	 */
	static void PlaceAsset(FEditor& Editor,
		const std::string& AssetPath,
		const std::string& EntityName,
		const FVector& Location,
		const std::optional<FVector3f>& Normal);

	/**
	 * Object.SetProperty: gives a component an asset, as letting go of a tile on what shows it does. One step, named
	 * "Set" and the property's label, as the Details panel names the same change. What is selected stays.
	 */
	static void SetAssetReference(
		FEditor& Editor, int64 ComponentId, std::string_view PropertyName, const std::string& AssetPath);

	/** Viewport.Focus: brings the viewport's camera to where it sees the selected entities whole, if any are. */
	static void FocusSelection(FEditor& Editor);

	/** Component.Add: gives an entity a component of the named class. The step is named after the class. */
	static void AddComponent(FEditor& Editor, int64 EntityId, const std::string& ClassName);

	/** Component.Remove. The step is named after the component's class. */
	static void RemoveComponent(FEditor& Editor, int64 ComponentId);

	/**
	 * Begins a change that the user makes over several frames, such as dragging a number through many values: the
	 * commands given from now until EndChange are one step of the history, with this name.
	 */
	static void BeginChange(FEditor& Editor, std::string StepName);

	/** Ends the change that BeginChange began. Does nothing if none is under way. */
	static void EndChange(FEditor& Editor);

	/**
	 * Object.SetProperty: gives a property of an entity or component a value. During a change (BeginChange) it is
	 * part of that change, and a step by itself otherwise.
	 *
	 * @param Value The value, in the form the command takes it.
	 */
	static void SetProperty(FEditor& Editor, int64 ObjectId, const std::string& PropertyName, const FJsonValue& Value);

	/**
	 * Asset.SetProperty: gives a property of a material that is a file of its own a value, in memory until it is
	 * saved. During a change (BeginChange) it is part of that change, and a step by itself otherwise.
	 *
	 * @param Value The value, in the form the command takes it.
	 */
	static void SetAssetProperty(
		FEditor& Editor, const std::string& AssetPath, const std::string& PropertyName, const FJsonValue& Value);

	/**
	 * Object.SetProperty: puts an entity where a transform says, relative to its parent. During a change
	 * (BeginChange) it is part of that change, and a step by itself otherwise.
	 */
	static void SetEntityTransform(FEditor& Editor, int64 EntityId, const FTransform& Transform);
};
