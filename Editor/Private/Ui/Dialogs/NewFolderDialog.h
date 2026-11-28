#pragma once

#include "CoreMinimal.h"

#include <string>

class FEditor;
struct FUiFrame;

/**
 * The window in which a folder of the project's content is made: a field for its path, which opens with a name that is
 * free in the folder that it was asked for in, and Create and Cancel. It has to be answered before anything else is
 * done.
 *
 * Making it makes the folders above it that are not there too (Asset.CreateFolder). The window then closes, and the
 * Content Browser goes to the folder and selects it (FUiRequests::ContentToSelect). If it cannot be made, the window
 * stays and says why.
 */
class FNewFolderDialog
{
public:
	/**
	 * Has the window open when it is next laid out, with a name in its field that no file or folder of the project
	 * has: "NewFolder", or "NewFolder2" and on where that is taken.
	 *
	 * @param Parent The folder to suggest the new one in, relative to the content directory; "" for its top.
	 */
	void Open(const FEditor& Editor, const std::string& Parent);

	/** Lays the window out if it is open, and makes the folder if the user asks for it. */
	void Draw(FUiFrame& Frame);

private:
	/** True from Open until the window has been laid out. */
	bool bWantsToOpen = false;

	/** True until the field has been given the keyboard, which takes a frame after the window has opened. */
	bool bFocusField = false;

	/** What is in the field. */
	std::string PathText;

	/** Why the last attempt to make the folder failed; empty if none has. */
	std::string Error;
};
