#pragma once

#include "CoreMinimal.h"

#include "Ui/ImGuiLibrary.h"
#include "Ui/PropertyChange.h"
#include "Ui/PropertyChangeStep.h"
#include "Ui/PropertyDefaults.h"
#include "Ui/PropertyEditor.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

class WAsset;
struct FUiFrame;

/**
 * The editors of single assets, each a tab of the main window: what a double click on the tile of a picture, an
 * environment, a material, a sound or a mesh in a view of the content opens (FUiRequests::AssetToOpen).
 *
 * A tab shows the picture of its asset (FAssetPictures), as large as the tab has room for up to a size, and beside or
 * below it the values that are saved with the asset, as the rows that the Details panel shows of a component
 * (FPropertyEditor). The values of a material that is a file of its own can be changed there, each change a step of
 * the history (Asset.SetProperty), and saved with the tab's button (Asset.Save), which writes the file where changes
 * are not saved or the file is gone and can be pressed whenever no game plays; those of an asset that is part of a
 * model are shown and cannot be changed, and a picture, an environment, a sound and a mesh have none. A sound's
 * picture is its waveform, below a line that says how long it is, its channels and its rate (FSoundFacts, D-128). While
 * a game plays, nothing is changed or saved.
 *
 * A new tab is docked where the viewport is, in front of it, and is then the user's to put anywhere a panel can go.
 * An asset has one tab: asked for again, it comes in front. The tab's file stays loaded while the tab is open
 * (FUiContent::HoldPackage), so that its asset is read once and its picture drawn from that; an asset that cannot be
 * loaded has a tab that says why, and is tried again when the content is read again. A tab keeps no pointer to its
 * asset, which may be collected and loaded anew between two frames.
 *
 * The tabs are no part of the layout that the editor remembers: none is open when the editor starts. They are closed
 * when another project is opened and when the default layout is loaded. Closing a tab asks nothing: what was changed
 * and not saved stays the editor's (FEditedAssets), and is saved by the tab opened again or with everything else.
 */
class FAssetEditors
{
public:
	/**
	 * Lays out the tab of every asset that has one, after giving the asset that was asked for its tab, and gives the
	 * commands for what the user did in them. Call it in every frame, after the space that the panels are docked in is
	 * laid out and before the viewport: what is typed in a tab reaches its asset before a press on the picture begins a
	 * step of its own.
	 *
	 * @param DockSpaceId The space that the panels are docked in, which a new tab is docked in the middle of.
	 */
	void Draw(FUiFrame& Frame, ImGuiID DockSpaceId);

private:
	/** The tab of one asset. */
	struct FTab
	{
		/** The asset, as its asset path. */
		std::string AssetPath;

		/** The file of that path, which is held loaded while the tab is open. */
		std::string File;

		/** What Dear ImGui knows the tab's window by, which begins with what the tab is called. */
		std::string WindowName;

		/** What the items of the tab are named below (FUiItems): "AssetEditor/<AssetPath>". */
		std::string ItemName;

		/** Why the asset could not be loaded when that was last tried. */
		std::string LoadError;

		/**
		 * The reading of the content after which loading the asset was last tried (FUiContent::GetReadCount): it is not
		 * tried again until the content is read again. Nothing until it is first tried.
		 */
		std::optional<int64> TriedReadCount;

		/** Set to false when the user closes the tab, with the button on it or a click of the middle button on it. */
		bool bIsOpen = true;

		/** True until the tab is first laid out, which docks it where the viewport is. */
		bool bIsNew = true;

		/** True if the tab is to come in front when it is next laid out, as one that is asked for again. */
		bool bComesInFront = false;
	};

	/**
	 * What the user asked for while the tabs were laid out, which is done once they all are: a command that changes an
	 * asset changes what the rows are laid out from.
	 */
	struct FPending
	{
		/** What was done to a property: of which asset, to which property, called what. */
		std::optional<FPropertyChange> Change;
		std::string ChangedAssetPath;
		std::string ChangedPropertyName;
		std::string ChangedPropertyLabel;

		/** The asset whose Save button was pressed. */
		std::optional<std::string> AssetToSave;
	};

	/**
	 * Gives an asset its tab, or has the one that it has come in front. A text that is no asset path is a fatal error:
	 * the views of the content ask by the paths of their tiles.
	 */
	void Open(const std::string& AssetPath);

	/** Lays out the window of a tab, and holds the tab's file loaded. */
	void DrawTab(FUiFrame& Frame, FTab& Tab, ImGuiID DockSpaceId);

	/**
	 * Returns the asset of a tab, which is loaded for it if it is not, once for each reading of the content: null, with
	 * the reason kept in the tab, if it cannot be.
	 */
	static WAsset* FindAsset(FUiFrame& Frame, FTab& Tab);

	/** Lays out what a tab shows of its asset: what it is, its picture and the rows of its values. */
	void DrawAsset(FUiFrame& Frame, const FTab& Tab, const WAsset& Asset);

	/**
	 * Lays out the lines above the picture: what the asset is and its path, and for an asset that the editor can
	 * change the button that saves it, or else, if it has values, why they cannot be changed; and for a sound how long
	 * it is, its channels and its rate.
	 */
	void DrawHeading(FUiFrame& Frame, const FTab& Tab, const WAsset& Asset, bool bHasValues);

	/**
	 * Lays out the picture of the asset in a square, once it is drawn: as large as fits the square, in its middle.
	 *
	 * @param Side How long the sides of the square are, in pixels of the surface.
	 */
	static void DrawPicture(FUiFrame& Frame, const FTab& Tab, float Side);

	/** Lays out the rows of the values that are saved with the asset, and notes what the user did to one. */
	void DrawValues(FUiFrame& Frame, const FTab& Tab, const WAsset& Asset);

	/** Does what the user asked for while the tabs were laid out. */
	void CarryOut(FUiFrame& Frame);

	/** The tabs, in the order in which they were opened. */
	std::vector<FTab> Tabs;

	/** The content directory of the project that the tabs' assets are of; empty while no project is open. */
	std::filesystem::path ContentDirectory;

	FPropertyEditor Properties;
	FPropertyDefaults Defaults;

	/** The step of the history that what a widget of a tab changes goes into. */
	FPropertyChangeStep ChangeStep;

	FPending Pending;
};
