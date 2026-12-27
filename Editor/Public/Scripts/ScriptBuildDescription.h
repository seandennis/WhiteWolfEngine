#pragma once

#include "CoreMinimal.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

/**
 * What the editor has to know of the engine's own build to build the scripts of a project so that they fit the engine:
 * the CMake that made it, with its generator and its compiler. The engine's configure writes it into GameModule.json
 * beside the engine's library, one for each configuration (D-136). That file holds more, which the CMake project of a
 * game module reads for itself; it is given the file.
 */
struct FScriptBuildDescription
{
	/** The name of the file, which is beside the engine's library. */
	static constexpr std::string_view FileName = "GameModule.json";

	/** The version of the format, the only one that is read. */
	static constexpr int64 FormatVersion = 1;

	/** The file that this was read from, by its whole path. */
	std::filesystem::path File;

	/** The text of the file, from which the values below were read: whoever asks whether it has changed keeps it. */
	std::string Text;

	/** The program of CMake. */
	std::filesystem::path CMake;

	/** The generator, as "Visual Studio 17 2022", and its platform, toolset and instance, each empty if it has none. */
	std::string Generator;
	std::string GeneratorPlatform;
	std::string GeneratorToolset;
	std::string GeneratorInstance;

	/** The program that the generator's files are for, as Ninja. */
	std::filesystem::path MakeProgram;

	/** The compiler, and what CMake calls its kind, as "MSVC". */
	std::filesystem::path CxxCompiler;
	std::string CompilerId;

	/** The configuration that the engine was built in, as "Debug", which the scripts are built in too. */
	std::string Configuration;

	/** The directory of the engine's sources, which has the CMake project of a game module. */
	std::filesystem::path EngineSourceDirectory;

	/** Returns whether the generator is one of Visual Studio, which finds its compiler by its instance. */
	EDITOR_API bool UsesVisualStudio() const;

	/**
	 * Returns whether the directory of the engine's sources is there, which a build and Script.ReadEngineHeader read.
	 *
	 * @param OutError Set to a sentence that names the directory if it is not.
	 */
	EDITOR_API bool AreEngineSourcesThere(std::string& OutError) const;

	/** Returns the file of the build that this editor's engine is of, whether or not it is there. */
	EDITOR_API static std::filesystem::path GetEngineFile();

	/**
	 * Reads what the engine's build has written. Whether the programs and directories that it names are there is not
	 * asked.
	 *
	 * @param Path The file. It is kept by its whole path.
	 * @param OutError Set to what is wrong if there is no such file, or it is none of this format and version, or lacks
	 *		  a value, with the path of the file.
	 */
	EDITOR_API static std::optional<FScriptBuildDescription> LoadFromFile(
		const std::filesystem::path& Path, std::string& OutError);
};
