#pragma once

#include "CoreMinimal.h"

#include <filesystem>
#include <string_view>

/**
 * The rules that every path keeps by which a command names a file below a directory: a file of a project's scripts
 * (FScriptFiles) or a header of the engine (FEngineHeaders). Such a path is text with "/" between its names (D-140).
 */
class FScriptPaths
{
public:
	/**
	 * Returns whether a path is relative on every system and has no way up in it: whether none of its names is empty,
	 * "." or ".." or has a "\" or a ":" in it.
	 *
	 * @param Path UTF-8 text.
	 */
	static bool HasPlainNames(std::string_view Path);

	/** Returns whether a path is below a directory. Both are canonical, and so spelt alike as far as they agree. */
	static bool IsBelow(const std::filesystem::path& Path, const std::filesystem::path& Directory);
};
