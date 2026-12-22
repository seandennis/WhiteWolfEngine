#pragma once

#include "CoreMinimal.h"

#include "Ui/UiPlayAction.h"
#include "Viewport/ViewportDrop.h"

#include <optional>
#include <string>

/**
 * What one part of the user interface asks of another. Whoever is asked looks at the request when it is next laid
 * out, and takes it away.
 */
struct FUiRequests
{
	/**
	 * The entity whose row in the outliner is to turn into a text field for its name. It does not wait for the
	 * outliner: the panel takes it away in the frame in which it is laid out next, and begins the renaming only if its
	 * rows are laid out then, no window is open that has to be answered and no button of the mouse is down.
	 */
	std::optional<int64> EntityToRename;

	/**
	 * True if what was changed is to be saved, as the Save button of the toolbar asks: the materials that were
	 * changed, and then the scene, to its file or, if it has none yet, to one that the user is then asked for. The
	 * menu bar, which has the windows that ask, does it.
	 */
	bool bSave = false;

	/**
	 * True if the user is to be asked which project to work on, as the editor asks when it starts. The menu bar
	 * opens the window for it.
	 */
	bool bOpenProject = false;

	/**
	 * True if the user is to be asked for the name and the place of a project to make, as the window that opens
	 * projects asks for someone who has none yet. The menu bar opens the window for it.
	 */
	bool bNewProject = false;

	/**
	 * What the user asked of the game with a button of the toolbar. The menu bar carries it out at the start of the
	 * next frame, as it does what the shortcuts ask: the toolbar is laid out after the menu bar, and a game that began
	 * or stopped there would have the parts of the user interface that come after it lay out another scene than those
	 * that came before.
	 */
	std::optional<EUiPlayAction> PlayAction;

	/**
	 * The scene file that the user asked to open, as a double click on its tile in the Content Browser does: relative
	 * to the content directory. The menu bar opens it at the start of the next frame, unless a game exists then, and
	 * where it cannot be opened, opens the window that asks for a scene, which says why.
	 */
	std::optional<std::string> SceneToOpen;

	/**
	 * The asset whose editor the user asked for, as a double click on its tile in a view of the content does: its asset
	 * path. The editors of assets (FAssetEditors) open it, or bring its tab in front, when they are next laid out,
	 * which is in the next frame, unless another project has been opened or the default layout is loaded by then:
	 * what was asked for is then dropped with the tabs.
	 */
	std::optional<std::string> AssetToOpen;

	/**
	 * The asset that the Save of its tab asked to save. The menu bar saves it at the start of the next frame, unless a
	 * game exists then, and says in the Not Saved window what it could not write. Dropped while a window has to be
	 * answered.
	 */
	std::optional<std::string> AssetToSave;

	/**
	 * True if the Output Log is to be shown in front of the panels that share its place, and opened if it was closed,
	 * as a click on the problem that the status bar shows asks. The Output Log does it when it is next laid out.
	 */
	bool bShowOutputLog = false;

	// The folders of the project's content in which the user asked to import a file, to make a folder or to make a
	// material, as the Content Browser's Import button and the menu of a folder ask: relative to the content directory,
	// "" for its top. The menu bar opens the window for it at the start of the next frame.

	std::optional<std::string> ImportFolder;
	std::optional<std::string> NewFolderParent;
	std::optional<std::string> NewMaterialFolder;

	/**
	 * The entity that the user asked to make a prefab of, as Create Prefab... in the menu of its row in the outliner
	 * asks. The menu bar opens the window for it at the start of the next frame, unless a game exists then: a prefab is
	 * made of the scene being edited, which waits unchanged while a game plays, and a request of the frame before a
	 * game began is dropped.
	 */
	std::optional<int64> EntityToMakePrefabOf;

	/**
	 * What one of those windows made in the project's content, a file or a folder, relative to the content directory.
	 * One view of the content, laid out after the windows, goes to it and selects it in the same frame: the Content
	 * Drawer while it is open, and otherwise the Content Browser panel, also while it is not shown, which then shows it
	 * when it is next.
	 */
	std::optional<std::string> ContentToSelect;

	/**
	 * The file that was imported last of those dropped on a view of the content, relative to the content directory, in
	 * the frame in which the last of them is done (FImportQueue), before anything of the frame is laid out. Every view
	 * that shows its folder selects it, and none goes anywhere: the files may have been dropped on another folder, and
	 * the user may be doing something else by then. The user interface takes it away once the views have looked at it:
	 * in the frame it is made in, or in the first that is laid out after it where the import was done while the window
	 * is not drawn (FEditorUi::WorkWhileHidden).
	 */
	std::optional<std::string> ImportedToSelect;

	/**
	 * True if the Content Drawer is to open, or to close if it is open, as Ctrl+Space, its entry of the Window menu and
	 * Escape while it is open ask. The drawer does it when it is laid out, later in the same frame.
	 */
	bool bToggleContentDrawer = false;

	/**
	 * What letting go of the tile that is dragged would do where the mouse is on the viewport's picture, for the
	 * drag's tooltip: the viewport, which is laid out before the Content Browser, says it in every frame in which the
	 * tile is over the picture. Forgotten at the start of every frame.
	 */
	std::optional<FViewportDrop> ContentDrop;
};
