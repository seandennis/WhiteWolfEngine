#pragma once

#include "CoreMinimal.h"

#include "Assets/ContentIndex.h"
#include "Core/FileStamp.h"
#include "Object/WeakObjectPtr.h"
#include "Ui/UiAsset.h"

#include <cstddef>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

class FEditor;
class WAssetPackage;

/**
 * What the views of the Content Browser show of a project's content, shared by them: the content as it was last read
 * (FContentIndex), its folders by the folder that holds them, its files by their folder, and what the files of
 * several assets that a view opened hold.
 *
 * The content is read again when the editor says that it may have changed (FEditor::GetContentRevision), which it
 * does for another project and for every command that writes the project file or a file of its content, and when it is
 * asked to, as when the window comes back from another program that may have changed the files. Never in every frame: a
 * large project takes a while to read.
 *
 * The package of a file is held in the root set while something asks for it and the package is loaded (HoldPackage):
 * a view asks for the file of several assets that it shows opened, whose assets have their pictures drawn one after
 * another and would have the file read again for each if it were let go, and the tab of an asset asks for the file of
 * its asset (FAssetEditors), which would be read again whenever the asset is collected. A file is held as it is: once
 * another program has written it, the package that was read before is let go of, and the file is looked into again
 * when that package is gone, or when it is opened again after nothing showed it. Nothing else of the content is held,
 * and no asset by itself.
 */
class FUiContent
{
public:
	FUiContent() = default;

	/** Lets go of the packages that it holds. */
	~FUiContent();

	FUiContent(const FUiContent&) = delete;
	FUiContent& operator=(const FUiContent&) = delete;

	/**
	 * Lets go of the packages that nothing asked to hold in the frame that ended, and forgets what was looked into of a
	 * file that another program wrote since, once the package that was read before is gone or nothing shows the file.
	 * Call it at the start of every frame.
	 */
	void BeginFrame();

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
	 * Returns how many times the content has been read, or what was looked into of a file that a view opened was
	 * forgotten because another program wrote the file (BeginFrame): what a view compares with the count it gathered
	 * its tiles at, to know that it has to gather them again.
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

	/** Returns the file of the content with this path, relative to the content directory; null if it has none. */
	const FContentIndex::FFile* FindFile(std::string_view Path) const;

	/**
	 * Holds the package of a file in the root set for this frame and the next, if it is loaded: call it in every frame
	 * in which a view shows the file opened and could look into it (OpenFile), or the tab of an asset shows an asset
	 * of the file. It loads nothing: looking into the file loads it, and so does drawing the picture of one of its
	 * assets or loading one for its tab, earlier in the frame.
	 *
	 * What is held is the package that the asset manager has of the file, and only while it is the file as the
	 * content was last read (WAssetPackage::GetFileStamp), or as the file is now if a command has written a file
	 * since: a material that the editor has just saved is its file as it is (FAssetManager::NoteFileWritten), which the
	 * content says only once it is read again. A package that was read before another program wrote the file is not
	 * held: a collection is asked for, and once the package is gone, which it is unless something else uses it, the
	 * file is looked into again as it is now, and the views gather their tiles anew (GetReadCount). If nothing shows
	 * the file before then, what was looked into is forgotten at once, and the file is looked into again when it is
	 * opened next.
	 *
	 * @param Editor The editor, whose revision of the content says whether a command has written a file since the
	 * content was read.
	 * @param File A file of the content, relative to the content directory, for which there has to be a project, or a
	 * file that the engine has built in, which is no file that anything writes.
	 */
	void HoldPackage(const FEditor& Editor, const std::string& File);

	/**
	 * Returns what a file of several assets holds: a model, or a file that the engine has built in. It is looked into
	 * through Asset.Describe, which loads it, the first time it is asked for after the content was read. What is
	 * returned stays where it is until the content is read again (Refresh) or the next frame begins.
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

	/** A file whose package something asks to hold. */
	struct FHeldPackage
	{
		/** The package of the file as it is, which this has put into the root set; null while there is none. */
		TWeakObjectPtr<WAssetPackage> Package;

		/**
		 * A package that was read from the file as it no longer is, if bHasOutdated: not held, so that it is
		 * collected unless something else uses it. Once it is gone, the file is looked into again.
		 */
		TWeakObjectPtr<WAssetPackage> Outdated;
		bool bHasOutdated = false;

		/**
		 * The file as it was when the content was last read, when something first asked to hold it, or when it was
		 * asked for after a command had written a file and before the content was read again.
		 */
		FFileStamp FileStamp{};

		/** True if something asked to hold the package since the frame began. */
		bool bIsAsked = true;
	};

	/** Takes every held package out of the root set. */
	void LetGoOfAll();

	/** The packages that are held, by the names of their files. */
	std::map<std::string, FHeldPackage, std::less<>> HeldPackages;
};
