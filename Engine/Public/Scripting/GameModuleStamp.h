#pragma once

#include "CoreMinimal.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/**
 * What the build of a game module writes down beside its library, in WhiteWolfGame.wwmodule: with what the module was
 * built, for which headers of the engine, and which classes it has, so that it can be told whether the module fits
 * before its library is loaded (D-136). The file is JSON:
 *
 *     {
 *       "Format": "WhiteWolfGameModule",
 *       "Version": 1,
 *       "CompilerId": "MSVC",
 *       "CompilerVersion": "19.44.35207.1",
 *       "Configuration": "Debug",
 *       "Sanitizers": "",
 *       "EngineInterface": "b395d85f46ed9361",
 *       "SourceDirectory": "C:/Games/Tower/Source",
 *       "Library": {"Size": 1382400, "WriteTimeSeconds": 1798015013},
 *       "Classes": ["WDoor", "WHinge"]
 *     }
 */
struct FGameModuleStamp
{
	/** The name of the stamp's file, which is beside the module's library. */
	static constexpr std::string_view FileName = "WhiteWolfGame.wwmodule";

	/** The version of the format, the only one that is read. */
	static constexpr int64 FormatVersion = 1;

	/** The compiler that built the module, as CMake identifies it, and its version. */
	std::string CompilerId;
	std::string CompilerVersion;

	/** The configuration that the module was built in, as "Debug". */
	std::string Configuration;

	/** The sanitizers that the module was built with, as the option WW_SANITIZERS lists them, or nothing for none. */
	std::string Sanitizers;

	/** The hash of the engine's public headers that the module fits: what is in WhiteWolfEngine.wwinterface. */
	std::string EngineInterface;

	/** The directory of the sources that the module was built from: UTF-8 text, as CMake writes a path. */
	std::string SourceDirectory;

	/** The size in bytes of the library that the stamp was written for. */
	uint64 LibrarySize = 0;

	/** When that library was written, as FFileStamp::GetWriteTimeSeconds says it. */
	int64 LibraryWriteTimeSeconds = 0;

	/** The names of the classes that the library registers when it is loaded, in no order that means anything. */
	std::vector<std::string> Classes;

	/**
	 * Reads a stamp from the text of its file. Keys that a stamp does not have are passed over.
	 *
	 * @param OutError Set to what is wrong if the text is no stamp, or is one of another version.
	 * @return The stamp, or nothing if the text is none.
	 */
	ENGINE_API static std::optional<FGameModuleStamp> Parse(std::string_view Text, std::string& OutError);

	/**
	 * Reads a stamp from its file, as Parse reads its text.
	 *
	 * @param OutError Set to what is wrong if there is no such file or it is no stamp, with the path of the file.
	 */
	ENGINE_API static std::optional<FGameModuleStamp> LoadFromFile(
		const std::filesystem::path& Path, std::string& OutError);

	/** Returns the text of a file that Parse reads this stamp from. */
	ENGINE_API std::string ToText() const;

	bool operator==(const FGameModuleStamp& Other) const = default;
};
