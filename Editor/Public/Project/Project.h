#pragma once

#include "CoreMinimal.h"

#include "Json/JsonValue.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/**
 * A game project: a directory with a project file, in its "Content" directory the game's assets and scenes, and in its
 * "Source" directory the game's scripts, if it has any.
 *
 *     MyGame/
 *       MyGame.wwproject     the project file: the project's name and the plugins it enables
 *       Content/             what asset paths are relative to: models, pictures, scenes
 *       Source/              the scripts, .h and .cpp files in any folders, built into the game module (D-136)
 *       Intermediate/        what the editor makes from the project and can make again, which nobody has to keep
 *
 * The project file is JSON text, with the names of the plugins in the order of their names:
 *
 *     {"Format": "WhiteWolfProject", "Version": 2, "Name": "My Game", "Plugins": ["ChronoPhysics"]}
 *
 * A project file of version 1, which an older build wrote, has no plugins. A key that this build does not know is kept
 * and written again. The editor works on one project at a time; opening one makes its content directory the engine's
 * and its plugins the active ones (D-118).
 */
class FProject
{
public:
	/** The end of a project file's name. */
	static constexpr std::string_view FileExtension = ".wwproject";

	/** The name of the directory, inside the project's directory, that holds its content. */
	static constexpr std::string_view ContentDirectoryName = "Content";

	/** The name of the directory, inside the project's directory, that holds its scripts. */
	static constexpr std::string_view SourceDirectoryName = "Source";

	/** The name of the directory, inside the project's directory, that holds what is made from the project. */
	static constexpr std::string_view IntermediateDirectoryName = "Intermediate";

	/** The format version this build writes, and the newest one it reads. */
	static constexpr int32 FormatVersion = 2;

	/**
	 * Returns the directory that the editor suggests for a person's first project, to make the project's own
	 * directory in: one of the engine's in the documents of the person who is logged in
	 * (FUserDirectories::GetDocumentsDirectory). Nothing is created.
	 *
	 * @return The directory, whether or not it exists, or an empty path if the system does not say where a
	 * person's documents are.
	 */
	EDITOR_API static std::filesystem::path GetDefaultLocation();

	/**
	 * Creates a project: the directory, if it does not exist, the project file in it and the content directory. A
	 * new project enables no plugin.
	 *
	 * @param Directory Where the project is to be. It must not hold a project already.
	 * @param InName The project's name, which also names the project file: letters, digits, spaces, "-" and "_", and
	 * at least one that is not a space. Not a name that Windows takes for a device, such as CON, NUL, AUX or COM1
	 * (FFileHelper::FindWindowsDeviceName).
	 * @param OutError Receives the reason on failure.
	 */
	EDITOR_API static std::optional<FProject> Create(
		const std::filesystem::path& Directory, const std::string& InName, std::string& OutError);

	/**
	 * Opens a project. Whether the plugins it enables are in this build is not asked: a project names its plugins
	 * whether or not the build that opens it has them.
	 *
	 * @param Path The project file, or the project's directory if it holds exactly one project file.
	 * @param OutError Receives the reason on failure: there is no such project, its file is not a project file of a
	 * version this build reads, or the file, of version 2 or later, has no "Plugins" that lists names that plugins can
	 * have (as FPluginDescriptor::IsValidName has them), each once. A file of version 1 has no plugins: "Plugins" is
	 * not read from it. A key that this build does not know is kept, for Save to write again.
	 */
	EDITOR_API static std::optional<FProject> Open(const std::filesystem::path& Path, std::string& OutError);

	const std::string& GetName() const
	{
		return Name;
	}

	/** Returns the project file. */
	const std::filesystem::path& GetFile() const
	{
		return File;
	}

	/** Returns the directory the project file is in. */
	EDITOR_API std::filesystem::path GetDirectory() const;

	/** Returns the directory that asset paths of this project are relative to. */
	EDITOR_API std::filesystem::path GetContentDirectory() const;

	/** Returns the directory of the project's scripts, whether or not it is there: a new project has none. */
	EDITOR_API std::filesystem::path GetSourceDirectory() const;

	/**
	 * Returns the directory of what the editor makes from the project and can make again, as the build of its scripts,
	 * whether or not it is there. It is not to be put under source control.
	 */
	EDITOR_API std::filesystem::path GetIntermediateDirectory() const;

	/**
	 * Returns the names of the plugins that the project enables, in the order of their names, whatever the order of
	 * its file. Some of them may not be in the build that opened the project.
	 */
	const std::vector<std::string>& GetPlugins() const
	{
		return Plugins;
	}

	/**
	 * Sets the plugins that the project enables, which Save then writes. The file is not written.
	 *
	 * @param Names The names of the plugins, each a name that a plugin can have (FPluginDescriptor::IsValidName), and
	 * none twice; anything else is a fatal error. They are kept in the order of their names.
	 */
	EDITOR_API void SetPlugins(std::vector<std::string> Names);

	/**
	 * Writes the project file anew, in the format version that this build writes: the project's name, its plugins in
	 * the order of their names, and after them the keys of the file that this build does not know, as Open found them,
	 * so that what a person or a later build put into the file is kept. What a file of version 1 had under "Plugins" is
	 * not kept: the project's plugins are written in its place.
	 *
	 * @param OutError Receives the reason if the file cannot be written; it is then left as it was.
	 * @return True if the file was written.
	 */
	EDITOR_API bool Save(std::string& OutError) const;

private:
	FProject() = default;

	std::string Name;
	std::filesystem::path File;

	/** The plugins that the project enables, in the order of their names. */
	std::vector<std::string> Plugins;

	/** The keys of the project file that this build does not know, with their values, in the order of the file. */
	FJsonValue::FObject UnknownMembers;
};
