#include "Ui/Dialogs/UiSuggestedFile.h"

#include "Assets/AssetManager.h"
#include "Core/FileHelper.h"
#include "Editor.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>

std::string FUiSuggestedFile::FindFolder(const FEditor& Editor, std::string_view Folder)
{
	const std::filesystem::path Suggested = Editor.ResolveFilePath(FFileHelper::PathFromUtf8(Folder));
	std::string OtherSpelling;
	std::error_code ErrorCode;
	for (std::filesystem::directory_iterator Entry(Suggested.parent_path(), ErrorCode);
		 !ErrorCode && Entry != std::filesystem::directory_iterator();
		 Entry.increment(ErrorCode))
	{
		const std::string Name = FFileHelper::PathToUtf8(Entry->path().filename());
		if (Name == Folder)
		{
			return Name;
		}
		std::error_code EntryError;
		const bool bIsOtherSpelling = OtherSpelling.empty() && FFileHelper::IsSameNameIgnoringCase(Name, Folder) &&
			std::filesystem::equivalent(Entry->path(), Suggested, EntryError);
		if (bIsOtherSpelling)
		{
			OtherSpelling = Name;
		}
	}
	return OtherSpelling.empty() ? std::string(Folder) : OtherSpelling;
}

bool FUiSuggestedFile::IsFree(const FEditor& Editor, const std::string& File)
{
	std::error_code ErrorCode;
	const bool bHasFile = std::filesystem::exists(Editor.ResolveFilePath(FFileHelper::PathFromUtf8(File)), ErrorCode);
	return !bHasFile && FAssetManager::FindLoadedIgnoringCase(File).empty();
}
