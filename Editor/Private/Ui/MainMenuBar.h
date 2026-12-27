#pragma once

#include "CoreMinimal.h"

#include "Ui/Dialogs/CreatePrefabDialog.h"
#include "Ui/Dialogs/ImportDialog.h"
#include "Ui/Dialogs/NewFolderDialog.h"
#include "Ui/Dialogs/NewMaterialDialog.h"
#include "Ui/Dialogs/NewProjectDialog.h"
#include "Ui/Dialogs/NewScriptDialog.h"
#include "Ui/Dialogs/NotSavedDialog.h"
#include "Ui/Dialogs/OpenProjectDialog.h"
#include "Ui/Dialogs/OpenSceneDialog.h"
#include "Ui/Dialogs/PluginsDialog.h"
#include "Ui/Dialogs/SaveSceneDialog.h"

#include <string>

struct FUiFrame;

/**
 * The menu bar along the top of the editor's main window, and the keyboard shortcuts of its entries, which work
 * whether or not a menu is open. It has the windows that have to be answered, and opens them for its entries, for
 * its shortcuts and for what other parts of the user interface ask (FUiRequests).
 */
class FMainMenuBar
{
public:
	/** Lays out the menu bar and whatever window one of its entries has opened, and carries out the shortcuts. */
	void Draw(FUiFrame& Frame);

private:
	void DrawFileMenu(FUiFrame& Frame);
	void DrawEditMenu(FUiFrame& Frame);
	void DrawWindowMenu(FUiFrame& Frame);
	void DrawToolsMenu(FUiFrame& Frame);
	void DrawBuildMenu(FUiFrame& Frame);
	void DrawHelpMenu(FUiFrame& Frame);
	void DrawAboutWindow(FUiFrame& Frame);

	/**
	 * Saves what was changed: each material whose changes are not saved, and then the scene (SaveScene). If a
	 * material cannot be written, the user is told which and why, and the scene is saved when the window that says
	 * so is closed.
	 */
	void Save(FUiFrame& Frame);

	/**
	 * Saves the scene to its file. A scene that has no file yet, or that could not be saved to its file, has the
	 * user asked where to save it.
	 */
	void SaveScene(FUiFrame& Frame);

	/**
	 * Saves one asset, as the Save of its tab asks, and opens the window that says why if it could not be written,
	 * after which nothing more is saved.
	 */
	void SaveAsset(FUiFrame& Frame, const std::string& AssetPath);

	/** Set by Help > About: the window that says what the editor is opens in the same frame. */
	bool bWantsAboutWindow = false;

	/**
	 * True if the scene is saved once the Not Saved window is closed: the window was opened by Save, which saves the
	 * materials and then the scene, and not by the Save of an asset's tab.
	 */
	bool bSavesSceneAfterNotSaved = false;

	/** True while the Edit menu is open, from the frame in which it opened. */
	bool bIsEditMenuOpen = false;

	/**
	 * True if the clipboard held entities to paste when the Edit menu opened, which is what its Paste entry goes by
	 * for as long as the menu stays open.
	 */
	bool bCanPasteEntities = false;

	FNewProjectDialog NewProjectDialog;
	FOpenProjectDialog OpenProjectDialog;
	FSaveSceneDialog SaveSceneDialog;
	FOpenSceneDialog OpenSceneDialog;
	FNewMaterialDialog NewMaterialDialog;
	FCreatePrefabDialog CreatePrefabDialog;
	FNewFolderDialog NewFolderDialog;
	FImportDialog ImportDialog;
	FNotSavedDialog NotSavedDialog;
	FPluginsDialog PluginsDialog;
	FNewScriptDialog NewScriptDialog;
};
