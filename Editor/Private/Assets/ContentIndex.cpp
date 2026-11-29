#include "Assets/ContentIndex.h"

#include "Assets/AssetManager.h"
#include "Assets/AssetPath.h"
#include "Core/FileHelper.h"
#include "Rendering/EnvironmentMap.h"
#include "Rendering/GltfImporter.h"
#include "Rendering/MaterialSerializer.h"
#include "Rendering/Texture.h"
#include "Scene/SceneSerializer.h"

#include <algorithm>
#include <system_error>
#include <utility>

namespace
{
	/** Returns a path below a directory as text relative to it, with forward slashes. */
	std::string MakeRelativeText(const std::filesystem::path& Path, const std::filesystem::path& Directory)
	{
		const std::u8string Text = Path.lexically_relative(Directory).generic_u8string();
		return std::string(Text.begin(), Text.end());
	}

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
		if (Type == std::filesystem::file_type::directory)
		{
			Index.Folders.push_back(MakeRelativeText(Entry->path(), ContentDirectory));
			continue;
		}
		if (Type != std::filesystem::file_type::regular)
		{
			continue;
		}

		const std::optional<EContentKind> Kind = FindKindOfFile(FFileHelper::PathToUtf8(Entry->path().filename()));
		if (!Kind.has_value())
		{
			continue;
		}
		// What the walk meets is in the directory by where it was met.
		const std::string RelativeText = MakeRelativeText(Entry->path(), ContentDirectory);
		std::optional<std::string> Path =
			*Kind == EContentKind::Scene ? std::optional<std::string>(RelativeText) : AsAssetFile(RelativeText);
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
