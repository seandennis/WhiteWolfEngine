#include "Ui/WholeNumberText.h"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <system_error>

namespace
{
	/** What a text of a whole number says, once it is known to be one. */
	struct FWholeNumberParts
	{
		/** The digits, after the minus sign if there is one: what std::from_chars reads, which takes no plus sign. */
		std::string_view Number;

		bool bHasMinusSign = false;
	};

	/** Returns the parts of the text of a whole number, or nothing if the text is none. */
	std::optional<FWholeNumberParts> FindParts(std::string_view Text)
	{
		constexpr std::string_view Blanks = " \t";
		const std::size_t Begin = Text.find_first_not_of(Blanks);
		if (Begin == std::string_view::npos)
		{
			return std::nullopt;
		}
		std::string_view Number = Text.substr(Begin, Text.find_last_not_of(Blanks) - Begin + 1);

		const bool bHasMinusSign = Number.starts_with('-');
		if (Number.starts_with('+'))
		{
			Number.remove_prefix(1);
		}
		const std::string_view Digits = bHasMinusSign ? Number.substr(1) : Number;
		const bool bIsWholeNumber = !Digits.empty() &&
			std::ranges::all_of(Digits, [](char Character) { return Character >= '0' && Character <= '9'; });
		if (!bIsWholeNumber)
		{
			return std::nullopt;
		}
		return FWholeNumberParts{Number, bHasMinusSign};
	}
}

std::optional<int64> FWholeNumberText::ReadSigned(std::string_view Text, int64 Lowest, int64 Highest)
{
	const std::optional<FWholeNumberParts> Parts = FindParts(Text);
	if (!Parts.has_value())
	{
		return std::nullopt;
	}

	int64 Number = 0;
	const std::string_view Characters = Parts->Number;
	const std::from_chars_result Result =
		std::from_chars(Characters.data(), Characters.data() + Characters.size(), Number);
	if (Result.ec == std::errc::result_out_of_range)
	{
		return Parts->bHasMinusSign ? Lowest : Highest;
	}
	return std::clamp(Number, Lowest, Highest);
}

std::optional<uint64> FWholeNumberText::ReadUnsigned(std::string_view Text, uint64 Highest)
{
	const std::optional<FWholeNumberParts> Parts = FindParts(Text);
	if (!Parts.has_value())
	{
		return std::nullopt;
	}
	if (Parts->bHasMinusSign)
	{
		return 0;
	}

	uint64 Number = 0;
	const std::string_view Digits = Parts->Number;
	const std::from_chars_result Result = std::from_chars(Digits.data(), Digits.data() + Digits.size(), Number);
	if (Result.ec == std::errc::result_out_of_range)
	{
		return Highest;
	}
	return std::min(Number, Highest);
}
