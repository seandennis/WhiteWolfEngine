#pragma once

#include "CoreMinimal.h"

/** What a part of the user interface does about keys that are shortcuts of the menu bar everywhere else. */
class FUiKeys
{
public:
	/**
	 * Keeps the keys that act on the entities of the scene, Delete, F2, Ctrl+D, Ctrl+C and Ctrl+V, for the window that
	 * is being laid out, while the keyboard is in it or in a part of it, which it is once the user has clicked into
	 * it: there they do nothing, rather than deleting, renaming, copying or pasting entities that the user does not
	 * look at. A text field that is typed into still has the keys that it has a meaning for. Call it in every frame in
	 * which the window is laid out, as every shortcut is asked for in every frame.
	 */
	static void KeepSceneKeys();
};
