#pragma once

#include "CoreMinimal.h"

#include "Core/FileStamp.h"
#include "Object/WeakObjectPtr.h"
#include "Ui/UiProgress.h"

#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>

class FEditor;
class WTexture;

/**
 * The pictures that one part of the user interface shows: the tiles of the views of the content, or the tabs of
 * assets. Each is the picture of an asset (FAssetPictures) as a texture that a user interface draws, one for each
 * asset.
 *
 * A tile or a tab in sight asks for its picture in every frame (Find). What is asked for is made one picture in each
 * frame (MakeNext), in the order in which it was asked for, so that a folder of many assets holds the window up for one
 * picture at a time; a picture that is no longer asked for by the time its turn comes is not made. A picture that
 * cannot be made is not tried again for the same state of its asset, and why is logged once, as a warning. An asset
 * that shows nothing, as a prefab of a light alone (EAssetPictureResult::ShowsNothing), has no picture, and nothing is
 * wrong with it: that is found once for its state, as a picture that cannot be made is, counts as made, keeps no
 * texture and logs nothing.
 *
 * A picture is of an asset in one state, at one size, and another is made when the state or the size is another;
 * until it is, the tile shows the one it showed. The state is what the picture is drawn from. For an asset that is
 * loaded, that is the file as it was read or last written by the editor (WAssetPackage::GetFileStamp), whatever
 * another program has written to the file since: its picture is what the editor has of it, as the viewport shows it.
 * The same holds for a model whose whole file is asked for, which is drawn from what is loaded of it, and for a key of
 * a picture whose other key is loaded, which is drawn of the pixels read for that
 * (FAssetPictures::FindPackageDrawnFrom). For any other asset, it is the file as the tile says it is. And for an
 * asset that the editor keeps changed, it is also the editor's changes (FEditedAssets::GetRevision), taken as they were
 * for as long as a step of the history is open: what is changed over many frames is drawn once, when it is done.
 *
 * Drawing reads an asset that is drawn from no package from its file as it is then, which may be later than the tile
 * knew of: it loads the asset, or reads a picture or an environment without loading it (FAssetPictures). A picture so
 * drawn is of both states, the one it was asked for and the one it was drawn from, and is drawn again for neither:
 * the asset has the second while what drawing loaded stays loaded, and the tile asks with it once the content is read
 * again. A key of a picture whose other key is loaded is drawn of that texture's pixels, which reads nothing.
 *
 * Pictures are kept while they are not asked for, as the user may come back to them. Once all of them together have
 * more than a number of pixels, those that were not asked for in the frame that ended are given up, the ones asked for
 * longest ago first; what is in sight is kept however much it is. For the content of another project, every picture is
 * given up. Each is a WTexture that this keeps in the root set, and destroys when it gives the picture up and when it
 * goes.
 *
 * Main thread only.
 */
class FUiThumbnails
{
public:
	/**
	 * How many pixels the pictures may have together before those out of sight are given up, unless another number is
	 * given: those of some 800 tiles at a scale of one, and of a quarter as many at a scale of two.
	 */
	static constexpr int64 DefaultMaxKeptPixelCount = int64{4} * 1024 * 1024;

	/** What a tile or a tab asks for. */
	struct FRequest
	{
		/** The asset, as FAssetPictures takes it. */
		std::string AssetPath;

		/**
		 * The stamp of the asset's file as the content was last read: of the model's file for an asset of a model, and
		 * empty for what the engine has built in. What the picture is drawn from while
		 * FAssetPictures::FindPackageDrawnFrom names no package for the asset; while it names one, the package's stamp
		 * is what counts.
		 */
		FFileStamp FileStamp{};

		/**
		 * How large the picture is at most either way, in pixels, from 1 to FAssetPictures::MaxSize; another size is a
		 * fatal error in Find.
		 */
		int32 Size = 0;
	};

	/** What a tile or a tab has of its picture in a frame. */
	struct FFound
	{
		/**
		 * The picture to show: the one that was asked for, or the one of the asset that was shown before while that is
		 * made; null while there is none, and when the picture that was asked for cannot be made. It stays until the
		 * next frame begins.
		 */
		const WTexture* Texture = nullptr;

		/** Why the picture that was asked for cannot be made, as whole sentences; empty if it can, or is not known yet.
		 */
		std::string Error;

		/**
		 * The sentence that says that the asset of the picture that was asked for shows nothing, which is no fault of
		 * the asset; empty if it shows something, or is not known yet. Error is empty while this is set.
		 */
		std::string NothingToShow;
	};

	/**
	 * @param InMaxKeptPixelCount How many pixels the pictures may have together before those out of sight are given
	 * up, one or more; fewer is a fatal error.
	 * @param InShownIn What shows the pictures, as the warning about one that cannot be made names it.
	 */
	EDITOR_API explicit FUiThumbnails(
		int64 InMaxKeptPixelCount = DefaultMaxKeptPixelCount, std::string_view InShownIn = "tile");

	/** Gives every picture up. */
	EDITOR_API ~FUiThumbnails();

	FUiThumbnails(const FUiThumbnails&) = delete;
	FUiThumbnails& operator=(const FUiThumbnails&) = delete;

	/**
	 * Begins a frame, before the user interface is laid out: gives every picture up for the content of another project
	 * or of none, forgets what waits to be made and was not asked for in the frame that ended, and gives up pictures
	 * that are out of sight while there are more pixels than the number.
	 */
	EDITOR_API void BeginFrame(const FEditor& Editor);

	/**
	 * Returns what there is of a picture in this frame, and asks for it: if it is not made, it waits to be. Call it
	 * for a tile or a tab in sight in every frame, after BeginFrame.
	 */
	EDITOR_API FFound Find(const FEditor& Editor, const FRequest& Request);

	/**
	 * Makes the picture that waits and was asked for first, if one does, with the editor's pictures of assets
	 * (FEditor::GetAssetPictures) and its render device. The user interface calls it once in a frame, after BeginFrame
	 * and before it is laid out, so that no frame is held up by more than one picture.
	 */
	EDITOR_API void MakeNext(FEditor& Editor);

	/**
	 * Returns how far the pictures that were asked for have got: those that were made, or found not to be makeable,
	 * since none waited, and all of them with those that wait. Nothing while none waits.
	 */
	EDITOR_API std::optional<FUiProgress> GetProgress() const;

private:
	/** What a picture is of: an asset in one state, at a size. */
	struct FKey
	{
		std::string AssetPath;

		/**
		 * The file that the picture is drawn from: as the package that FAssetPictures::FindPackageDrawnFrom names has
		 * it, as it was read or last written by the editor, while there is one, and as the tile says it is otherwise.
		 */
		FFileStamp FileStamp{};

		/** The editor's changes of the asset (FEditedAssets::GetRevision); zero for one that it does not keep. */
		int64 EditRevision = 0;

		/** How large the picture is at most either way, in pixels. */
		int32 Size = 0;

		bool operator==(const FKey& Other) const = default;
	};

	/** What is known of the picture of an asset. */
	struct FPicture
	{
		/**
		 * The picture of MadeKey, which this keeps in the root set; null while there is none, and when the picture of
		 * MadeKey could not be made.
		 */
		TWeakObjectPtr<WTexture> Texture;

		/** Why the picture of MadeKey could not be made; empty if it was, or if its asset shows nothing. */
		std::string Error;

		/** The sentence that says that the asset of MadeKey shows nothing; empty if it shows something. */
		std::string NothingToShow;

		/** The key that a picture was last made for, or found not to be makeable for, as it was asked for. */
		FKey MadeKey;

		/**
		 * The key of what the picture of MadeKey was drawn from: MadeKey, but for the stamp of what is loaded of the
		 * asset once it is drawn, or else of the file as drawing read it.
		 */
		FKey DrawnKey;

		/** The key that was asked for last, and its place in the order of asking. */
		FKey WantedKey;
		int64 WantedOrder = 0;

		/** The frame in which the picture was asked for last. */
		int64 AskedFrame = 0;

		/** Returns true if a picture was made for a key, or found not to be makeable or to show nothing. */
		bool WasMade() const;

		/**
		 * Returns true if a picture was made for a key, or found not to be makeable or to show nothing, and that is the
		 * key.
		 */
		bool IsMadeFor(const FKey& Key) const;

		/** Returns true if the key that was asked for last is not one that a picture was made for. */
		bool IsWaiting() const;
	};

	/** What is known of the pictures, by the assets that they are of. */
	using FPictureMap = std::map<std::string, FPicture, std::less<>>;

	/**
	 * Returns the key of what a tile asks for as the editor is now: the state of the asset that its picture would be
	 * drawn from.
	 *
	 * @param Asked The key that the asset was last asked for with, whose changes by the editor are kept while a step
	 * of the history is open; null for an asset that is asked for the first time.
	 */
	static FKey MakeKey(const FEditor& Editor, const FRequest& Request, const FKey* Asked);

	/** Returns how many pixels a picture has; none if there is none. */
	static int64 CountPixels(const FPicture& Picture);

	/** Takes a picture's texture out of the root set and destroys it. */
	void GiveUp(FPicture& Picture);

	/**
	 * Gives up pictures that were not asked for in the frame that ended, those asked for longest ago first, until the
	 * pictures have no more pixels than the number or none is left to give up.
	 */
	void KeepWithinPixelCount();

	/** Gives every picture up. */
	void GiveUpAll();

	/** See the constructor. */
	int64 MaxKeptPixelCount = DefaultMaxKeptPixelCount;

	/**
	 * What shows the pictures, as the warning about one that cannot be made names it: "tile" for the tiles of the
	 * Content Browser, "editor" for the tabs of assets.
	 */
	std::string ShownIn;

	FPictureMap Pictures;

	/** How many pixels the pictures that are kept have together. */
	int64 KeptPixelCount = 0;

	/** The content directory that the pictures are of. */
	std::filesystem::path ContentDirectory;

	/** The number of the frame, which BeginFrame counts up. */
	int64 FrameNumber = 0;

	/** The place in the order of asking that the next key asked for gets. */
	int64 NextOrder = 0;

	/** How many pictures were made, or found not to be makeable, since none waited. */
	int32 MadeCount = 0;
};
