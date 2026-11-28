#include "Ui/UiContent.h"

#include "Editor.h"
#include "Project/Project.h"
#include "Ui/UiCommands.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <utility>

namespace
{
	/** Returns the folder that holds a path relative to the content directory: "" for one at its top. */
	std::string GetParentFolder(const std::string& Path)
	{
		const std::size_t Slash = Path.rfind('/');
		return Slash == std::string::npos ? std::string() : Path.substr(0, Slash);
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
	ContentDirectory = Project != nullptr ? Project->GetContentDirectory() : std::filesystem::path();
	Index = Project != nullptr ? FContentIndex::Read(ContentDirectory) : FContentIndex();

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
