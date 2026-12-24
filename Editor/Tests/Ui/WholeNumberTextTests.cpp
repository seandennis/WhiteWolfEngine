#include "Ui/WholeNumberText.h"

#include <doctest/doctest.h>

#include <array>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

namespace
{
	constexpr int64 LowestInt64 = std::numeric_limits<int64>::min();
	constexpr int64 HighestInt64 = std::numeric_limits<int64>::max();
	constexpr uint64 HighestUint64 = std::numeric_limits<uint64>::max();

	/** Reads a text for a type of 8 bits with a sign. */
	std::optional<int64> ReadInt8(std::string_view Text)
	{
		return FWholeNumberText::ReadSigned(Text, std::numeric_limits<int8>::min(), std::numeric_limits<int8>::max());
	}

	std::optional<int64> ReadInt64(std::string_view Text)
	{
		return FWholeNumberText::ReadSigned(Text, LowestInt64, HighestInt64);
	}

	std::optional<uint64> ReadUint64(std::string_view Text)
	{
		return FWholeNumberText::ReadUnsigned(Text, HighestUint64);
	}
}

TEST_SUITE("FWholeNumberText")
{
	TEST_CASE("A whole number is read with a sign, with blanks around it and to both ends of its type")
	{
		CHECK(ReadInt8("127") == 127);
		CHECK(ReadInt8("-128") == -128);
		CHECK(ReadInt64("9223372036854775807") == HighestInt64);
		CHECK(ReadInt64("-9223372036854775808") == LowestInt64);
		CHECK(ReadUint64("0") == 0);
		CHECK(ReadUint64("18446744073709551615") == HighestUint64);

		CHECK(ReadInt64("+5") == 5);
		CHECK(ReadInt64(" -7 ") == -7);
		CHECK(ReadInt64("\t12") == 12);
		CHECK(ReadInt64("007") == 7);
		CHECK(ReadInt64("-0") == 0);

		CHECK(ReadUint64("+5") == 5);
		CHECK(ReadUint64(" 7\t") == 7);
		CHECK(ReadUint64("\t12") == 12);
		CHECK(ReadUint64("007") == 7);
		CHECK(ReadUint64("-0") == 0);
	}

	TEST_CASE("A whole number beyond a bound is that bound")
	{
		CHECK(ReadInt8("128") == 127);
		CHECK(ReadInt8("-129") == -128);
		CHECK(ReadInt64("9223372036854775808") == HighestInt64);
		CHECK(ReadInt64("-9223372036854775809") == LowestInt64);

		constexpr uint64 HighestUint8 = std::numeric_limits<uint8>::max();
		CHECK(FWholeNumberText::ReadUnsigned("255", HighestUint8) == HighestUint8);
		CHECK(FWholeNumberText::ReadUnsigned("256", HighestUint8) == HighestUint8);
		CHECK(ReadUint64("18446744073709551616") == HighestUint64);
		CHECK(ReadUint64("-1") == 0);

		const std::string ThirtyDigits(30, '9');
		CHECK(ReadInt8(ThirtyDigits) == 127);
		CHECK(ReadInt8("-" + ThirtyDigits) == -128);
		CHECK(ReadInt64("+" + ThirtyDigits) == HighestInt64);
		CHECK(ReadInt64("-" + ThirtyDigits) == LowestInt64);
		CHECK(ReadUint64(ThirtyDigits) == HighestUint64);
		CHECK(ReadUint64("-" + ThirtyDigits) == 0);
	}

	TEST_CASE("A text that is no whole number is nothing")
	{
		// The last two are the digits U+0663 and U+FF17 of other scripts, as their bytes in UTF-8.
		constexpr std::array<std::string_view, 20> Texts = {"",
			" \t ",
			"+",
			"-",
			"++5",
			"--5",
			"+-5",
			"-+5",
			"- 5",
			"1 2",
			"2.9",
			"3.0",
			"1e3",
			"0x10",
			"7abc",
			"abc",
			"nan",
			"1,000",
			"\xD9\xA3",
			"\xEF\xBC\x97"};
		for (const std::string_view Text : Texts)
		{
			CAPTURE(std::string(Text));
			CHECK_FALSE(ReadInt64(Text).has_value());
			CHECK_FALSE(ReadUint64(Text).has_value());
		}
	}
}
