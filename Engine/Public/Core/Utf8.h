#pragma once

#include "CoreMinimal.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

/** Text in UTF-8, the encoding of every string in the engine. */
class FUtf8
{
public:
	/** The character that stands in for bytes that are no character, U+FFFD. */
	static constexpr char32_t ReplacementCharacter = U'\xFFFD';

	/**
	 * Returns true if a value is a character that text can hold: a Unicode code point, at most U+10FFFF, that is
	 * not one of the values U+D800 to U+DFFF, which UTF-16 uses for the two halves of a surrogate pair.
	 */
	static constexpr bool IsCharacter(char32_t Value)
	{
		const bool bIsSurrogate = Value >= 0xD800 && Value <= 0xDFFF;
		return Value <= 0x10FFFF && !bIsSurrogate;
	}

	/**
	 * Appends a character to text, as the one to four bytes that encode it.
	 *
	 * @param Character A character for which IsCharacter is true. Anything else is a fatal error.
	 */
	ENGINE_API static void AppendCharacter(std::string& Text, char32_t Character);

	/**
	 * Reads the character that begins at a place in text, and moves the place past it.
	 *
	 * @param Index The place: the index of a byte of the text, less than its size, or a fatal error. It is moved past
	 * the character, or past one byte where the bytes there are no character.
	 * @return The character, or nothing where the bytes are no whole character of UTF-8: a byte that begins none, a
	 * character cut short, one written with more bytes than it needs, a half of a surrogate pair, or a value past
	 * U+10FFFF.
	 */
	ENGINE_API static std::optional<char32_t> ReadCharacter(std::string_view Text, std::size_t& Index);

	/** Returns true if text is UTF-8 throughout: every byte of it belongs to a whole character. */
	ENGINE_API static bool IsValid(std::string_view Text);

	/**
	 * Returns text as UTF-8 throughout: the same text where it is, and otherwise with ReplacementCharacter in the place
	 * of each byte that belongs to no whole character.
	 */
	ENGINE_API static std::string MakeValid(std::string_view Text);

	/**
	 * Returns text as the name of a file can be: UTF-8 throughout, and without U+0000, at which the system would end
	 * the name. The text of MakeValid, with ReplacementCharacter also in the place of each U+0000.
	 */
	ENGINE_API static std::string MakeValidName(std::string_view Text);

	/**
	 * Returns text of UTF-16, as Windows keeps the names of files and the command line of a program, as UTF-8.
	 *
	 * @return The text, or nothing if it holds half of a surrogate pair without the other half beside it, which no
	 * text can hold and Windows lets a name hold.
	 */
	ENGINE_API static std::optional<std::string> FromUtf16(std::u16string_view Text);

	/**
	 * Returns text of UTF-16 as UTF-8, with ReplacementCharacter in the place of each half of a surrogate pair that has
	 * not the other half beside it. It never fails, and the text is then other text: for what is only shown.
	 */
	ENGINE_API static std::string FromUtf16Mended(std::u16string_view Text);

	/**
	 * Returns text of UTF-8 as UTF-16, which Windows takes text as: the opposite of FromUtf16.
	 *
	 * @return The text, or nothing if it is not UTF-8 throughout.
	 */
	ENGINE_API static std::optional<std::u16string> ToUtf16(std::string_view Text);
};
