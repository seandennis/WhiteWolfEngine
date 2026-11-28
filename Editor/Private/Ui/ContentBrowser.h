#pragma once

#include "CoreMinimal.h"

#include "Assets/ContentKind.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

struct FUiFrame;

/**
 * One view of a project's content, as the Content Browser panel shows it: a tree of places on the left, and on the
 * right the tiles of what the chosen place holds, its folders first and then its files, each in the order of their
 * paths (FUiContent).
 *
 * The places are the folders of the content, below the root "Content", and the files of assets that the engine has
 * built in, below the root "Engine". A double click on a tile goes into a folder, opens a model, or a file that the
 * engine has built in, as a place whose tiles are its assets, and opens a scene, which the menu bar does at the start
 * of the next frame (FUiRequests::SceneToOpen). A model is looked into then and only then, never because it is in
 * sight, because a model may be large (D-075).
 *
 * While the keyboard is in its tree or its tiles, which it is once the user clicks there, Delete, F2 and Ctrl+D are
 * the view's, and do nothing: they would act on what is selected in the scene, which the user does not look at then,
 * and assets cannot be deleted, renamed or copied yet.
 *
 * The view keeps its own place, and which of its tiles is selected: neither is part of the scene or of the editor.
 * Its items are named after the prefix it is made with: "<Prefix>/Tree/Content/Models" is the row of the folder
 * Models in the tree, "<Prefix>/Folder/Models" the tile of that folder, "<Prefix>/Tile/Models/Crate.glb" the tile of
 * a file, "<Prefix>/Tile/Engine/Shapes#Cube" the tile of an asset, and "<Prefix>/Tiles" the area of the tiles.
 */
class FContentBrowser
{
public:
	explicit FContentBrowser(std::string InItemPrefix);

	/** Lays the view out below what the window that is being laid out has already, and does what the user asked. */
	void Draw(FUiFrame& Frame);

private:
	/** Which of the two trees a place is in. */
	enum class ERoot : uint8
	{
		Content,
		Engine
	};

	/** Where the view looks: a folder of the content, or a file of several assets that is shown as a place. */
	struct FPlace
	{
		ERoot Root = ERoot::Content;

		/** A folder of the content, relative to it with forward slashes: "" for its top. */
		std::string Folder;

		/** A file of several assets, whose assets are the tiles; empty where the place is a folder. */
		std::string File;

		bool operator==(const FPlace& Other) const = default;
	};

	/** What a double click on a tile does. */
	enum class ETileOpening : uint8
	{
		Nothing,
		Folder,
		File,
		Scene
	};

	/** What a tile stands for. */
	struct FTile
	{
		/** The path of the folder, the file or the asset: what the tile is known by. */
		std::string Path;

		/** What the tile says. */
		std::string Name;

		/** What the tile is; nothing for a folder, and for a file of assets that the engine has built in. */
		std::optional<EContentKind> Kind;

		ETileOpening Opening = ETileOpening::Nothing;
	};

	/**
	 * What the user asked for while the view was laid out. It is done once the view is, because going to another
	 * place changes the tiles that are being laid out.
	 */
	struct FPending
	{
		std::optional<FPlace> PlaceToShow;
		std::optional<std::string> SceneToOpen;
		bool bRefresh = false;
	};

	/** Puts the view back at the top for another project, and at the nearest place there is for one that is gone. */
	void KeepPlaceValid(const FUiFrame& Frame);

	/** Lays out the row of buttons above the tree and the tiles. */
	void DrawToolbar(FUiFrame& Frame);

	/** Lays out the tree of places. */
	void DrawTree(FUiFrame& Frame);

	/** Lays out the row of a folder of the content in the tree and, if it is open, the rows of its folders. */
	void DrawFolderRow(FUiFrame& Frame, const std::string& Folder);

	/** Lays out the tiles of the place, or the line that says why there are none. */
	void DrawTiles(FUiFrame& Frame);

	/** Returns the tiles of the place, folders first; files of several assets are looked into here when opened. */
	std::vector<FTile> GatherTiles(FUiFrame& Frame, std::string& OutError);

	/** Lays out one tile at the cursor. */
	void DrawTile(FUiFrame& Frame, const FTile& Tile);

	/** Does what the user asked for while the view was laid out. */
	void CarryOut(FUiFrame& Frame);

	/** What the names of the view's items begin with. */
	std::string ItemPrefix;

	FPlace Place;

	/** The path of the tile that is selected; empty if none is. */
	std::string SelectedPath;

	/** True from the frame in which the place changed until the tree has been opened down to it. */
	bool bRevealPlace = false;

	/** The content directory that the place is in: for another one, or none, the view begins again at the top. */
	std::filesystem::path ShownContentDirectory;

	FPending Pending;
};
