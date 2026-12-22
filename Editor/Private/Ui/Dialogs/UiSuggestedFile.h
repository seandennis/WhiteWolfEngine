#pragma once

#include "CoreMinimal.h"

#include <string>
#include <string_view>

class FEditor;

/**
 * What the windows that make a file in the project's content share for the name that their field opens with: the
 * folder that they suggest, as the project spells it, and whether a name is free.
 */
class FUiSuggestedFile
{
public:
	/**
	 * Returns a folder at the top of the project's content as the content directory spells it: where the file system
	 * does not tell capitals apart, a folder of the same name in other capitals is that folder, and a material or a
	 * prefab is loaded only under the name that its directory gives it. A folder of another name is never suggested,
	 * though it be a link to that one. The folder as it is given where the content has none of either spelling.
	 *
	 * @param Folder The name of the folder, as the window would spell it.
	 */
	static std::string FindFolder(const FEditor& Editor, std::string_view Folder);

	/**
	 * Returns true if a file can be made under a name: no file of the project has it, and no asset that is loaded has
	 * it or the same name in other capitals, as one that is in use although its file is gone.
	 *
	 * @param File The file, relative to the content directory: the file of an asset path.
	 */
	static bool IsFree(const FEditor& Editor, const std::string& File);
};
