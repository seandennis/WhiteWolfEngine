#include "Core/Utf8.h"

#include "TestSupport/FatalErrorException.h"
#include "TestSupport/ScopedLogCapture.h"

#include <doctest/doctest.h>

#include <cstddef>
#include <initializer_list>
#include <limits>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>

namespace
{
	/** Returns the bytes that encode one character. */
	std::string Encode(char32_t Character)
	{
		std::string Text;
		FUtf8::AppendCharacter(Text, Character);
		return Text;
	}
}

TEST_SUITE("FUtf8")
{
	TEST_CASE("A character of the ASCII range is one byte, itself")
	{
		CHECK(Encode(U'A') == "A");
		CHECK(Encode(U'\x7F') == "\x7F");
		CHECK(Encode(U'\0') == std::string(1, '\0'));
	}

	TEST_CASE("Characters are encoded in two, three and four bytes, at both ends of each range")
	{
		CHECK(Encode(U'\x80') == "\xC2\x80");
		CHECK(Encode(U'\xE8') == "\xC3\xA8");
		CHECK(Encode(U'\x7FF') == "\xDF\xBF");

		CHECK(Encode(U'\x800') == "\xE0\xA0\x80");
		CHECK(Encode(U'\x20AC') == "\xE2\x82\xAC");
		CHECK(Encode(U'\xD7FF') == "\xED\x9F\xBF");
		CHECK(Encode(U'\xE000') == "\xEE\x80\x80");
		CHECK(Encode(U'\xFFFF') == "\xEF\xBF\xBF");

		CHECK(Encode(U'\x10000') == "\xF0\x90\x80\x80");
		CHECK(Encode(U'\x1F600') == "\xF0\x9F\x98\x80");
		CHECK(Encode(U'\x10FFFF') == "\xF4\x8F\xBF\xBF");
	}

	TEST_CASE("A character is appended to the text that is there")
	{
		std::string Text = "Caf";

		FUtf8::AppendCharacter(Text, U'\xE9');
		FUtf8::AppendCharacter(Text, U'!');

		CHECK(Text == "Caf\xC3\xA9!");
	}

	TEST_CASE("Halves of surrogate pairs and values past the last code point are not characters")
	{
		CHECK(FUtf8::IsCharacter(U'\0'));
		CHECK(FUtf8::IsCharacter(U'A'));
		CHECK(FUtf8::IsCharacter(U'\xD7FF'));
		CHECK_FALSE(FUtf8::IsCharacter(static_cast<char32_t>(0xD800)));
		CHECK_FALSE(FUtf8::IsCharacter(static_cast<char32_t>(0xDBFF)));
		CHECK_FALSE(FUtf8::IsCharacter(static_cast<char32_t>(0xDC00)));
		CHECK_FALSE(FUtf8::IsCharacter(static_cast<char32_t>(0xDFFF)));
		CHECK(FUtf8::IsCharacter(U'\xE000'));
		CHECK(FUtf8::IsCharacter(U'\x10FFFF'));
		CHECK_FALSE(FUtf8::IsCharacter(static_cast<char32_t>(0x110000)));
		CHECK_FALSE(FUtf8::IsCharacter(static_cast<char32_t>(0xFFFFFFFF)));
	}

	TEST_CASE("Appending a value that is not a character is a fatal error and leaves the text alone")
	{
		const FScopedLogCapture Capture;
		std::string Text = "Text";

		CHECK_THROWS_AS(FUtf8::AppendCharacter(Text, static_cast<char32_t>(0xD800)), FFatalErrorException);
		CHECK_THROWS_AS(FUtf8::AppendCharacter(Text, static_cast<char32_t>(0x110000)), FFatalErrorException);

		CHECK(Text == "Text");
	}

	TEST_CASE("ReadCharacter reads characters of one to four bytes, at both ends of each range, and moves past them")
	{
		for (const char32_t Character : {U'\0',
				 U'A',
				 U'\x7F',
				 U'\x80',
				 U'\x7FF',
				 U'\x800',
				 U'\xD7FF',
				 U'\xE000',
				 U'\xFFFD',
				 U'\xFFFF',
				 U'\x10000',
				 U'\x1F43A',
				 U'\x10FFFF'})
		{
			const std::string Text = "a" + Encode(Character) + "z";
			std::size_t Index = 1;

			const std::optional<char32_t> Read = FUtf8::ReadCharacter(Text, Index);

			INFO("Character: ", static_cast<uint32>(Character));
			CHECK(Read == Character);
			CHECK(Index == Text.size() - 1);
		}
	}

	TEST_CASE("ReadCharacter reads no character where the bytes are none, and moves past one byte")
	{
		for (const std::string_view Bytes : {
				 std::string_view("\x80"),
				 std::string_view("\xBF"),
				 // Cut short, at the end of the text and before a byte that does not follow.
				 std::string_view("\xC3"),
				 std::string_view("\xE2\x82"),
				 std::string_view("\xF0\x9F\x90"),
				 std::string_view("\xC3"
								  "A"),
				 std::string_view("\xE2\x82"
								  "A"),
				 // A byte that begins a character, where one was to follow.
				 std::string_view("\xC3\xC3\xA9"),
				 // Written with more bytes than the value needs.
				 std::string_view("\xC0\x80"),
				 std::string_view("\xC1\xBF"),
				 std::string_view("\xE0\x80\x80"),
				 std::string_view("\xE0\x9F\xBF"),
				 std::string_view("\xF0\x80\x80\x80"),
				 std::string_view("\xF0\x8F\xBF\xBF"),
				 // The halves of surrogate pairs, and values past U+10FFFF.
				 std::string_view("\xED\xA0\x80"),
				 std::string_view("\xED\xBF\xBF"),
				 std::string_view("\xF4\x90\x80\x80"),
				 std::string_view("\xF7\xBF\xBF\xBF"),
				 // Bytes that begin nothing.
				 std::string_view("\xF8\x88\x80\x80\x80"),
				 std::string_view("\xFE"),
				 std::string_view("\xFF"),
			 })
		{
			std::size_t Index = 0;

			const std::optional<char32_t> Read = FUtf8::ReadCharacter(Bytes, Index);

			INFO("Bytes: ", Bytes.size(), " beginning with ", static_cast<uint32>(static_cast<uint8>(Bytes.front())));
			CHECK_FALSE(Read.has_value());
			CHECK(Index == 1);
		}
	}

	TEST_CASE("ReadCharacter at the end of the text, or past it, is a fatal error")
	{
		const FScopedLogCapture Capture;

		for (const std::size_t Place : {std::size_t{3}, std::size_t{4}, std::numeric_limits<std::size_t>::max()})
		{
			std::size_t Index = Place;
			INFO("Index: ", Place);
			CHECK_THROWS_AS(FUtf8::ReadCharacter("abc", Index), FFatalErrorException);
		}
		for (const std::size_t Place : {std::size_t{0}, std::size_t{1}})
		{
			std::size_t Index = Place;
			INFO("Index: ", Place);
			CHECK_THROWS_AS(FUtf8::ReadCharacter("", Index), FFatalErrorException);
		}
	}

	TEST_CASE("IsValid is true of text in which every byte belongs to a whole character")
	{
		CHECK(FUtf8::IsValid(""));
		CHECK(FUtf8::IsValid("Caf\xC3\xA9 \xE5\x8B\x87 \xF0\x9F\x90\xBA"));
		CHECK(FUtf8::IsValid(std::string_view("a\0b", 3)));

		CHECK_FALSE(FUtf8::IsValid("Caf\xE9"));
		CHECK_FALSE(FUtf8::IsValid("\xC3"));
		CHECK_FALSE(FUtf8::IsValid("a\x80"
								   "b"));
		CHECK_FALSE(FUtf8::IsValid("\xED\xA0\x80"));
	}

	TEST_CASE("MakeValid puts the replacement character in the place of each byte that belongs to no character")
	{
		const std::string Replacement = Encode(FUtf8::ReplacementCharacter);

		CHECK(FUtf8::MakeValid("") == "");
		CHECK(FUtf8::MakeValid("Caf\xC3\xA9 \xF0\x9F\x90\xBA") == "Caf\xC3\xA9 \xF0\x9F\x90\xBA");
		CHECK(FUtf8::MakeValid("Caf\xE9!") == "Caf" + Replacement + "!");
		// A character cut short is a byte that begins it and a byte that follows nothing.
		CHECK(FUtf8::MakeValid("a\xE2\x82"
							   "b") == "a" + Replacement + Replacement + "b");
		CHECK(FUtf8::MakeValid("\xFF\xFE") == Replacement + Replacement);
		CHECK(FUtf8::IsValid(FUtf8::MakeValid("\xC0\x80\xED\xA0\x80\xF4\x90\x80\x80")));
	}

	TEST_CASE("MakeValidName puts the replacement character in the place of U+0000 too")
	{
		const std::string Replacement = Encode(FUtf8::ReplacementCharacter);

		CHECK(FUtf8::MakeValidName("") == "");
		CHECK(FUtf8::MakeValidName("Caf\xC3\xA9 \xF0\x9F\x90\xBA") == "Caf\xC3\xA9 \xF0\x9F\x90\xBA");
		CHECK(FUtf8::MakeValidName(std::string_view("a\0b", 3)) == "a" + Replacement + "b");
		CHECK(FUtf8::MakeValidName(std::string_view("Caf\xE9\0", 5)) == "Caf" + Replacement + Replacement);
	}

	TEST_CASE("FromUtf16 converts every character, of one unit or of a surrogate pair")
	{
		CHECK(FUtf8::FromUtf16(u"") == std::string());
		CHECK(FUtf8::FromUtf16(u"Caf\xE9 \x52C7") == "Caf\xC3\xA9 \xE5\x8B\x87");
		CHECK(FUtf8::FromUtf16(std::u16string_view(u"a\0b", 3)) == std::string("a\0b", 3));
		// The last units before and after the surrogates, and pairs at both ends of their range.
		CHECK(FUtf8::FromUtf16(u"\xD7FF\xE000\xFFFF") == "\xED\x9F\xBF\xEE\x80\x80\xEF\xBF\xBF");
		CHECK(FUtf8::FromUtf16(u"\U00010000") == "\xF0\x90\x80\x80");
		CHECK(FUtf8::FromUtf16(u"\U0001F43A") == "\xF0\x9F\x90\xBA");
		CHECK(FUtf8::FromUtf16(u"\U0010FFFF") == "\xF4\x8F\xBF\xBF");
	}

	TEST_CASE("FromUtf16 converts nothing of text with half of a surrogate pair without the other half")
	{
		const char16_t High = 0xD83D;
		const char16_t Low = 0xDC3A;
		for (const std::u16string& Text : {std::u16string{High},
				 std::u16string{Low},
				 std::u16string{u'a', High, u'b'},
				 std::u16string{u'a', Low, u'b'},
				 // The halves in the wrong order are two halves without the other, and so are two low halves.
				 std::u16string{Low, High},
				 std::u16string{Low, Low},
				 // Two high halves: the first has none after it, though the second has.
				 std::u16string{High, High, Low},
				 // The halves at both ends of their ranges, alone, and a low half where a pair would begin.
				 std::u16string{char16_t{0xD800}},
				 std::u16string{char16_t{0xDBFF}},
				 std::u16string{char16_t{0xDC00}},
				 std::u16string{char16_t{0xDFFF}},
				 std::u16string{char16_t{0xDC00}, char16_t{0xDC00}}})
		{
			INFO("Units: ", Text.size());
			CHECK_FALSE(FUtf8::FromUtf16(Text).has_value());
		}
	}

	TEST_CASE("FromUtf16Mended puts the replacement character in the place of each half without the other")
	{
		const std::string Replacement = Encode(FUtf8::ReplacementCharacter);
		const char16_t High = 0xD83D;
		const char16_t Low = 0xDC3A;

		CHECK(FUtf8::FromUtf16Mended(u"Caf\xE9 \U0001F43A") == "Caf\xC3\xA9 \xF0\x9F\x90\xBA");
		CHECK(FUtf8::FromUtf16Mended(std::u16string{u'a', High, u'b'}) == "a" + Replacement + "b");
		CHECK(FUtf8::FromUtf16Mended(std::u16string{Low, High}) == Replacement + Replacement);
		CHECK(FUtf8::FromUtf16Mended(std::u16string{High, High, Low}) == Replacement + "\xF0\x9F\x90\xBA");
		CHECK(FUtf8::FromUtf16Mended(std::u16string{u'a', High}) == "a" + Replacement);
		CHECK(FUtf8::FromUtf16Mended(std::u16string{u'a', char16_t{0xDFFF}}) == "a" + Replacement);
		CHECK(FUtf8::FromUtf16Mended(std::u16string{char16_t{0xDC00}, char16_t{0xDC00}}) == Replacement + Replacement);
	}

	TEST_CASE("ToUtf16 converts every character, to one unit or to a surrogate pair")
	{
		CHECK(FUtf8::ToUtf16("") == std::u16string());
		CHECK(FUtf8::ToUtf16("Caf\xC3\xA9 \xE5\x8B\x87") == u"Caf\xE9 \x52C7");
		CHECK(FUtf8::ToUtf16(std::string_view("a\0b", 3)) == std::u16string(u"a\0b", 3));
		// The last units before and after the surrogates, and pairs at both ends of their range.
		CHECK(FUtf8::ToUtf16("\xED\x9F\xBF\xEE\x80\x80\xEF\xBF\xBF") == u"\xD7FF\xE000\xFFFF");
		CHECK(FUtf8::ToUtf16("\xF0\x90\x80\x80") == u"\U00010000");
		CHECK(FUtf8::ToUtf16("\xF0\x9F\x90\xBA!") == u"\U0001F43A!");
		CHECK(FUtf8::ToUtf16("\xF4\x8F\xBF\xBF") == u"\U0010FFFF");
	}

	TEST_CASE("ToUtf16 converts nothing of text that is not UTF-8 throughout")
	{
		for (const std::string_view Text : {"Caf\xE9", "a\xE2\x82", "\xC0\x80", "\xED\xA0\x80", "\xF4\x90\x80\x80"})
		{
			CHECK_FALSE(FUtf8::ToUtf16(Text).has_value());
		}
	}
}
