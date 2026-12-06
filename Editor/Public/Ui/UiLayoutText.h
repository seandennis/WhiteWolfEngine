#pragma once

#include "CoreMinimal.h"

#include <optional>
#include <string>
#include <string_view>

/**
 * The text that the editor remembers a layout of its user interface as, from one run to the next: the settings that
 * the library which lays the user interface out writes of its windows, behind a first line that says what the text
 * is, which version of it, and a checksum of the settings:
 *
 *     WhiteWolfEditorLayout 1 2f6d0c9a41b7e358
 *     [Window][Viewport]
 *     Pos=0,48
 *     ...
 *
 * The library takes its settings back without looking at them much, and settings that it did not write itself can
 * stop it with a failed check, which ends the editor. So only a text that is exactly as Seal made it is opened: one
 * that was cut short, changed by hand or written by another version is refused, and the editor then starts with its
 * default layout. The checksum is the 64-bit FNV-1a hash of the bytes of the settings, as sixteen digits of base
 * sixteen in small letters. It keeps a mistake out, not a person who means to get one in.
 */
class FUiLayoutText
{
public:
	/** The version of the text that this build writes, and the only one that it opens. */
	static constexpr int32 FormatVersion = 1;

	/** Returns the layout text of settings: the settings behind the line that says what they are. */
	EDITOR_API static std::string Seal(std::string_view Settings);

	/**
	 * Returns the settings of a layout text.
	 *
	 * @param Text A layout text, which has to outlive what is returned.
	 * @param OutError Receives the reason on failure, as the end of a sentence: the text does not begin with the line
	 * of a layout text, is of another version, has no settings, or is not as it was written.
	 * @return The settings, which are a part of Text, or nothing on failure.
	 */
	EDITOR_API static std::optional<std::string_view> Open(std::string_view Text, std::string& OutError);
};
