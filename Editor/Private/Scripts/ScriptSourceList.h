#pragma once

#include "CoreMinimal.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class FProject;

/**
 * The files of a project's scripts at one moment, by which the editor tells whether the scripts that are loaded are
 * still those of the Source directory (D-140). The editor takes the list as a build begins, and writes it beside the
 * module that the build made, in WhiteWolfGame.wwsources, with the library that it is the list of, so that it is there
 * when the project is opened again. The file is JSON:
 *
 *     {
 *       "Format": "WhiteWolfScriptSources",
 *       "Version": 1,
 *       "Library": {"Size": 1382400, "WriteTimeSeconds": 1798015013},
 *       "Files": [{"File": "Source/Mover.h", "Size": 1024, "WriteTimeSeconds": 1798015001}]
 *     }
 */
struct FScriptSourceList
{
	/** The name of the file, which is beside the module's library and its stamp. */
	static constexpr std::string_view FileName = "WhiteWolfGame.wwsources";

	/** The version of the format, the only one that is read. */
	static constexpr int64 FormatVersion = 1;

	/** One of the files. */
	struct FSource
	{
		/** The path from the project's directory, as "Source/Mover.cpp". */
		std::string File;

		/** The size in bytes. */
		int64 Size = 0;

		/** When the file was last written, as FFileStamp::GetWriteTimeSeconds says it. */
		int64 WriteTimeSeconds = 0;

		bool operator==(const FSource& Other) const = default;
	};

	/** The files, in the order of their paths, byte for byte. */
	std::vector<FSource> Files;

	/** Returns the scripts of a project as they are now. A file whose name no text can hold is left out. */
	static FScriptSourceList FindCurrent(const FProject& Project);

	/**
	 * Writes the list beside a module that was built, as that of the library that the module's stamp names. Writes
	 * nothing where there is no stamp that can be read, as nothing can be loaded from there then either.
	 *
	 * @param BuiltDirectory The directory with the module and its stamp.
	 * @param OutError Set to a sentence that names the file if the list could not be written.
	 * @return False if the list could not be written. What was there before is then there still.
	 */
	bool SaveTo(const std::filesystem::path& BuiltDirectory, std::string& OutError) const;

	/**
	 * Reads the list that is beside a module.
	 *
	 * @param BuiltDirectory The directory with the module and its stamp.
	 * @param OutError Set to a sentence that names the file if there is one that cannot be read or is no list; empty
	 *		  otherwise.
	 * @return The list, or nothing if there is none that can be read or it is of another library than the stamp's.
	 */
	static std::optional<FScriptSourceList> LoadFrom(
		const std::filesystem::path& BuiltDirectory, std::string& OutError);

	bool operator==(const FScriptSourceList& Other) const = default;
};
