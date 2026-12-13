#include "Ui/UiKeyboardFocus.h"

#include "Ui/ImGuiLibrary.h"

namespace
{
	/**
	 * Returns true if the mark of the keyboard is shown as the user left it. The library says whether it could be seen
	 * as the frame began, on an item: the window of a field that asks appears in the frame in which it asks, and has
	 * taken the keyboard from that item by then. Escape over a window takes the keyboard from its item and leaves a
	 * mark that is on nothing, which cannot be seen. And whether the library still shows it now: a click in this frame
	 * hides it, and so does a part that released the keyboard earlier in the frame.
	 */
	bool IsMarkShown()
	{
		return ImGui::GetIO().NavVisible && ImGui::GetCurrentContext()->NavCursorVisible;
	}
}

void FUiKeyboardFocus::Ask(std::string_view Holder)
{
	ImGui::SetKeyboardFocusHere();
	// The mark as the user left it is what the first part finds. One that asks while another holds finds the mark that
	// the other's field has shown.
	if (Holders.empty())
	{
		bWasMarkShown = IsMarkShown();
	}
	Holders.emplace_back(Holder);
}

void FUiKeyboardFocus::Release(std::string_view Holder)
{
	const bool bWasHeld = std::erase(Holders, Holder) > 0;
	if (bWasHeld && Holders.empty() && !bWasMarkShown)
	{
		ImGui::SetNavCursorVisible(false);
	}
}
