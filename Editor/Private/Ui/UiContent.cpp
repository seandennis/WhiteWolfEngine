#include "Ui/UiContent.h"

#include "Assets/AssetManager.h"
#include "Assets/AssetPackage.h"
#include "Core/FileStamp.h"
#include "Editor.h"
#include "Object/GarbageCollector.h"
#include "Project/Project.h"
#include "Ui/UiCommands.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string_view>
#include <utility>

namespace
{
	/** Returns the folder that holds a path relative to the content directory: "" for one at its top. */
	std::string GetParentFolder(const std::string& Path)
	{
		const std::size_t Slash = Path.rfind('/');
		return Slash == std::string::npos ? std::string() : Path.substr(0, Slash);
	}

	/**
	 * Returns the stamp that a package read now would have of a file that is held: that of the file as it is, and none
	 * for what the engine has built in, which is no file and is not looked for among the files.
	 */
	FFileStamp ReadStampOfHeldFile(const std::string& File)
	{
		return FAssetManager::IsBuiltInFile(File) ? FFileStamp()
												  : FFileStamp::Read(FAssetManager::GetPathOfAssetFile(File));
	}
}

FUiContent::~FUiContent()
{
	LetGoOfAll();
}

void FUiContent::BeginFrame()
{
	for (auto Entry = HeldPackages.begin(); Entry != HeldPackages.end();)
	{
		FHeldPackage& Held = Entry->second;
		if (!Held.bIsAsked)
		{
			// Nothing shows the file any longer: its package is let go of, and collected soon.
			if (WAssetPackage* const Package = Held.Package.Get())
			{
				Package->RemoveFromRoot();
				FGarbageCollector::RequestCollection();
			}
			// What was looked into was the package read from the file as it no longer is, which nothing watches for
			// any longer: the file is looked into again when it is opened next, and a view that shows it again, as a
			// panel that comes back in front, gathers its tiles anew.
			if (Held.bHasOutdated)
			{
				OpenedFiles.erase(Entry->first);
				++ReadCount;
			}
			Entry = HeldPackages.erase(Entry);
			continue;
		}
		Held.bIsAsked = false;

		// The package that was read from the file as it no longer is has been collected: the file is looked into
		// again, as it is now, and the views gather their tiles anew.
		if (Held.bHasOutdated && !Held.Outdated.IsValid())
		{
			Held.bHasOutdated = false;
			Held.FileStamp = ReadStampOfHeldFile(Entry->first);
			OpenedFiles.erase(Entry->first);
			++ReadCount;
		}
		++Entry;
	}
}

void FUiContent::Refresh(FEditor& Editor, bool bForce)
{
	if (!bForce && Editor.GetContentRevision() == ReadRevision)
	{
		return;
	}

	ReadRevision = Editor.GetContentRevision();
	++ReadCount;
	const FProject* const Project = Editor.GetProject();
	const std::filesystem::path NewContentDirectory =
		Project != nullptr ? Project->GetContentDirectory() : std::filesystem::path();
	if (NewContentDirectory != ContentDirectory)
	{
		// The packages of another project's files are of no use any longer.
		LetGoOfAll();
	}
	ContentDirectory = NewContentDirectory;
	Index = Project != nullptr ? FContentIndex::Read(ContentDirectory) : FContentIndex();

	// The files that are held may have been written since: each is held from now on as the file is now.
	for (auto& [File, Held] : HeldPackages)
	{
		Held.FileStamp = ReadStampOfHeldFile(File);
	}

	// What the files of several assets hold may have changed with them, and is looked into again when asked for.
	ChildFolders.clear();
	FolderFiles.clear();
	OpenedFiles.clear();
	for (const std::string& Folder : Index.GetFolders())
	{
		ChildFolders[GetParentFolder(Folder)].push_back(Folder);
	}
	const std::vector<FContentIndex::FFile>& Files = Index.GetFiles();
	for (std::size_t FileIndex = 0; FileIndex < Files.size(); ++FileIndex)
	{
		FolderFiles[GetParentFolder(Files[FileIndex].Path)].push_back(FileIndex);
	}
}

bool FUiContent::HasFolder(const std::string& Folder) const
{
	return std::ranges::binary_search(Index.GetFolders(), Folder);
}

const std::vector<std::string>& FUiContent::GetChildFolders(const std::string& Folder) const
{
	static const std::vector<std::string> NoFolders;
	const auto Found = ChildFolders.find(Folder);
	return Found != ChildFolders.end() ? Found->second : NoFolders;
}

const FContentIndex::FFile* FUiContent::FindFile(std::string_view Path) const
{
	const std::vector<FContentIndex::FFile>& Files = Index.GetFiles();
	const auto Found = std::ranges::lower_bound(Files, Path, {}, &FContentIndex::FFile::Path);
	return Found != Files.end() && Found->Path == Path ? &*Found : nullptr;
}

std::vector<const FContentIndex::FFile*> FUiContent::GetFiles(const std::string& Folder) const
{
	std::vector<const FContentIndex::FFile*> Files;
	const auto Found = FolderFiles.find(Folder);
	if (Found != FolderFiles.end())
	{
		for (const std::size_t FileIndex : Found->second)
		{
			Files.push_back(&Index.GetFiles()[FileIndex]);
		}
	}
	return Files;
}

const FUiContent::FOpenedFile& FUiContent::OpenFile(FEditor& Editor, const std::string& File)
{
	const auto Known = OpenedFiles.find(File);
	if (Known != OpenedFiles.end())
	{
		return Known->second;
	}

	FOpenedFile Opened;
	Opened.File = File;
	if (std::optional<std::vector<FUiAsset>> Assets = FUiCommands::DescribeAssetFile(Editor, File, Opened.Error))
	{
		Opened.Assets = std::move(*Assets);
		std::ranges::sort(Opened.Assets, {}, &FUiAsset::Path);
	}
	return OpenedFiles.insert_or_assign(File, std::move(Opened)).first->second;
}

void FUiContent::HoldPackage(const FEditor& Editor, const std::string& File)
{
	const auto [Entry, bIsNew] = HeldPackages.try_emplace(File);
	FHeldPackage& Held = Entry->second;
	Held.bIsAsked = true;
	// A file is held as it was when the content was last read. A command that has written a file since, as the one
	// that saves a material earlier in this frame, has the content read again only when the next frame begins: until
	// then the file is taken as it is now, so that the package which the editor has just written the file from
	// (FAssetManager::NoteFileWritten) is not taken for one that was read before another program wrote the file.
	const bool bIsContentToBeRead = Editor.GetContentRevision() != ReadRevision;
	if (bIsNew || bIsContentToBeRead)
	{
		Held.FileStamp = ReadStampOfHeldFile(File);
	}

	// What the asset manager has of the file: what looking into the file loaded, drawing the picture of one of its
	// assets, or the tab of one. Nothing is loaded for the hold: the pictures that were drawn of the assets are kept,
	// and the file is read only for one that has to be drawn.
	WAssetPackage* const Loaded = FAssetManager::FindLoadedPackage(File);

	// Only the file as it is is held. A package that was read from the file as it no longer is is left to be
	// collected, if nothing else uses it, so that the file can be read again.
	const bool bIsCurrent = Loaded != nullptr && Loaded->GetFileStamp() == Held.FileStamp;
	WAssetPackage* const Wanted = bIsCurrent ? Loaded : nullptr;
	if (Held.Package.Get() != Wanted)
	{
		if (WAssetPackage* const Former = Held.Package.Get())
		{
			Former->RemoveFromRoot();
		}
		if (Wanted != nullptr)
		{
			// Nothing refers to the package but this, so this is what keeps it.
			Wanted->AddToRoot();
		}
		Held.Package = Wanted;
	}
	const bool bIsOutdated = Loaded != nullptr && !bIsCurrent;
	if (bIsOutdated && (!Held.bHasOutdated || Held.Outdated.Get() != Loaded))
	{
		Held.Outdated = Loaded;
		Held.bHasOutdated = true;
		FGarbageCollector::RequestCollection();
	}
	else if (bIsCurrent && Held.bHasOutdated && Held.Outdated.Get() == Loaded)
	{
		// The editor has written the file from the very package that was read before another program wrote it, as it
		// does when a material that it kept changed is saved: that package is the file as it is again, and nothing
		// waits for it to go.
		Held.Outdated.Reset();
		Held.bHasOutdated = false;
	}
}

void FUiContent::LetGoOfAll()
{
	for (const auto& [File, Held] : HeldPackages)
	{
		if (WAssetPackage* const Package = Held.Package.Get())
		{
			Package->RemoveFromRoot();
		}
	}
	HeldPackages.clear();
}
