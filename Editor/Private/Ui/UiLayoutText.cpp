#include "Ui/UiLayoutText.h"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

namespace
{
	/** The word that a layout text begins with. */
	constexpr std::string_view FormatName = "WhiteWolfEditorLayout";

	/** The numbers that the 64-bit FNV-1a hash starts from and multiplies by. */
	constexpr uint64 HashOffsetBasis = 0xCBF29CE484222325ULL;
	constexpr uint64 HashPrime = 0x100000001B3ULL;

	/** Returns the checksum of settings, as the first line of a layout text has it. */
	std::string MakeChecksum(std::string_view Settings)
	{
		uint64 Hash = HashOffsetBasis;
		for (const char Byte : Settings)
		{
			Hash ^= static_cast<uint8>(Byte);
			Hash *= HashPrime;
		}
		return std::format("{:016x}", Hash);
	}

	/**
	 * Returns the number that a text of digits and nothing else is, written as Seal writes a version, without a zero
	 * before it, or nothing for any other text.
	 */
	std::optional<int32> ParseVersion(std::string_view Text)
	{
		const auto IsDigit = [](char Character)
		{
			return Character >= '0' && Character <= '9';
		};
		const bool bHasLeadingZero = Text.size() > 1 && Text.front() == '0';
		if (Text.empty() || bHasLeadingZero || !std::ranges::all_of(Text, IsDigit))
		{
			return std::nullopt;
		}

		int32 Version = 0;
		const char* const End = Text.data() + Text.size();
		const std::from_chars_result Result = std::from_chars(Text.data(), End, Version);
		// A number of too many digits to be held is no version either.
		return Result.ec == std::errc() ? std::optional<int32>(Version) : std::nullopt;
	}
}

std::string FUiLayoutText::Seal(std::string_view Settings)
{
	return std::format("{} {} {}\n{}", FormatName, FormatVersion, MakeChecksum(Settings), Settings);
}

std::optional<std::string_view> FUiLayoutText::Open(std::string_view Text, std::string& OutError)
{
	// The first line is the word, the version and the checksum, with a space between them.
	const std::size_t LineEnd = Text.find('\n');
	const std::string_view Line = Text.substr(0, LineEnd);
	const std::size_t FirstSpace = Line.find(' ');
	const std::size_t SecondSpace = FirstSpace == std::string_view::npos ? FirstSpace : Line.find(' ', FirstSpace + 1);
	const bool bHasFirstLine = LineEnd != std::string_view::npos && SecondSpace != std::string_view::npos;
	const std::optional<int32> Version =
		bHasFirstLine ? ParseVersion(Line.substr(FirstSpace + 1, SecondSpace - FirstSpace - 1)) : std::nullopt;
	if (!Version.has_value() || Line.substr(0, FirstSpace) != FormatName)
	{
		OutError = "it does not begin as a layout of the editor's user interface does";
		return std::nullopt;
	}
	if (*Version != FormatVersion)
	{
		OutError = std::format(
			"it is of version {} of the layout's format, and this editor reads version {}", *Version, FormatVersion);
		return std::nullopt;
	}

	const std::string_view Settings = Text.substr(LineEnd + 1);
	if (Line.substr(SecondSpace + 1) != MakeChecksum(Settings))
	{
		OutError = "it is not as the editor wrote it";
		return std::nullopt;
	}
	if (Settings.empty())
	{
		OutError = "it holds no settings";
		return std::nullopt;
	}
	return Settings;
}
