#pragma once

#include "CoreMinimal.h"

#include "Core/Version.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/**
 * What a plugin's descriptor says of it: a file <Name>.wwplugin of JSON text, which the build writes, with the names of
 * the plugin's classes added, into the directory Plugins beside the binaries, and which tells the engine which plugins
 * there are before any of them is loaded.
 *
 *     {
 *         "Format": "WhiteWolfPlugin",
 *         "Version": 1,
 *         "Name": "ChronoPhysics",
 *         "PluginVersion": "1.0.0",
 *         "Description": "Rigid body physics, on Project Chrono.",
 *         "Dependencies": [],
 *         "Classes": ["WChronoPhysicsBackend"]
 *     }
 *
 * "Version" is the version of the format, and "PluginVersion" that of the plugin. "Description" may be left out.
 * "Dependencies" names the plugins whose classes the plugin builds on, which are loaded and active whenever it is.
 * "Classes" names the classes that the plugin's library registers. The build adds it, and the descriptor in the
 * plugin's own directory has none; it may be left out (D-214). A key that this build does not know is warned about and
 * ignored, and a format version newer than this build reads is refused (D-116).
 */
struct FPluginDescriptor
{
	/** The format version that this build reads. */
	static constexpr int64 FormatVersion = 1;

	/** The extension of a descriptor's file. */
	static constexpr std::string_view FileExtension = ".wwplugin";

	/**
	 * The plugin's name, as IsValidName has it. It is the name of the plugin's library, of its descriptor's file and
	 * of its target in the build, so no two plugins have the same one.
	 */
	std::string Name;

	/** The version of the plugin. */
	FVersion Version;

	/** What the plugin adds, in a sentence for a person; may be empty. */
	std::string Description;

	/** The names of the plugins that this one needs, each once, in the order the descriptor gives them. */
	std::vector<std::string> Dependencies;

	/**
	 * The names of the classes that the plugin's library registers, each once, as the build wrote them; empty for a
	 * descriptor that names none, as one written by hand, of whose classes nothing is known before the library is
	 * loaded.
	 */
	std::vector<std::string> Classes;

	/**
	 * Returns true if a plugin may be called this: ASCII letters and digits, beginning with a letter, but not with
	 * WhiteWolf in any capitals, which the names of the engine's own libraries begin with, and not a name that Windows
	 * takes for a device (FFileHelper::FindWindowsDeviceName), under which it keeps no file.
	 */
	ENGINE_API static bool IsValidName(std::string_view Candidate);

	/**
	 * Reads a descriptor from its text.
	 *
	 * @param Text The JSON text of the descriptor.
	 * @param OutError Set to what is wrong if the text is not a descriptor that this build can read: not JSON, of
	 *		  another format or a newer version of this one, without a name, a version of the plugin or a list of
	 *		  dependencies, or with one of them, or a list of classes, that is not valid.
	 * @param OutWarnings Receives a sentence for each key that is not known, which was ignored, if the descriptor is
	 *		  read.
	 * @return The descriptor, or nothing if it cannot be read.
	 */
	ENGINE_API static std::optional<FPluginDescriptor> Parse(
		std::string_view Text, std::string& OutError, std::vector<std::string>& OutWarnings);

	/**
	 * Reads a descriptor from its file, which must be called after the plugin it describes, letter for letter.
	 *
	 * @param Path The descriptor's file.
	 * @param OutError Set to what is wrong, in a sentence that names the file, if the file cannot be read, is not a
	 *		  descriptor that this build can read, or is not called after its plugin.
	 * @param OutWarnings Receives a sentence for each key that is not known, which was ignored, if the descriptor is
	 *		  read.
	 * @return The descriptor, or nothing if it cannot be read.
	 */
	ENGINE_API static std::optional<FPluginDescriptor> LoadFromFile(
		const std::filesystem::path& Path, std::string& OutError, std::vector<std::string>& OutWarnings);
};
