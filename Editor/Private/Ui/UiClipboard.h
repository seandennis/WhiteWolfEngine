#pragma once

#include "CoreMinimal.h"

#include <string>
#include <string_view>

class IClipboard;
struct ImGuiContext;

/**
 * The clipboard of the user interface: the one that it was given (FEditorUi::SetClipboard), or else a text of its
 * own that it keeps in memory, which no other program sees, so that a user interface that is given none, as in a
 * test, neither reads nor changes what the user has copied.
 *
 * Dear ImGui copies to it and pastes from it too, for its text fields (Attach): it is one clipboard, whatever is
 * copied and wherever.
 */
class FUiClipboard
{
public:
	FUiClipboard() = default;

	FUiClipboard(const FUiClipboard&) = delete;
	FUiClipboard& operator=(const FUiClipboard&) = delete;

	/**
	 * Has Dear ImGui copy to this clipboard and paste from it, in the context that is current. The context keeps a
	 * pointer to this clipboard, which has to stay where it is for as long as the context exists.
	 */
	void Attach();

	/** Sets the clipboard to copy to and paste from; null for the text that is kept here. */
	void SetClipboard(IClipboard* InClipboard);

	/** Returns the text that the clipboard holds, or no text if it holds none. */
	std::string GetText() const;

	/** Puts text on the clipboard, in the place of what it holds. */
	void SetText(std::string_view Text);

private:
	/** What Dear ImGui calls to paste: returns the text, which stays where it is until the next call. */
	static const char* ReadForLibrary(ImGuiContext* Context);

	/** What Dear ImGui calls to copy. */
	static void WriteForLibrary(ImGuiContext* Context, const char* Text);

	IClipboard* Clipboard = nullptr;

	/** What was copied while no clipboard was given. */
	std::string OwnText;

	/** The text that Dear ImGui was handed last, which it reads where it is. */
	std::string LibraryText;
};
