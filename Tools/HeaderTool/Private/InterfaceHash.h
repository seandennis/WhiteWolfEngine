#pragma once

#include "Core/CoreTypes.h"

#include <filesystem>
#include <span>
#include <string>
#include <string_view>

/**
 * A number for the headers of a module that others include, which says whether code that was compiled with them can
 * run with a module that was built from those that there are now. It is a 64-bit FNV-1a hash of every header (*.h)
 * below the directories given: of the place of its directory among them, of its path below that directory and of its
 * bytes.
 */
class FInterfaceHash
{
public:
	/**
	 * Works the hash out.
	 *
	 * Another byte in a header, a header that is added, taken away, renamed or moved, also from one of the directories
	 * to another, and the directories in another order give another hash, but for the chance that two are the same.
	 * Where the directories themselves are does not matter, nor does the order in which the file system lists the
	 * headers.
	 *
	 * @param Roots The directories to search for headers, with their subdirectories.
	 * @param OutHash Receives the hash as 16 digits, 0 to 9 and a to f.
	 * @param OutError Receives the reason on failure.
	 * @return False if a directory or a header cannot be read, or a header has a name that is not text.
	 */
	static bool Compute(std::span<const std::filesystem::path> Roots, std::string& OutHash, std::string& OutError);

private:
	/** Takes a text into the hash, its size before its bytes, so that two texts are not one text of both. */
	void AddText(std::string_view Text);

	void AddByte(uint8 Byte);

	/** The hash of what was added so far, which is FNV-1a's offset basis while nothing was. */
	uint64 Hash = 0xCBF29CE484222325;
};
