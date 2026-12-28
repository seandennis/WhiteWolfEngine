#pragma once

#include "CoreMinimal.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

/**
 * The headers of the engine that a script can include: the files below Engine/Public of the engine's sources (D-140).
 * A header is named as an #include names it, by its path from there with "/" between its names: "Core/Version.h".
 */
class FEngineHeaders
{
public:
	/**
	 * Returns where the header is that a path names.
	 *
	 * A path is refused, by the first of these rules that it breaks, unless it is relative, of names with "/" between
	 * them, none of them empty, "." or ".." or with a "\" or a ":" in it; ends in ".h", in small letters; is below
	 * Engine/Public once every link on the way is followed; and names a file that is there.
	 *
	 * @param EngineSourceDirectory The directory of the engine's sources, which has Engine/Public in it.
	 * @param Header UTF-8 text.
	 * @param OutError Receives the reason if the path is refused: words to put into a sentence, which name the path.
	 * @return The whole path of the header.
	 */
	static std::optional<std::filesystem::path> Resolve(
		const std::filesystem::path& EngineSourceDirectory, std::string_view Header, std::string& OutError);
};
