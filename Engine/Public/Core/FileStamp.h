#pragma once

#include "CoreMinimal.h"

#include <filesystem>

/**
 * The size of a file and the time it was last written: what tells one state of a file from another without reading
 * the file. Two stamps of one file that are equal are taken to be of the same content. A file that is written anew
 * with the same size, within what the file system's clock tells apart, is not told from what it was.
 */
struct FFileStamp
{
	/** The size of the file in bytes. */
	uint64 Size = 0;

	/** The time the file was last written. */
	std::filesystem::file_time_type WriteTime{};

	/**
	 * Returns the stamp of a file as it is now. An empty stamp, of no bytes and no time, for a file that is not there
	 * and for one that the file system would not tell the size or the time of.
	 */
	ENGINE_API static FFileStamp Read(const std::filesystem::path& File);

	/**
	 * Returns the time the file was last written in whole seconds since the beginning of 1970 in UTC, without leap
	 * seconds: what the time of a file is as text, whichever clock the system's file times are of.
	 */
	ENGINE_API int64 GetWriteTimeSeconds() const;

	bool operator==(const FFileStamp& Other) const = default;
};
