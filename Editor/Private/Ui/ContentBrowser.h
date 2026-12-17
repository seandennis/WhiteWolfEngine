#pragma once

#include "CoreMinimal.h"

#include "Assets/ContentFilter.h"
#include "Assets/ContentIndex.h"
#include "Assets/ContentKind.h"
#include "Core/FileStamp.h"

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
 * engine has built in, as a place whose tiles are its assets, opens a scene, which the menu bar does at the start of
 * the next frame (FUiRequests::SceneToOpen), and opens the editor of a picture, an environment, a material, a sound or
 * a mesh in a tab of its own, which the editors of assets do in the next frame (FUiRequests::AssetToOpen): as the
 * second press comes up, and not if it dragged the tile away. A model is looked into then and only then, never because
 * it is in sight, because a model may be large (D-075).
 *
 * Above the tiles are a list of the kinds to show and a field to search with (FContentFilter, D-092). While they
 * narrow what is shown, the tiles are what matches, in the order of their paths and without folders: in a folder, the
 * files of it and of every folder below it; in a model, or a file that the engine has built in, its assets; and at the
 * top of Engine, the assets of the files that the engine has built in. A model that is not opened is not looked into.
 * A file that is opened by a double click is shown whole, also where a narrowing found it: the narrowing ends there.
 *
 * Import, above the tiles, imports a file into the folder that is shown, and a right click on a folder, in the tree or
 * as a tile, or beside the tiles of a folder, opens a menu that imports a file, makes a folder or makes a material in
 * it. The menu bar has the windows that ask for what is needed (FUiRequests); what they make, the view then goes to
 * and selects (FUiRequests::ContentToSelect), with the keyboard in its tiles. None of that is offered without a
 * project, at the top of Engine, in a file that is opened or for a folder whose path has a "#", in which no asset
 * path can name anything. While the menu is open, Delete, F2 and Ctrl+D do nothing, as in the tree and the tiles.
 *
 * Files dropped on the view from another program are imported, one in each frame (FImportQueue): into the folder whose
 * row or tile, or open menu, they are dropped on, and anywhere else on the view into the folder that is shown, by where
 * the mouse is, whatever list was open or field had the keyboard. Where there is no such folder, or no project, the
 * view says why it does not import them. Once they are, a view that shows the folder of the one imported last selects
 * it, and nothing moves for it, as in Explorer: the user said where the files go, and may be doing something else by
 * then.
 *
 * A tile of a kind of content, a model, a mesh, a picture, an environment, a material, a sound or a scene, is dragged
 * with the left button onto the picture of the viewport, which puts down what it is where it is let go of
 * (FViewportDrop, D-102). While it is held, a tooltip by the mouse names it, and over the picture says what letting go
 * of it there would do, or why nothing would be done. A tile that is held over a tab or a row of the tree opens
 * neither.
 *
 * While the keyboard is in its tree or its tiles, which it is once the user clicks there, Delete, F2 and Ctrl+D are
 * the view's, and do nothing: they would act on what is selected in the scene, which the user does not look at then,
 * and assets cannot be deleted, renamed or copied yet.
 *
 * The view keeps its own place, and which of its tiles is selected: neither is part of the scene or of the editor.
 * Its items are named after the prefix it is made with: "<Prefix>/Tree/Content/Models" is the row of the folder
 * Models in the tree, "<Prefix>/Folder/Models" the tile of that folder, "<Prefix>/Tile/Models/Crate.glb" the tile of
 * a file, "<Prefix>/Tile/Engine/Shapes#Cube" the tile of an asset, "<Prefix>/Tiles" the area of the tiles and
 * "<Prefix>/Tree" that of the tree, whose right edge is dragged to make it wider or narrower;
 * "<Prefix>/Search" is the field, "<Prefix>/Filters" the button that opens the list of kinds and
 * "<Prefix>/Filters/Pictures" a line of it, "<Prefix>/Import" the button that imports, and
 * "<Prefix>/Menu/New Folder..." an entry of the menu of a folder. "<Prefix>/Drag" is the name in the tooltip of the
 * tile that is dragged, "<Prefix>/Drag/Kind" its kind, "<Prefix>/Drag/Drop" its line that says what letting go of it
 * would do and "<Prefix>/Drag/Refused" its line that says why nothing would be done; the kind in the tile's own
 * tooltip is ".../Tooltip/Kind".
 */
class FContentBrowser
{
public:
	explicit FContentBrowser(std::string InItemPrefix);

	/** Lays the view out below what the window that is being laid out has already, and does what the user asked. */
	void Draw(FUiFrame& Frame);

	/**
	 * Goes to what a window made in the project's content, if one asks (FUiRequests::ContentToSelect): to its folder,
	 * shown whole, selects it, and gives the keyboard to the tiles when the view is next laid out. The request is
	 * taken: of several views, the one that is asked first goes there, and the others stay where they are. Call it in
	 * every frame in which the view is the one to go there, also while it is not laid out, so that what was made is
	 * shown whenever the view is next.
	 */
	void TakeMadeContent(FUiFrame& Frame);

	/**
	 * Selects the file that was imported last of what was dropped, if one was in this frame and the view shows its
	 * folder (FUiRequests::ImportedToSelect); nothing moves for it. The request is left for the other views, each of
	 * which may show that folder. Call it in every frame, also while the view is not laid out: a view that was not laid
	 * out since the project was opened shows the top of that project's content, and selects what went there.
	 */
	void SelectImported(const FUiFrame& Frame);

	/**
	 * Has the tree be as wide as it is to begin with from when the view is next laid out, whatever the user dragged it
	 * to, as the default layout has it. Where the view looks and what is selected in it stay.
	 */
	void ResetTreeWidth();

	/**
	 * Gives the keyboard to the field that narrows what is shown when the view is next laid out, with what the field
	 * holds selected, so that what is typed next takes its place. The field holds the keyboard under the prefix of the
	 * view's items (FUiKeyboardFocus::Ask): whoever calls this releases it under that prefix once the view is done
	 * with.
	 */
	void FocusSearch();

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
		Scene,

		/** Opens the editor of the asset in a tab of its own (FAssetEditors). */
		AssetEditor
	};

	/** What a tile stands for. */
	struct FTile
	{
		/** The path of the folder, the file or the asset: what the tile is known by. */
		std::string Path;

		/** What the tile says. */
		std::string Name;

		/**
		 * What the tile's tooltip names it, whole: the name of a folder, of a file with its ending, or the key of an
		 * asset of a file of several, which names it in its file.
		 */
		std::string WholeName;

		/** What the tile is; nothing for a folder, and for a file of assets that the engine has built in. */
		std::optional<EContentKind> Kind;

		ETileOpening Opening = ETileOpening::Nothing;

		/**
		 * The stamp of the file that the tile is of, as the content was read, which the tile asks for its picture
		 * with: of the model's file for an asset of a model. Empty for a folder and for what the engine has built in.
		 */
		FFileStamp FileStamp{};
	};

	/**
	 * What the user asked for while the view was laid out. It is done once the view is, because going to another
	 * place changes the tiles that are being laid out.
	 */
	struct FPending
	{
		std::optional<FPlace> PlaceToShow;
		std::optional<std::string> SceneToOpen;
		std::optional<std::string> AssetToOpen;
		bool bRefresh = false;

		/** True if the place to show is to be shown whole, as a file that is opened is. */
		bool bEndNarrowing = false;

		/**
		 * True if the tree is to open down to the place to show, which a tile went to: a row of the tree that went
		 * there is in sight already, and is opened and closed by the user.
		 */
		bool bRevealPlace = false;

		// The folders in which a file is to be imported, a folder or a material made, for the menu bar to ask about.

		std::optional<std::string> ImportFolder;
		std::optional<std::string> NewFolderParent;
		std::optional<std::string> NewMaterialFolder;
	};

	/** Puts the view back at the top for another project, and at the nearest place there is for one that is gone. */
	void KeepPlaceValid(const FUiFrame& Frame);

	/**
	 * Returns true if the place is a folder of a project's content which files can be imported into and made in: not
	 * one whose path has a "#", which no asset path can name anything in.
	 */
	bool IsFolderPlace(const FUiFrame& Frame) const;

	/**
	 * Lays out the menu that a right click on the item laid out last opens, for a folder of the content: New Folder...,
	 * New Material... and Import..., each in that folder. A folder whose path has a "#" has no menu.
	 *
	 * @param Folder The folder, relative to the content directory; "" for its top.
	 */
	void DrawFolderMenu(FUiFrame& Frame, const std::string& Folder);

	/** Lays out the entries of the menu of a folder, in a menu that is open. */
	void DrawFolderMenuEntries(FUiFrame& Frame, const std::string& Folder);

	/**
	 * Takes the files that were dropped in this frame, if nothing has and the item that was laid out last is under the
	 * mouse, whether or not a list is open, a field has the keyboard or the keyboard's mark is elsewhere (TakeDrop).
	 *
	 * @param Folder The folder of the content that the item is, or nothing for an item that is no such folder.
	 */
	static void TakeDropOnItem(FUiFrame& Frame, const std::optional<std::string>& Folder);

	/**
	 * Takes the files that were dropped in this frame: adds them to be imported into a folder of the project's content
	 * (FImportQueue), or, where they cannot go, says why with a warning.
	 *
	 * @param Folder The folder, relative to the content directory; nothing where there is no folder of the content to
	 * put them in, as at the top of Engine or in a file that is opened.
	 */
	static void TakeDrop(FUiFrame& Frame, const std::optional<std::string>& Folder);

	/** Lays out the row of buttons above the tree and the tiles. */
	void DrawToolbar(FUiFrame& Frame);

	/** Lays out the tree of places. */
	void DrawTree(FUiFrame& Frame);

	/** Lays out the row of a folder of the content in the tree and, if it is open, the rows of its folders. */
	void DrawFolderRow(FUiFrame& Frame, const std::string& Folder);

	/** Lays out the tiles of the place, or the line that says why there are none. */
	void DrawTiles(FUiFrame& Frame);

	/**
	 * Gathers the tiles of the place as the filter has them, and why some may be missing, unless they were gathered
	 * already for the content as it was read, the place and the filter. A file of several assets that is the place is
	 * looked into here, and so is each file that the engine has built in while a narrowing looks at the top of Engine.
	 */
	void GatherTiles(FUiFrame& Frame);

	/**
	 * Adds the tiles that the filter shows: of the files in the place and below it, of the assets of the file that is
	 * the place, or, at the top of Engine, of the assets of the files that the engine has built in.
	 */
	void GatherMatchingTiles(FUiFrame& Frame);

	/** Returns the tile of a file of the content. */
	static FTile MakeFileTile(const FContentIndex::FFile& File);

	/** Lays out one tile at the cursor. */
	void DrawTile(FUiFrame& Frame, const FTile& Tile);

	/**
	 * Makes the tile that was laid out last what a drag carries (FUiDraggedContent), once the left button that went
	 * down on it has moved the library's distance for a drag, selects it, and lays out the tooltip by the mouse that
	 * names it and says what letting go of it would do where the mouse is, as the viewport worked it out in this frame
	 * (FUiRequests::ContentDrop). A tile without a kind of content, as a folder is, is not dragged.
	 *
	 * @return True if the tile is dragged in this frame.
	 */
	bool DragTile(FUiFrame& Frame, const FTile& Tile);

	/** Does what the user asked for while the view was laid out. */
	void CarryOut(FUiFrame& Frame);

	/** What the names of the view's items begin with. */
	std::string ItemPrefix;

	FPlace Place;

	/** The path of the tile that is selected; empty if none is. */
	std::string SelectedPath;

	/**
	 * True from the frame in which a tile, or a window that made something, changed the place until the tree has been
	 * opened down to it.
	 */
	bool bRevealPlace = false;

	/** True from the frame in which a window made something until the tiles, which select it, have the keyboard. */
	bool bFocusTiles = false;

	/** True from when the tree is to be as wide as it is to begin with until the view is laid out with it so. */
	bool bResetTreeWidth = false;

	/** True from when the field that narrows what is shown is to get the keyboard until the view is laid out. */
	bool bFocusSearch = false;

	/** The content directory that the place is in: for another one, or none, the view begins again at the top. */
	std::filesystem::path ShownContentDirectory;

	/** What the user narrows what is shown to. */
	FContentFilter Filter;

	/**
	 * The tiles as they were gathered, why some may be missing, and what they were gathered for: the count of times
	 * that the content had been read, the place and the filter. They are gathered again when one of those changes,
	 * and not in every frame, because a large folder or a search of a large project has many. The content directory
	 * that they were gathered in tells the tiles of another project, which are shown from their top.
	 */
	std::vector<FTile> Tiles;
	std::string TilesError;
	int64 TilesReadCount = -1;
	FPlace TilesPlace;
	FContentFilter TilesFilter;
	std::filesystem::path TilesContentDirectory;

	FPending Pending;
};
