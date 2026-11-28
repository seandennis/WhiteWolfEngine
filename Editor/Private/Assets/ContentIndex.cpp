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

	/**
	 * Finds the asset paths of the files that a walk of a content directory meets, as
	 * FAssetManager::GetAssetFileOfPath gives them, without asking the file system about every file: what the walk
	 * meets is in the directory by where it was met, and only a link has to be followed to where it leads, which may
	 * be out of the directory.
	 */
	class FAssetFileFinder
	{
	public:
		explicit FAssetFileFinder(const std::filesystem::path& InContentDirectory)
			: ContentDirectory(InContentDirectory)
		{
		}

		std::optional<std::string> Find(const std::filesystem::path& File, bool bIsLink)
		{
			if (!bIsLink)
			{
				return AsAssetFile(MakeRelativeText(File, ContentDirectory));
			}

			// Where a link leads is compared with where the directory is, both free of links, as the asset manager
			// compares them.
			std::error_code ErrorCode;
			if (!CanonicalDirectory.has_value())
			{
				CanonicalDirectory = std::filesystem::weakly_canonical(ContentDirectory, ErrorCode);
				if (ErrorCode)
				{
					CanonicalDirectory = std::filesystem::path();
				}
			}
			const std::filesystem::path Target = std::filesystem::weakly_canonical(File, ErrorCode);
			if (ErrorCode || CanonicalDirectory->empty())
			{
				return std::nullopt;
			}
			return AsAssetFile(MakeRelativeText(Target, *CanonicalDirectory));
		}

	private:
		const std::filesystem::path& ContentDirectory;

		/** The directory free of links, found when the first link is met; empty if it could not be found. */
		std::optional<std::filesystem::path> CanonicalDirectory;
	};
}

FContentIndex FContentIndex::Read(const std::filesystem::path& ContentDirectory)
{
	FContentIndex Index;
	FAssetFileFinder AssetFileFinder(ContentDirectory);

	std::error_code ErrorCode;
	for (std::filesystem::recursive_directory_iterator Entry(ContentDirectory, ErrorCode);
		 !ErrorCode && Entry != std::filesystem::recursive_directory_iterator();
		 Entry.increment(ErrorCode))
	{
		// What cannot be told about an entry is passed over, as the commands that listed the content did.
		std::error_code EntryError;
		const bool bIsLink = Entry->is_symlink(EntryError);
		if (Entry->is_directory(EntryError))
		{
			// The walk does not go into a link to a folder, and such a link is no folder of the content.
			if (!bIsLink)
			{
				Index.Folders.push_back(MakeRelativeText(Entry->path(), ContentDirectory));
			}
			continue;
		}
		if (!Entry->is_regular_file(EntryError))
		{
			continue;
		}

		const std::optional<EContentKind> Kind = FindKindOfFile(FFileHelper::PathToUtf8(Entry->path().filename()));
		if (!Kind.has_value())
		{
			continue;
		}
		std::optional<std::string> Path = *Kind == EContentKind::Scene
			? std::optional<std::string>(MakeRelativeText(Entry->path(), ContentDirectory))
			: AssetFileFinder.Find(Entry->path(), bIsLink);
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
