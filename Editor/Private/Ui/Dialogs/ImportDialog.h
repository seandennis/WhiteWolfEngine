#pragma once

#include "CoreMinimal.h"

#include <string>

struct FUiFrame;

/**
 * The window in which a file is imported into the project: a field for the file, anywhere on this machine, a field
 * for the folder of the project's content to put it in, which opens with the folder that it was asked for in, and
 * Import and Cancel. It has to be answered before anything else is done.
 *
 * Importing copies the file into the folder, with the files that a .gltf model keeps its data in, and makes the folder
 * if it is not there (Asset.Import). The window then closes, and the Content Browser goes to the file and selects it
 * (FUiRequests::ContentToSelect). If the file cannot be imported, the window stays and says why.
 */
class FImportDialog
{
public:
	/**
	 * Has the window open when it is next laid out, with nothing in the field for the file.
	 *
	 * @param Folder The folder of the content to suggest, relative to it; "" for its top.
	 */
	void Open(const std::string& Folder);

	/** Lays the window out if it is open, and imports the file if the user asks for it. */
	void Draw(FUiFrame& Frame);

private:
	/** True from Open until the window has been laid out. */
	bool bWantsToOpen = false;

	/** True until the field for the file has been given the keyboard, which takes a frame after the window opened. */
	bool bFocusField = false;

	/** What is in the field for the file. */
	std::string SourceText;

	/** What is in the field for the folder. */
	std::string FolderText;

	/** Why the last attempt to import the file failed; empty if none has. */
	std::string Error;
};
