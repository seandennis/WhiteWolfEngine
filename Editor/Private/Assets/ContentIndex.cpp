#include "Assets/ContentIndex.h"

#include "Assets/AssetManager.h"
#include "Assets/AssetPath.h"
#include "Audio/Sound.h"
#include "Core/FileHelper.h"
#include "Editor.h"
#include "Logging/Log.h"
#include "Rendering/EnvironmentMap.h"
#include "Rendering/GltfImporter.h"
#include "Rendering/MaterialSerializer.h"
#include "Rendering/Texture.h"
#include "Scene/SceneSerializer.h"

#include <algorithm>
#include <optional>
#include <string>
#include <system_error>
#include <utility>

namespace
{
	/** Returns the text as the file of an asset path, if it is one: valid, and without a key. */
	std::optional<std::string> AsAssetFile(const std::string& Text)
	{
		std::string Error;
		const std::optional<FAssetPath> AssetPath = FAssetPath::Parse(Text, Error);
		if (!AssetPath.has_value() || !AssetPath->Key.empty())
		{
			return std::nullopt;
		}
		return AssetPath->File;
	}
}

FContentIndex FContentIndex::Read(const std::filesystem::path& ContentDirectory)
{
	FContentIndex Index;

	std::error_code ErrorCode;
	for (std::filesystem::recursive_directory_iterator Entry(ContentDirectory, ErrorCode);
		 !ErrorCode && Entry != std::filesystem::recursive_directory_iterator();
		 Entry.increment(ErrorCode))
	{
		// An entry is taken for what the file system says that it is itself. A link, to a folder or to a file, and a
		// junction of Windows, which is a link to a folder of another kind, are neither listed nor followed: what
		// they lead to is listed where it is, if that is in the directory. The iterator, which is not asked to follow
		// links, goes into none, junctions included. What cannot be told about is passed over, as the commands that
		// listed the content passed it over.
		std::error_code EntryError;
		const std::filesystem::file_type Type = Entry->symlink_status(EntryError).type();
		const bool bIsFolder = Type == std::filesystem::file_type::directory;
		if (!bIsFolder && Type != std::filesystem::file_type::regular)
		{
			continue;
		}
		std::optional<EContentKind> Kind;
		if (!bIsFolder)
		{
			Kind = FindKindOfFile(FFileHelper::PathToUtf8(Entry->path().filename()));
			if (!Kind.has_value())
			{
				continue;
			}
		}

		// What the walk meets is in the directory by where it was met. A name that no text can hold, as Windows lets
		// a program give a file, is left out with what is in it: text would name another file. It is said each time,
		// as it stays out until it is given another name.
		const std::filesystem::path Relative = Entry->path().lexically_relative(ContentDirectory);
		const std::optional<std::string> RelativeText = FFileHelper::ConvertPathToUtf8(Relative);
		if (!RelativeText.has_value())
		{
			WW_LOG(LogEditor,
				Warning,
				"The {} \"{}\" of the content is left out: its name is no text. Give it another name.",
				bIsFolder ? "folder" : "file",
				FFileHelper::PathToUtf8(Relative));
			if (bIsFolder)
			{
				Entry.disable_recursion_pending();
			}
			continue;
		}
		if (bIsFolder)
		{
			Index.Folders.push_back(*RelativeText);
			continue;
		}

		std::optional<std::string> Path = *Kind == EContentKind::Scene ? RelativeText : AsAssetFile(*RelativeText);
		if (!Path.has_value())
		{
			continue;
		}

		FFile File;
		File.Path = std::move(*Path);
		File.Kind = *Kind;
		std::error_code SizeError;
		File.Size = Entry->file_size(SizeError);
		if (SizeError)
		{
			File.Size = 0;
		}
		std::error_code TimeError;
		File.WriteTime = Entry->last_write_time(TimeError);
		Index.Files.push_back(std::move(File));
	}
	if (ErrorCode)
	{
		Index.ReadError = FFileHelper::DescribeError(ErrorCode);
	}

	std::ranges::sort(Index.Folders);
	std::ranges::sort(Index.Files, {}, &FFile::Path);
	return Index;
}

std::optional<EContentKind> FContentIndex::FindKindOfFile(std::string_view File)
{
	const std::filesystem::path Path = FFileHelper::PathFromUtf8(File);
	// Exactly the ending of a scene file, as Scene.Open and Scene.List have always taken it.
	if (FFileHelper::PathToUtf8(Path.extension()) == FSceneSerializer::FileExtension)
	{
		return EContentKind::Scene;
	}
	if (!FAssetManager::IsAssetFile(Path))
	{
		return std::nullopt;
	}
	if (FGltfImporter::IsGltfFile(Path))
	{
		return EContentKind::Model;
	}
	if (FMaterialSerializer::IsMaterialFile(Path))
	{
		return EContentKind::Material;
	}
	if (FAssetManager::CanHoldAssetsOfClass(File, *WEnvironmentMap::StaticClass()))
	{
		return EContentKind::Environment;
	}
	if (FAssetManager::CanHoldAssetsOfClass(File, *WSound::StaticClass()))
	{
		return EContentKind::Sound;
	}
	if (FSceneSerializer::IsPrefabFile(Path))
	{
		return EContentKind::Prefab;
	}
	const bool bIsPicture =
		FAssetManager::IsOneAsset(File) && FAssetManager::CanHoldAssetsOfClass(File, *WTexture::StaticClass());
	WW_CHECKF(bIsPicture, "The asset manager loads a kind of file that the content index does not know: '{}'", File);
	return EContentKind::Picture;
}

std::vector<std::string> FContentIndex::GetAssetFiles() const
{
	std::vector<std::string> Paths;
	for (const FFile& File : Files)
	{
		if (File.Kind != EContentKind::Scene)
		{
			Paths.push_back(File.Path);
		}
	}
	return Paths;
}

std::vector<std::string> FContentIndex::GetSceneFiles() const
{
	std::vector<std::string> Paths;
	for (const FFile& File : Files)
	{
		if (File.Kind == EContentKind::Scene)
		{
			Paths.push_back(File.Path);
		}
	}
	return Paths;
}
