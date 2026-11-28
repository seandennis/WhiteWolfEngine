#pragma once

#include "CoreMinimal.h"

#include "Assets/ContentIndex.h"
#include "Ui/UiAsset.h"

#include <cstddef>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

class FEditor;

/**
 * What the views of the Content Browser show of a project's content, shared by them: the content as it was last read
 * (FContentIndex), its folders by the folder that holds them, its files by their folder, and what the files of
 * several assets that a view opened hold.
 *
 * The content is read again when the editor says that it may have changed (FEditor::GetContentRevision), which it
 * does for another project and for every command that writes a file, and when it is asked to, as when the window
 * comes back from another program that may have changed the files. Never in every frame: a large project takes a
 * while to read.
 */
class FUiContent
{
public:
	/** What a file of several assets holds, as it was found when it was looked into. */
	struct FOpenedFile
	{
		std::string File;

		/** The file's assets, in the order of their paths. */
		std::vector<FUiAsset> Assets;

		/** Why the file could not be looked into; empty if it could. */
		std::string Error;
	};

	/**
	 * Reads the content again if the editor says that it may have changed since it was last read, or if bForce.
	 * Without a project there is no content to read, and what was read is forgotten.
	 */
	void Refresh(FEditor& Editor, bool bForce);

	/** Returns true if a project was open when the content was last read. */
	bool HasProject() const
	{
		return !ContentDirectory.empty();
	}

	/**
	 * Returns how many times the content has been read: what a view compares with the count it gathered its tiles at,
	 * to know that it has to gather them again.
	 */
	int64 GetReadCount() const
	{
		return ReadCount;
	}

	/** Returns the content directory that was read last; empty without a project. */
	const std::filesystem::path& GetContentDirectory() const
	{
		return ContentDirectory;
	}

	const FContentIndex& GetIndex() const
	{
		return Index;
	}

	/** Returns true if the content has a folder with this path, relative to the content directory. */
	bool HasFolder(const std::string& Folder) const;

	/** Returns the paths of the folders in a folder, "" for the top of the content, in the order of their paths. */
	const std::vector<std::string>& GetChildFolders(const std::string& Folder) const;

	/** Returns the files in a folder, "" for the top of the content, in the order of their paths. */
	std::vector<const FContentIndex::FFile*> GetFiles(const std::string& Folder) const;

	/**
	 * Returns what a file of several assets holds: a model, or a file that the engine has built in. It is looked into
	 * through Asset.Describe, which loads it, the first time it is asked for after the content was read. What is
	 * returned stays where it is until the content is read again.
	 */
	const FOpenedFile& OpenFile(FEditor& Editor, const std::string& File);

private:
	FContentIndex Index;

	/** The content directory that was read, and the editor's revision of the content then; -1 before the first. */
	std::filesystem::path ContentDirectory;
	int64 ReadRevision = -1;

	/** See GetReadCount. */
	int64 ReadCount = 0;

	/** The paths of the folders in each folder, and the places in Index's files of the files in each folder. */
	std::map<std::string, std::vector<std::string>, std::less<>> ChildFolders;
	std::map<std::string, std::vector<std::size_t>, std::less<>> FolderFiles;

	/** The files of several assets that have been looked into since the content was read, by their names. */
	std::map<std::string, FOpenedFile, std::less<>> OpenedFiles;
};
