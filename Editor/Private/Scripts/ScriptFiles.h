#pragma once

#include "CoreMinimal.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class FProject;

/**
 * The files of a project's scripts (D-136, D-140): which there are, and where the file is that a path names. A path of
 * a script's file is text, relative to the project's directory and with "/" between its names, as "Source/Mover.cpp",
 * which is also how the errors of a build name it (FBuildDiagnostic).
 */
class FScriptFiles
{
public:
	/**
	 * Returns the files that a project's game module is built from: the files below its Source directory, in any
	 * folder, whose name ends in ".h" or ".cpp" in any capitals.
	 *
	 * @return The files as paths from the project's directory, in the order in which the file system gives them. Empty
	 * where there is none, or no Source directory.
	 */
	static std::vector<std::filesystem::path> Find(const FProject& Project);

	/**
	 * Returns where the file of a script is, or would be, that a path names. It need not be there.
	 *
	 * A path is refused, by the first of these rules that it breaks, unless it is relative, of names with "/" between
	 * them, none of them empty, "." or ".." or with a "\" or a ":" in it; begins with "Source/", spelt so; ends in ".h"
	 * or ".cpp", in small letters; would make no file or folder under a name that Windows takes for a device
	 * (FFileHelper::IsFreeOfDeviceNames); is below the project's Source directory once every link on the way is
	 * followed; goes through no file where a folder would be; and names no folder.
	 *
	 * @param File UTF-8 text.
	 * @param OutError Receives the reason if the path is refused: words to put into a sentence, which name the path.
	 * @return The whole path of the file.
	 */
	static std::optional<std::filesystem::path> Resolve(
		const FProject& Project, std::string_view File, std::string& OutError);
};
