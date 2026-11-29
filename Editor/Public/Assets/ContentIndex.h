#pragma once

#include "CoreMinimal.h"

#include "Assets/ContentKind.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/**
 * What a project's content directory holds, read in one walk: its folders, empty ones included, and its files that
 * are assets or scenes, each as a path relative to the directory with forward slashes, in the order of their bytes.
 * It is what Asset.List, Asset.ListFolders and Scene.List return, and what the Content Browser shows, so that none of
 * them can disagree with another about what a project holds.
 *
 * An asset file is listed under its asset path: a file whose path is no file of an asset path, as one in a folder
 * with a "#" in its name, is left out. A scene file is one whose name ends in exactly FSceneSerializer::FileExtension,
 * wherever it is. A link, to a folder or to a file, is neither listed nor followed, and neither is a junction of
 * Windows, which is a link to a folder of another kind: what it leads to is listed where it is, if that is in the
 * directory. A file or folder whose name no text can hold, with half of a surrogate pair in it on Windows or bytes
 * that are not UTF-8 elsewhere, is left out too, a folder with everything in it, and a warning of the log says where
 * it is: nothing could name it (D-099).
 */
class FContentIndex
{
public:
	/** A file of the content that is an asset or a scene. */
	struct FFile
	{
		/**
		 * Relative to the content directory, with forward slashes: an asset file's asset path, or what Scene.Open
		 * takes.
		 */
		std::string Path;

		EContentKind Kind = EContentKind::Model;

		/** The size in bytes and the time it was last written, as the walk found them: what tells a changed file. */
		uint64 Size = 0;
		std::filesystem::file_time_type WriteTime;
	};

	/**
	 * Reads what a content directory holds. The walk stops at the first folder that cannot be read: what was found
	 * until then is kept, and GetReadError says why it stopped. A directory that is not there gives an index with
	 * nothing in it and the reason.
	 */
	EDITOR_API static FContentIndex Read(const std::filesystem::path& ContentDirectory);

	/**
	 * Returns what kind of file a name is, going by its end in the way the asset manager and the scenes do: nothing
	 * for a file that is neither an asset nor a scene, such as the .bin file of a model.
	 */
	EDITOR_API static std::optional<EContentKind> FindKindOfFile(std::string_view File);

	/** Returns the folders, relative to the content directory with forward slashes, in the order of their bytes. */
	const std::vector<std::string>& GetFolders() const
	{
		return Folders;
	}

	/** Returns the asset files and the scene files, in the order of their paths. */
	const std::vector<FFile>& GetFiles() const
	{
		return Files;
	}

	/** Returns the paths of the asset files: every file but the scenes, in the order of their paths. */
	EDITOR_API std::vector<std::string> GetAssetFiles() const;

	/** Returns the paths of the scene files, in the order of their paths. */
	EDITOR_API std::vector<std::string> GetSceneFiles() const;

	/** Returns why the walk stopped before it was through the directory; empty if it was not cut short. */
	const std::string& GetReadError() const
	{
		return ReadError;
	}

private:
	std::vector<std::string> Folders;
	std::vector<FFile> Files;
	std::string ReadError;
};
