#pragma once

#include "CoreMinimal.h"

#include <deque>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

class FEditor;
struct FUiRequests;

/**
 * The files that were dropped on the Content Browser and wait to be imported: one in each frame, so that dropping many
 * files, or a large model, holds the window up for one import at a time and the user sees how far it has got. The frame
 * after files were added imports none, so that the status bar says that they wait before the first holds the window up.
 *
 * Each import is Asset.Import (FUiCommands::ImportFile), which the editor logs if it fails, with the reason. Files that
 * were dropped for the content of one project are not imported into another's: when the project is no longer the one
 * they were dropped for, those that wait are given up with a warning.
 */
class FImportQueue
{
public:
	/** How far the files that were dropped have got: how many of them are done, imported or refused. */
	struct FProgress
	{
		int32 DoneCount = 0;
		int32 FileCount = 0;
	};

	/**
	 * Adds files that were dropped together, to be imported into a folder of the project's content, after those that
	 * wait already. Models come first, so that a picture that one of them uses is in the project when its own turn
	 * comes, and then the rest, each in the order of their paths. A folder is left out with a warning, as folders are
	 * not imported. Call it only while a project is open: without one it is a fatal error.
	 *
	 * @param Folder The folder, relative to the content directory; "" for its top.
	 */
	void Add(const FEditor& Editor, const std::vector<std::string>& Files, const std::string& Folder);

	/**
	 * Imports the next file that waits, if one does, unless files were added since it was last called. Call it before
	 * the user interface is laid out, in every frame but those in which the user acts on what the last frame showed,
	 * which an import would change before it is laid out. A glTF model (.gltf or .glb) that is imported brings the
	 * files that it keeps its data in along, and those of them that wait for the same folder are done with it. When
	 * the last that waits is done, the Content Browser is asked to select the one imported last where it shows it
	 * (FUiRequests::ImportedToSelect).
	 */
	void ImportNext(FEditor& Editor, FUiRequests& Requests);

	/** Returns how far the files that were dropped have got, or nothing while none waits. */
	std::optional<FProgress> GetProgress() const;

private:
	/** A file that waits, and the folder it goes into. */
	struct FImport
	{
		std::filesystem::path Source;
		std::string Folder;
	};

	/**
	 * Counts as done the files that wait to go where a model that was just imported has put them already: those that
	 * it keeps its data in, if it is a glTF model, and that wait for the same folder.
	 */
	void LeaveOutBroughtAlong(const FImport& Model);

	/** Forgets what waits and what is done. */
	void Clear();

	std::deque<FImport> Waiting;

	/** The content directory of the project that what waits was dropped for. */
	std::filesystem::path ContentDirectory;

	/** How many of the files that were dropped since none waited are done, and how many there are. */
	int32 DoneCount = 0;
	int32 FileCount = 0;

	/** True from when files are added until ImportNext is next called, which then imports none. */
	bool bWaitsToBeShown = false;

	/** The file, in the project, that was imported last since none waited; empty while none was. */
	std::string LastImported;
};
