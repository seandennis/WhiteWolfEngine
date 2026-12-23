#pragma once

#include "CoreMinimal.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

class FJsonValue;
class WEntity;
class WPrefab;
class WScene;
struct FTransform;

/**
 * Saves scenes as JSON and loads them again.
 *
 * A scene file is readable text that compares cleanly between versions:
 *
 *     {
 *       "Format": "WhiteWolfScene",
 *       "Version": 2,
 *       "NextId": 4,
 *       "WorldOrigin": [0, 0, 0],
 *       "Properties": { "Name": "Level 1", "OriginRebaseDistance": 0.0 },
 *       "Entities": [
 *         {
 *           "Id": 1,
 *           "Properties": { "Name": "Player", "RelativeTransform": { "Location": [0.0, 0.0, 0.0], ... } },
 *           "Components": [
 *             { "Id": 2, "Class": "WHealthComponent", "Properties": { "Health": 100 } }
 *           ]
 *         },
 *         { "Id": 3, "Parent": 1, "Properties": { "Name": "Camera", ... }, "Components": [] }
 *       ]
 *     }
 *
 * "WorldOrigin" is the sector of the world that the places of the scene are measured from (WScene::GetWorldOrigin,
 * D-130), three whole numbers in the range of int64. Version 2 always writes it, and a file of version 2 without it,
 * or with one that is not three such numbers, is refused. A file of version 1, which has none, is read with the
 * sector at the origin of the world.
 *
 * "Properties" holds every WPROPERTY() of the object that is not Transient, written by reflection, so a new component
 * type is saved and loaded without any code of its own. A new property, as the scene's distance to rebase its world
 * origin at (D-131), is written without a new version, and a file without it reads its default, without a warning.
 * Entities appear parents before children, and siblings in order. A reference to an entity or component of the same
 * scene is written as that object's "Id", and a reference to an asset of the content directory as its asset path, for
 * example "Models/Crate.glb#Materials/0" (FAssetPath); loading the scene loads the assets it refers to. A reference
 * to anything else cannot be saved and is written as null, with a warning in the log.
 *
 * A component of a class of a plugin also names the plugin, after its class (D-117):
 *
 *     { "Id": 5, "Class": "WWheelComponent", "Plugin": "ChronoVehicle", "Properties": { "Radius": 0.4 } }
 *
 * Loading separates what makes a file unusable from what does not. A file whose structure is wrong (not a scene,
 * a newer format version, a duplicate or missing "Id", a parent that does not exist or is its own descendant) is
 * refused as a whole. A problem with a single value (an unknown property, a value of the wrong type, a reference
 * to an object that is not there) is reported as a warning, and that property keeps its default; a "Plugin" that is
 * not the name of a plugin is reported too, and done without. A class is found by its name alone, whatever plugin
 * the file names for it. A component whose class is not available is kept as a WMissingComponent, with the plugin
 * that the file names, so that its data survives the next save; the warning says whether that plugin is not in this
 * build, is not enabled, or is enabled and has no such class, or, where the file names no plugin, that the class may
 * be one of the scripts, which are not loaded, or, while a game module is loaded, that it is no class of the engine,
 * of an enabled plugin or of the scripts.
 *
 * Some of a scene's entities are written as a document of entities, to be put into a scene again, the same one or
 * another, which is what copying and pasting them is (SaveEntitiesToJson, LoadEntitiesFromJson):
 *
 *     {
 *       "Format": "WhiteWolfEntities",
 *       "Version": 2,
 *       "WorldOrigin": [0, 0, 0],
 *       "Entities": [
 *         {
 *           "Id": 3,
 *           "Parent": 1,
 *           "WorldTransform": { "Location": [0.0, 1.5, 0.0], ... },
 *           "Properties": { "Name": "Camera", ... },
 *           "Components": []
 *         }
 *       ]
 *     }
 *
 * Its entities are written exactly as a scene file has them, with the identifiers that they have in their scene. An
 * entity whose parent is not written with it also says where it is in the world ("WorldTransform"), for a scene
 * that has no such parent. "WorldOrigin" is the sector of the world that the scene they were written from was
 * measured from (D-130), which version 2 always writes: where they are put into a scene measured from another sector,
 * their places of the world are moved by the shift between the two, so that they are where they were. A document
 * without it, as one of version 1 or one written by hand, is taken to be in the places of the scene that it is loaded
 * into, whatever sector that scene is measured from, and nothing of it is moved.
 *
 * An entity with everything below it is written as a prefab, a tree of entities that is put into scenes again as
 * often as it is wanted (SavePrefabToJson, WPrefab, D-135):
 *
 *     {
 *       "Format": "WhiteWolfPrefab",
 *       "Version": 2,
 *       "Entities": [
 *         {
 *           "Id": 1,
 *           "Properties": { "Name": "Crate", "RelativeTransform": { "Location": [0.0, 0.0, 0.0], ... } },
 *           "Components": [ { "Id": 2, "Class": "WHealthComponent", "Properties": { "Health": 100 } } ]
 *         },
 *         { "Id": 3, "Parent": 1, "Properties": { "Name": "Lid", ... }, "Components": [] }
 *       ]
 *     }
 *
 * Its entities are written as a scene file has them, with three differences: a prefab has no place in a world, so
 * its root, the one entity without a "Parent", is written at location zero with the rotation and the scale that it
 * has in the world, and nothing has a "WorldTransform" or the document a "WorldOrigin"; its identifiers are numbered
 * from 1 in the order of the document, each entity and then each of its components, so that the same tree written
 * from any scene is the same text; and a reference to an entity or component outside the tree is written as null.
 * The version of a prefab is the version of scene files, from 2 on.
 */
class FSceneSerializer
{
public:
	/**
	 * The format version of scene files that this build writes, and the newest one it reads. Version 2 added the world
	 * origin; version 1 is still read.
	 */
	static constexpr int32 FormatVersion = 2;

	/**
	 * The format version of documents of entities that this build writes, and the newest one it reads. Version 2 added
	 * the world origin; version 1 is still read.
	 */
	static constexpr int32 EntitiesFormatVersion = 2;

	/**
	 * The end of the name that a scene file is given, as in "Scenes/Level1.wwscene": how scene files are told from
	 * the other files of a content directory. A file of any name can be saved to and loaded.
	 */
	static constexpr std::string_view FileExtension = ".wwscene";

	/**
	 * The end of the name that a prefab file is given, as in "Prefabs/Crate.wwprefab": a file that holds the document
	 * of one prefab, which the asset manager loads as a WPrefab (D-135).
	 */
	static constexpr std::string_view PrefabFileExtension = ".wwprefab";

	/** Returns true if the name of a file ends in PrefabFileExtension, in any case of letters. */
	ENGINE_API static bool IsPrefabFile(const std::filesystem::path& Path);

	/** Returns the scene as a JSON document. */
	ENGINE_API static FJsonValue SaveToJson(const WScene& Scene);

	/** Returns the scene as the text of a scene file: formatted JSON that ends with a newline. */
	ENGINE_API static std::string SaveToText(const WScene& Scene);

	/**
	 * Writes the scene to a file, replacing an existing file in one step.
	 *
	 * @param OutError Receives the reason on failure.
	 * @return True if the file was written.
	 */
	ENGINE_API static bool SaveToFile(const WScene& Scene, const std::filesystem::path& Path, std::string& OutError);

	/**
	 * Creates a scene from a JSON document.
	 *
	 * The new scene is not referenced by anything: hold it in a reflected TObjectPtr or add it to the root set
	 * before the next garbage collection. Components are told that they are attached (OnAttached) only after
	 * every property of the scene has been loaded.
	 *
	 * @param OutError Receives the reason if the document cannot be loaded.
	 * @param OutWarnings If not null, receives one message for each problem that did not stop the load. The same
	 * messages are written to the log.
	 * @return The scene, or null if the document cannot be loaded; nothing is left behind in that case.
	 */
	ENGINE_API static WScene* LoadFromJson(
		const FJsonValue& Json, std::string& OutError, std::vector<std::string>* OutWarnings = nullptr);

	/** Creates a scene from the text of a scene file. See LoadFromJson. */
	ENGINE_API static WScene* LoadFromText(
		std::string_view Text, std::string& OutError, std::vector<std::string>* OutWarnings = nullptr);

	/** Creates a scene from a scene file. See LoadFromJson. */
	ENGINE_API static WScene* LoadFromFile(
		const std::filesystem::path& Path, std::string& OutError, std::vector<std::string>* OutWarnings = nullptr);

	/**
	 * Creates a copy of an entity in the entity's scene, with copies of its components and of all its descendants
	 * with theirs. What is copied is what is saved with a scene: every WPROPERTY() that is not Transient, by
	 * reflection, so a component type needs no code of its own to be copied.
	 *
	 * The copy has the name and the transform of the original and becomes the last child of the original's parent.
	 * Every copy gets an identifier of its own. Where a copy refers to an entity or component that was copied with
	 * it, it refers to that one's copy; a reference to anything else, such as an entity outside the copied tree or
	 * an asset, is to the same object as in the original. Components are told that they are attached (OnAttached)
	 * only after every property of every copy has been set. A value that a scene file could not hold, as a quaternion
	 * without a length that code gave a property, is not copied: the copy keeps the value of a new object there, with
	 * a warning in the log.
	 *
	 * @return The copy of Source, or null, with a warning in the log, if Source has been destroyed.
	 */
	ENGINE_API static WEntity* DuplicateEntity(const WEntity& Source);

	/**
	 * Returns entities of a scene as a document of entities: each of the given entities with everything below it,
	 * in the order of the scene, parents before children, whatever the order they were given in. An entity that is
	 * given and also below another that is given is written once, where it is.
	 *
	 * A reference to an entity or component of the scene is written as its identifier, whether or not that one is
	 * written too, and a reference to an asset as its asset path, as in a scene file.
	 *
	 * @param EntityIds The identifiers of the entities to write. One that no entity of the scene has is left out, with
	 * a warning in the log.
	 */
	ENGINE_API static FJsonValue SaveEntitiesToJson(const WScene& Scene, const std::vector<int64>& EntityIds);

	/**
	 * Creates the entities of a document of entities in a scene, with their components: copies, each with a new
	 * identifier of the scene. Their properties are read as those of a scene file are, and a component whose class is
	 * not available is kept as a WMissingComponent, with the data and the plugin that the document has for it as they
	 * are. Components are told that they are attached (OnAttached) only after every property of every copy has been
	 * set.
	 *
	 * A reference to an entity or component of the document becomes one to its copy. The document can also refer to
	 * what it does not hold: an entity whose parent was not written with it names that parent, and a property may
	 * name any entity or component of the scene that the document was written from. Such an identifier is used only
	 * if it is below SharedIdLimit and the scene has an object with it. Otherwise the property is left empty, with a
	 * warning, and the entity is put at the root of the scene, where its "WorldTransform" says it was in the world.
	 * An entity that finds its parent becomes that parent's last child, with the relative transform it had.
	 *
	 * The places of the world that the document has, the "WorldTransform" of an entity that does not find its parent
	 * and the relative transform of an entity that names no parent, are measured from the document's "WorldOrigin":
	 * in a scene measured from another sector, the shift between the two (FWorldSector::FindShift) is added to them.
	 * Those of a document that has no "WorldOrigin" are taken as they are.
	 *
	 * @param Json The document, which is checked as a whole before anything is created: one whose structure is wrong
	 * (not a document of entities, a newer format version, a "WorldOrigin" that cannot be read, a duplicate or missing
	 * "Id", an entity that is its own ancestor), or whose sector FindShift gives no shift from to the scene's, is
	 * refused, and the scene is left exactly as it was.
	 * @param Scene The scene to create the entities in.
	 * @param SharedIdLimit The identifiers below it are taken to name in Scene what they named where the document
	 * was written, as they do in the scene that the document was written from for as long as none of them has been
	 * given out again. Give 0 for a document from anywhere else: nothing outside it is then referred to.
	 * @param OutEntities Receives the copies of the entities whose parent is not in the document, in the order of
	 * the document. Everything else that was created is below them.
	 * @param OutError Receives the reason if the document cannot be loaded.
	 * @param OutWarnings If not null, receives one message for each problem that did not stop the load. The same
	 * messages are written to the log. A message about a value names the copy that is now without it, by the
	 * identifier of the copy. A message about the document's own text, a key that it does not know or a place in the
	 * world that cannot be read, names the entity or component by the identifier that the document has for it, and
	 * says "of the document".
	 * @return True if the entities were created.
	 */
	ENGINE_API static bool LoadEntitiesFromJson(const FJsonValue& Json,
		WScene& Scene,
		int64 SharedIdLimit,
		std::vector<WEntity*>& OutEntities,
		std::string& OutError,
		std::vector<std::string>* OutWarnings = nullptr);

	/**
	 * Returns true if a JSON document says that it is a document of entities: an object whose "Format" is that of
	 * one. Whether it can be loaded is found out by loading it.
	 */
	ENGINE_API static bool IsEntitiesDocument(const FJsonValue& Json);

	/**
	 * Writes an entity with everything below it, in the order of its scene, as the document of a prefab: the root at
	 * location zero with the rotation and the scale that it has in the world, the identifiers numbered from 1 in the
	 * order of the document, and a reference to an asset as its asset path, as in a scene file. A reference to an
	 * entity or component outside the tree, and one to an asset without a path, is written as null, with a warning.
	 *
	 * @param Root The entity that becomes the prefab's root.
	 * @param OutJson Receives the document. It is not written where the tree is refused.
	 * @param OutError Receives the reason where the tree cannot be written: Root has been destroyed, or the tree holds
	 * a component whose class is not available (a WMissingComponent), whose data may name objects by identifiers that
	 * the prefab does not keep.
	 * @param OutWarnings If not null, receives one message for each reference that was written as null. The same
	 * messages are written to the log.
	 * @return True if the document was written.
	 */
	ENGINE_API static bool SavePrefabToJson(const WEntity& Root,
		FJsonValue& OutJson,
		std::string& OutError,
		std::vector<std::string>* OutWarnings = nullptr);

	/**
	 * Puts a copy of a prefab's tree into a scene: entities and components made as LoadEntitiesFromJson makes them
	 * with a SharedIdLimit of 0, each with a new identifier of the scene, references inside the tree to the copies and
	 * one that names what the prefab does not hold left empty, with a warning, and a component whose class is not
	 * available kept as a WMissingComponent with its data. The copy remembers nothing of its prefab.
	 *
	 * The root is put below Parent, or at the root of the scene, with the relative transform
	 * FTransform::Combine(Transform, the saved root's), which it has before any component hears that it is attached
	 * (OnAttached). It is in the places of the scene, whatever sector the scene is measured from: a prefab has no
	 * world origin, and nothing is moved for one. In a game, the components begin play at the start of the next frame.
	 *
	 * The assets that the prefab holds (WPrefab::GetDependencies) are loaded already, so a spawn reads no file for
	 * them. What its document names and it does not hold, a path that could not be loaded when it was given the
	 * document, a weak reference to an asset, and what a component names whose class was not found then, is asked of
	 * the asset manager at each spawn, and a path that still cannot be loaded is warned of at each.
	 *
	 * @param Transform Where the root goes below Parent. Its rotation is taken as it is: one that code makes is the
	 * code's to keep at unit length.
	 * @param OutError Receives the reason where nothing is made, which is logged nowhere: the prefab has no document,
	 * the scene has been destroyed, Parent has been destroyed or is of another scene, or a component of Transform is
	 * not a finite number.
	 * @param OutWarnings If not null, receives one message for each problem of what was made, as a reference that is
	 * left empty or a class that is not available. The same messages are written to the log. What the prefab warned of
	 * in its document when it was given it, as a key that it does not know, is not warned of again.
	 * @return The root of the copy, or null, with the scene as it was, where nothing is made.
	 */
	ENGINE_API static WEntity* SpawnPrefab(const WPrefab& Prefab,
		WScene& Scene,
		const FTransform& Transform,
		WEntity* Parent,
		std::string& OutError,
		std::vector<std::string>* OutWarnings = nullptr);

private:
	friend class WPrefab;

	class FDuplicator;
	class FLoader;
	class FSaver;

	/**
	 * Checks the document of a prefab as a whole, and gives the asset paths that its saved properties name: every
	 * string inside the value of a property that can hold strong references to objects, of each entity and of each
	 * component whose class is found. Creates no objects and loads nothing. For WPrefab.
	 *
	 * @param OutAssetPaths Receives the asset paths, each once, in the order of the document. Not written where the
	 * document is refused.
	 * @param OutWarnings If not null, receives one message for each problem of the document's text that does not
	 * refuse it, as a key that it does not know. The same messages are written to the log.
	 * @return True if the document can be a prefab's.
	 */
	static bool ReadPrefabDocument(const FJsonValue& Json,
		std::vector<std::string>& OutAssetPaths,
		std::string& OutError,
		std::vector<std::string>* OutWarnings);
};
