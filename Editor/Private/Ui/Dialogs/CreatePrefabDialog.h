#pragma once

#include "CoreMinimal.h"

#include <string>

class FEditor;
struct FUiFrame;

/**
 * The window in which a prefab is made of an entity with everything below it (D-135): a field for its file in the
 * project's content, which opens with a name that is free, a box that says whether a file that is there is written
 * over, which is unticked whenever the window opens, and Create and Cancel. It has to be answered before anything else
 * is done.
 *
 * The field opens with "Prefabs/<the entity's name>.wwprefab", in the folder of prefabs as the project spells it, where
 * the name has none of the characters that Windows keeps out of the names of files (< > : " / \ | ? *) and no control
 * character, and such a path passes the checks that Asset.CreatePrefab makes of a path, and otherwise with
 * "Prefabs/NewPrefab.wwprefab"; a number from 2 on is put after the name until no file of the project and no asset
 * that is loaded has the path. A name without the ending of prefab files is given it. Create gives Asset.CreatePrefab,
 * with Overwrite only while the box is ticked; the window then closes, and the Content Browser goes to the prefab and
 * selects it (FUiRequests::ContentToSelect). If it cannot be made, the window stays and says why.
 */
class FCreatePrefabDialog
{
public:
	/**
	 * Has the window open when it is next laid out, for an entity, with a name in its field that is free and the box
	 * unticked.
	 *
	 * @param EntityId The entity that the prefab is made of.
	 */
	void Open(const FEditor& Editor, int64 EntityId);

	/** Lays the window out if it is open, and makes the prefab if the user asks for it. */
	void Draw(FUiFrame& Frame);

private:
	/** True from Open until the window has been laid out. */
	bool bWantsToOpen = false;

	/** True until the field has been given the keyboard, which takes a frame after the window has opened. */
	bool bFocusField = false;

	/** The entity that the prefab is made of. */
	int64 RootEntityId = 0;

	/** What is in the field. */
	std::string PathText;

	/** True while the box is ticked: a file that is there is written over. */
	bool bReplaceFile = false;

	/** Why the last attempt to make the prefab failed; empty if none has. */
	std::string Error;
};
