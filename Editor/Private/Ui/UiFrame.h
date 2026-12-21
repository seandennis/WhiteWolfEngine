#pragma once

#include "CoreMinimal.h"

class FEditor;
class FImportQueue;
class FInputState;
class FUiClipboard;
class FUiContent;
class FUiItems;
class FUiKeyboardFocus;
class FUiTextures;
class FUiThumbnails;
struct FUiDroppedFiles;
struct FUiRequests;
struct FUiStatistics;
struct FUiWorkspace;

/** What the parts of the user interface work with while a frame is laid out. */
struct FUiFrame
{
	/** The editor whose scene is shown, and which is given the commands that the widgets stand for. */
	FEditor& Editor;

	/** Where the items that have names are recorded. */
	FUiItems& Items;

	/** Where the pictures that widgets show are made known. */
	FUiTextures& Textures;

	FUiWorkspace& Workspace;

	/** What the parts of the user interface ask of one another. */
	FUiRequests& Requests;

	/** The content of the project, as the views of the Content Browser show it. */
	FUiContent& Content;

	/** The files that this frame takes as dropped on the window (FUiDroppedFiles), and whether something has. */
	FUiDroppedFiles& DroppedFiles;

	/** The files that were dropped on the Content Browser and wait to be imported, one in each frame. */
	FImportQueue& Imports;

	/** The pictures that the tiles of the Content Browser show, made one in each frame. */
	FUiThumbnails& Thumbnails;

	/**
	 * The pictures of the tabs of assets (FAssetEditors), kept apart from those of the tiles, which are of another
	 * size.
	 */
	FUiThumbnails& Previews;

	/** How much of some of its work the user interface has done, which the parts that do that work count. */
	FUiStatistics& Statistics;

	/** The clipboard that entities are copied to and pasted from. */
	FUiClipboard& Clipboard;

	/**
	 * What gives a text field the keyboard without a click, which a part asks instead of the library and releases once
	 * the field is done with, so that the mark of the keyboard is hidden again where it was hidden before.
	 */
	FUiKeyboardFocus& KeyboardFocus;

	/**
	 * The window's own input of the frame, as the window was given it, which the viewport gives a game (D-132): not
	 * what Dear ImGui has taken in, which the library takes in an order of its own and in part later (FUiInput).
	 */
	const FInputState& WindowInput;

	/**
	 * True if the viewport gave the game its keys and mouse in the frame that was laid out before: what the menu bar,
	 * which is laid out before the viewport, goes by for which of its keys it carries out.
	 */
	bool bIsGameFedFromViewport = false;

	/**
	 * True once the frame has put the panels where the default layout has them, which it does before it lays them out:
	 * what a panel keeps of how the user laid it out is then as it is to begin with.
	 */
	bool bHasNewDefaultLayout = false;

	/**
	 * True if the Content Drawer was open when the frame began: what the menu bar, which is laid out before the drawer,
	 * goes by for the keys that close it.
	 */
	bool bIsContentDrawerOpen = false;
};
