#pragma once

#include "CoreMinimal.h"

#include <string>
#include <string_view>

/**
 * A clipboard that holds text: what the editor's user interface copies to and pastes from, once it is given one
 * (FEditorUi::SetClipboard).
 *
 * The editor's window gives its user interface the clipboard of the system, which every program of the user shares.
 * A test gives it one of its own, to look at what was copied and to say what is pasted, or none at all.
 */
class EDITOR_API IClipboard
{
public:
	virtual ~IClipboard() = default;

	/** Returns the text that the clipboard holds, as UTF-8: no text if it holds none, or something that is no text. */
	virtual std::string GetText() const = 0;

	/** Puts text on the clipboard, in the place of what it holds. */
	virtual void SetText(std::string_view Text) = 0;
};
