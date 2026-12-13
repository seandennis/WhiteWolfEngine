#pragma once

#include "CoreMinimal.h"

#include <string>
#include <string_view>
#include <vector>

/**
 * Gives a text field the keyboard without a click, for every part of the user interface that does so, and leaves the
 * mark of the keyboard hidden where it found it hidden (D-114).
 *
 * The mark of the keyboard is the frame that Dear ImGui draws around the item that Space and Enter press. The library
 * shows it from when it gives the keyboard to a field that code asked it for (ImGui::SetKeyboardFocusHere), and goes on
 * showing it once the field is done with, on whatever has the keyboard next, until the next click. While it is shown,
 * Space presses that, and is no longer the key of the viewport's gizmo (D-070). So a part that wants a field to have
 * the keyboard asks here, never the library itself, and releases what it asked once the field is done with, in the
 * frame in which it is, in whichever way that is. Once no part holds the keyboard, the mark is hidden again if it was
 * hidden when the first of them asked; where the user had shown it, it is left as it is then. Whatever showed the mark
 * while a part held the keyboard, the field or a key of the user's, as Tab between the fields of a window and the arrow
 * keys in a list, is undone with the field's, and so is a key that ends the hold and shows the mark in that frame, as
 * Tab out of the field of a name or Ctrl+Tab to a window beside the outliner.
 *
 * Several parts can hold the keyboard at once, as a window that has to be answered opens over a renaming or over the
 * Content Drawer: the mark is noted when the first of them asks, and hidden again, if it was hidden then, when the last
 * of them releases.
 *
 * There is one for each user interface (FUiFrame::KeyboardFocus), used on the main thread while a frame is laid out.
 */
class FUiKeyboardFocus
{
public:
	/**
	 * Has the library give the keyboard to the item that is laid out next, a text field, which it does in the next
	 * frame, wherever the keyboard is by then, and holds the keyboard for a part of the user interface until the part
	 * releases it. If no part holds it yet, whether the mark of the keyboard is shown now is noted.
	 *
	 * @param Holder What the part is called, as the title of its window or what the names of its items begin with,
	 * which it releases the keyboard with. A part that holds the keyboard already may ask again, as for the field of
	 * another entity's name, and still releases once.
	 */
	void Ask(std::string_view Holder);

	/**
	 * Gives up what a part asked for, once the field that it asked for is done with or will not be laid out again. Call
	 * it in the frame in which that happens, before the next frame, in which the library would give Space to the item
	 * that the mark is on. Once no part holds the keyboard, the mark is hidden if it was hidden when the first of them
	 * asked, and otherwise left as it is. Does nothing for a part that holds nothing, so that a part may release the
	 * keyboard in every frame in which it has no field.
	 *
	 * @param Holder What the part was called when it asked.
	 */
	void Release(std::string_view Holder);

private:
	/** The parts that asked for the keyboard and have not released it, once for each time they asked. */
	std::vector<std::string> Holders;

	/** True if the mark of the keyboard was shown when the first of the parts that hold the keyboard asked. */
	bool bWasMarkShown = false;
};
