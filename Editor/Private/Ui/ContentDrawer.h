#pragma once

#include "CoreMinimal.h"

#include "Ui/ContentBrowser.h"

struct FUiFrame;

/**
 * The Content Drawer: a view of the project's content (FContentBrowser) that comes up across the bottom of the main
 * window, over the panels and above the status bar, when it is asked for, with Ctrl+Space or from the Window menu
 * (FUiRequests::bToggleContentDrawer), wherever the Content Browser panel is and whether it is open or not (D-112).
 *
 * It is there for one thing to be done in it, and gone after. It opens with the keyboard in its search field, so
 * that what is typed next narrows what it shows. It closes when it is asked for again, with Escape once nothing in it
 * has a use for that key, as a list that is open or a field that is typed into has (the menu bar asks for both keys),
 * once a scene is asked for in it, which the menu bar then opens or says why it cannot, but not during a game, in
 * which no scene is opened and the drawer stays, and by itself once the keyboard is somewhere else: after a click on a
 * panel, a menu or a bar, and once a tile that was dragged out of it has been put down in the viewport, which then has
 * the keyboard. A list or a menu of its own leaves it open, and so does a window that has to be answered, as the one
 * that imports a file, after which the keyboard is back in it; while such a window is open, the drawer is neither
 * opened nor closed.
 *
 * The library gives the search field the keyboard a frame after the drawer opened, wherever the keyboard is by then,
 * and holds the field from then on, before whatever is laid out after it. A drawer that has lost the keyboard by
 * then, to a window that has to be answered and opened in that frame or to something that was pressed in it, or
 * beside which a button of the mouse went down in that frame, is closed again before its field is laid out, and takes
 * nothing back. A press on the drawer itself in that frame is lost to the field. And the library shows the mark of the
 * keyboard from when it gave the field the keyboard: a drawer that closes hides the mark again if it was hidden when
 * the drawer opened, so that Space is the viewport's key as before, and does not press what was used last in the
 * panel that has the keyboard next.
 *
 * Its view is its own: where it looks, what it is narrowed to and what is selected in it are not the panel's, and
 * stay while it is closed. While it is open, what a window made in the content is gone to and selected in it, and the
 * panel stays where it was.
 *
 * It is no panel: it is not docked, moved or sized, has no tab, and is no part of the layout that the editor
 * remembers, and neither is the width of its tree, which lasts as long as the user interface does, or until the
 * default layout is loaded. Its items are those of its view with the prefix "ContentDrawer", as
 * "ContentDrawer/Search" and "ContentDrawer/Tile/Sky.hdr", and "ContentDrawer" is the drawer itself.
 */
class FContentDrawer
{
public:
	/**
	 * What Dear ImGui knows the drawer's window by. The drawer shows no title: the name is what the list of windows
	 * calls it that Ctrl+Tab goes through.
	 */
	static constexpr const char* Title = "Content Drawer";

	/** Returns true if the drawer is open. */
	bool IsOpen() const;

	/**
	 * Opens the drawer, or closes it if it is open, if that was asked (FUiRequests::bToggleContentDrawer), lays it out
	 * while it is open, and closes it once the keyboard has gone elsewhere or a scene was asked for in it while no game
	 * plays. Call it in every frame, also while the drawer is closed: after the viewport, which says in the same frame
	 * what letting go of a tile that is dragged would do there, and before the Content Browser panel, which goes to
	 * what a window made only if the drawer has not.
	 */
	void Draw(FUiFrame& Frame);

private:
	/**
	 * Hides the mark of the keyboard if it was hidden when the drawer was last opened: how a drawer that closes leaves
	 * the mark, which the library has shown since it gave the drawer's search field the keyboard.
	 */
	void HideKeyboardMarkAgain() const;

	FContentBrowser Browser{"ContentDrawer"};

	bool bIsOpen = false;

	/**
	 * True if the drawer opened in the frame that was laid out last. The frame after it is the one in which the library
	 * gives the search field the keyboard.
	 */
	bool bHasOpened = false;

	/** True if the mark of the keyboard was shown when the drawer was last opened: closing the drawer then leaves it.
	 */
	bool bWasKeyboardMarkShown = false;
};
