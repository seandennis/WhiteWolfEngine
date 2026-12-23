#include "Ui/UiThumbnails.h"

#include "Assets/AssetManager.h"
#include "Assets/AssetPackage.h"
#include "Assets/AssetPath.h"
#include "Assets/AssetPictureResult.h"
#include "Assets/AssetPictures.h"
#include "Assets/EditedAssets.h"
#include "Core/FileStamp.h"
#include "Editor.h"
#include "EditorGraphics.h"
#include "Object/ObjectGlobals.h"
#include "Project/Project.h"
#include "Rendering/Image.h"
#include "Rendering/Texture.h"
#include "Rendering/TextureColorSpace.h"
#include "Rendering/TextureWrap.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
	/**
	 * Returns the stamp of the package that FAssetPictures draws an asset from while it is loaded
	 * (FAssetPictures::FindPackageDrawnFrom). Nothing while there is none: the asset is then drawn from its file as the
	 * file is.
	 */
	std::optional<FFileStamp> FindLoadedStamp(std::string_view AssetPath)
	{
		const WAssetPackage* const Package = FAssetPictures::FindPackageDrawnFrom(AssetPath);
		if (Package == nullptr)
		{
			return std::nullopt;
		}
		return Package->GetFileStamp();
	}

	/**
	 * Returns the stamp of the file that holds an asset, as the file is now: an empty one for what the engine has built
	 * in, which is no file, and while there is no content directory, without which no file of the content is read.
	 */
	FFileStamp ReadFileStamp(std::string_view AssetPath)
	{
		std::string Error;
		const std::optional<FAssetPath> Path = FAssetPath::Parse(AssetPath, Error);
		const bool bIsFileOfContent = Path.has_value() && !FAssetManager::IsBuiltInFile(Path->File) &&
			!FAssetManager::GetContentDirectory().empty();
		return bIsFileOfContent ? FFileStamp::Read(FAssetManager::GetPathOfAssetFile(Path->File)) : FFileStamp();
	}
}

FUiThumbnails::FUiThumbnails(int64 InMaxKeptPixelCount, std::string_view InShownIn)
	: MaxKeptPixelCount(InMaxKeptPixelCount)
	, ShownIn(InShownIn)
{
	WW_CHECKF(MaxKeptPixelCount >= 1,
		"Pictures of assets are kept up to a number of pixels of one or more, not {}",
		MaxKeptPixelCount);
}

FUiThumbnails::~FUiThumbnails()
{
	GiveUpAll();
}

bool FUiThumbnails::FPicture::WasMade() const
{
	return Texture.IsValid() || !Error.empty() || !NothingToShow.empty();
}

bool FUiThumbnails::FPicture::IsMadeFor(const FKey& Key) const
{
	return WasMade() && (MadeKey == Key || DrawnKey == Key);
}

bool FUiThumbnails::FPicture::IsWaiting() const
{
	return !IsMadeFor(WantedKey);
}

void FUiThumbnails::BeginFrame(const FEditor& Editor)
{
	// The pictures of one project are of no use in another's, whose files may have the same names.
	const FProject* const Project = Editor.GetProject();
	const std::filesystem::path Directory =
		Project != nullptr ? Project->GetContentDirectory() : std::filesystem::path();
	if (Directory != ContentDirectory)
	{
		GiveUpAll();
		ContentDirectory = Directory;
	}

	// What waits and was not asked for in the frame that ended is out of sight: it is not made, and what was made of
	// it before stays as it is.
	for (auto Entry = Pictures.begin(); Entry != Pictures.end();)
	{
		FPicture& Picture = Entry->second;
		const bool bWasAsked = Picture.AskedFrame == FrameNumber;
		if (bWasAsked || !Picture.IsWaiting())
		{
			++Entry;
		}
		else if (Picture.WasMade())
		{
			Picture.WantedKey = Picture.MadeKey;
			++Entry;
		}
		else
		{
			Entry = Pictures.erase(Entry);
		}
	}

	KeepWithinPixelCount();

	if (!GetProgress().has_value())
	{
		MadeCount = 0;
	}
	++FrameNumber;
}

FUiThumbnails::FKey FUiThumbnails::MakeKey(const FEditor& Editor, const FRequest& Request, const FKey* Asked)
{
	FKey Key;
	Key.AssetPath = Request.AssetPath;
	Key.Size = Request.Size;

	// What FAssetPictures draws an asset from: the package that FindPackageDrawnFrom names, whatever its file has
	// become since, or else the file.
	Key.FileStamp = FindLoadedStamp(Request.AssetPath).value_or(Request.FileStamp);

	// What is changed over many frames is drawn once, when it is done.
	const bool bKeepsChanges = Asked != nullptr && Editor.IsStepOpen();
	Key.EditRevision = bKeepsChanges ? Asked->EditRevision : Editor.GetEditedAssets().GetRevision(Request.AssetPath);
	return Key;
}

FUiThumbnails::FFound FUiThumbnails::Find(const FEditor& Editor, const FRequest& Request)
{
	WW_CHECKF(Request.Size >= 1 && Request.Size <= FAssetPictures::MaxSize,
		"A picture is from 1 to {} pixels large, not {}",
		FAssetPictures::MaxSize,
		Request.Size);
	const auto [Entry, bIsNew] = Pictures.try_emplace(Request.AssetPath);
	FPicture& Picture = Entry->second;
	const FKey Key = MakeKey(Editor, Request, bIsNew ? nullptr : &Picture.WantedKey);
	if (bIsNew || Picture.WantedKey != Key)
	{
		Picture.WantedKey = Key;
		Picture.WantedOrder = NextOrder++;
	}
	Picture.AskedFrame = FrameNumber;

	// The picture that is there is shown until the one of the key is made; a picture that could not be made says why,
	// and one of an asset that shows nothing says that.
	FFound Found;
	Found.Texture = Picture.Texture.Get();
	if (Picture.IsMadeFor(Key))
	{
		Found.Error = Picture.Error;
		Found.NothingToShow = Picture.NothingToShow;
	}
	return Found;
}

void FUiThumbnails::MakeNext(FEditor& Editor)
{
	FPicture* Next = nullptr;
	for (auto& [AssetPath, Picture] : Pictures)
	{
		if (Picture.IsWaiting() && (Next == nullptr || Picture.WantedOrder < Next->WantedOrder))
		{
			Next = &Picture;
		}
	}
	if (Next == nullptr)
	{
		return;
	}

	const FKey Key = Next->WantedKey;
	++MadeCount;
	// Drawing reads an asset that is drawn from no package from its file as it is now, which the tile may not have
	// known of: it loads it, or reads a picture or an environment without loading it. The stamp is taken before the
	// file is read, so that a file that another program writes meanwhile is drawn again; the stamp of a package that
	// the asset is drawn from comes first below.
	const FFileStamp StampBeforeDrawing = ReadFileStamp(Key.AssetPath);
	FImage Image;
	std::string Error;
	const EAssetPictureResult Result =
		Editor.GetAssetPictures().Draw(Editor.GetGraphics(), Key.AssetPath, Key.Size, Image, Error);
	GiveUp(*Next);
	Next->MadeKey = Key;
	// The picture is of what it was drawn from too, which the asset has for as long as what was loaded stays loaded,
	// and which the tile asks with once the content is read again, and is not drawn again for it.
	Next->DrawnKey = Key;
	Next->DrawnKey.FileStamp = FindLoadedStamp(Key.AssetPath).value_or(StampBeforeDrawing);
	Next->Error.clear();
	Next->NothingToShow.clear();
	if (Result == EAssetPictureResult::Drawn)
	{
		WTexture* const Texture = NewObject<WTexture>();
		Texture->WrapU = ETextureWrap::ClampToEdge;
		Texture->WrapV = ETextureWrap::ClampToEdge;
		const bool bHasImage = Texture->SetImage(std::move(Image), ETextureColorSpace::Srgb, Error);
		WW_CHECKF(bHasImage, "A picture of an asset was refused as a texture: {}", Error);
		// Nothing refers to the texture but this, so this is what keeps it.
		Texture->AddToRoot();
		Next->Texture = Texture;
		KeptPixelCount += CountPixels(*Next);
	}
	else if (Result == EAssetPictureResult::ShowsNothing)
	{
		// Nothing is wrong with an asset that shows nothing, as a prefab of a light alone: it has no picture, and that
		// is no warning. Not tried again for this key either.
		Next->NothingToShow = std::move(Error);
	}
	else
	{
		// Not tried again for this key: a file that cannot be read now is not read the next time either.
		WW_LOG(LogEditor, Warning, "The {} of \"{}\" shows no picture. {}", ShownIn, Key.AssetPath, Error);
		Next->Error = std::move(Error);
	}

	// With the last one made, the count begins anew for what is asked for next, in this frame too.
	if (!GetProgress().has_value())
	{
		MadeCount = 0;
	}
}

std::optional<FUiProgress> FUiThumbnails::GetProgress() const
{
	const std::ptrdiff_t WaitingCount =
		std::ranges::count_if(Pictures, [](const FPictureMap::value_type& Entry) { return Entry.second.IsWaiting(); });
	if (WaitingCount == 0)
	{
		return std::nullopt;
	}
	return FUiProgress{MadeCount, MadeCount + static_cast<int32>(WaitingCount)};
}

int64 FUiThumbnails::CountPixels(const FPicture& Picture)
{
	const WTexture* const Texture = Picture.Texture.Get();
	if (Texture == nullptr)
	{
		return 0;
	}
	const FImage& Image = Texture->GetImage();
	return static_cast<int64>(Image.GetWidth()) * Image.GetHeight();
}

void FUiThumbnails::GiveUp(FPicture& Picture)
{
	// Destroy takes the texture out of the root set.
	if (WTexture* const Texture = Picture.Texture.Get())
	{
		KeptPixelCount -= CountPixels(Picture);
		Texture->Destroy();
	}
	Picture.Texture.Reset();
}

void FUiThumbnails::KeepWithinPixelCount()
{
	if (KeptPixelCount <= MaxKeptPixelCount)
	{
		return;
	}

	// The pictures of the frame that ended stay, which are in sight: only what the user may come back to is given up.
	std::vector<FPictureMap::iterator> ByAge;
	for (auto Entry = Pictures.begin(); Entry != Pictures.end(); ++Entry)
	{
		if (Entry->second.Texture.IsValid() && Entry->second.AskedFrame != FrameNumber)
		{
			ByAge.push_back(Entry);
		}
	}
	std::ranges::stable_sort(ByAge, {}, [](const FPictureMap::iterator& Entry) { return Entry->second.AskedFrame; });
	for (const FPictureMap::iterator& Entry : ByAge)
	{
		if (KeptPixelCount <= MaxKeptPixelCount)
		{
			break;
		}
		GiveUp(Entry->second);
		Pictures.erase(Entry);
	}
}

void FUiThumbnails::GiveUpAll()
{
	for (auto& [AssetPath, Picture] : Pictures)
	{
		GiveUp(Picture);
	}
	Pictures.clear();
	MadeCount = 0;
}
