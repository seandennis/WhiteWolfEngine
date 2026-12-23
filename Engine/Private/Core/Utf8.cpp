#include "Core/Utf8.h"

namespace
{
	/** What becomes of half of a surrogate pair without the other half. */
	enum class ELoneHalf
	{
		/** The text is not converted. */
		Refuse,

		/** The half becomes the replacement character. */
		Replace,
	};

	/** Converts UTF-16 to UTF-8: see FUtf8::FromUtf16 and FUtf8::FromUtf16Mended. */
	std::optional<std::string> ConvertFromUtf16(std::u16string_view Text, ELoneHalf LoneHalf)
	{
		constexpr char32_t FirstHigh = 0xD800;
		constexpr char32_t FirstLow = 0xDC00;
		constexpr char32_t LastLow = 0xDFFF;
		std::string Result;
		Result.reserve(Text.size());
		for (std::size_t Index = 0; Index < Text.size(); ++Index)
		{
			const char32_t Unit = Text[Index];
			if (Unit < FirstHigh || Unit > LastLow)
			{
				FUtf8::AppendCharacter(Result, Unit);
				continue;
			}
			// A high half followed by a low one is a pair, which is one character past U+FFFF.
			const char32_t Next = Index + 1 < Text.size() ? Text[Index + 1] : U'\0';
			if (Unit < FirstLow && Next >= FirstLow && Next <= LastLow)
			{
				FUtf8::AppendCharacter(
					Result, static_cast<char32_t>(0x10000 + ((Unit - FirstHigh) << 10) + (Next - FirstLow)));
				++Index;
				continue;
			}
			if (LoneHalf == ELoneHalf::Refuse)
			{
				return std::nullopt;
			}
			FUtf8::AppendCharacter(Result, FUtf8::ReplacementCharacter);
		}
		return Result;
	}
}

void FUtf8::AppendCharacter(std::string& Text, char32_t Character)
{
	WW_CHECKF(IsCharacter(Character), "{:#x} is not a character", static_cast<uint32>(Character));

	const uint32 CodePoint = static_cast<uint32>(Character);
	if (CodePoint < 0x80)
	{
		Text.push_back(static_cast<char>(CodePoint));
	}
	else if (CodePoint < 0x800)
	{
		Text.push_back(static_cast<char>(0xC0 | (CodePoint >> 6)));
		Text.push_back(static_cast<char>(0x80 | (CodePoint & 0x3F)));
	}
	else if (CodePoint < 0x10000)
	{
		Text.push_back(static_cast<char>(0xE0 | (CodePoint >> 12)));
		Text.push_back(static_cast<char>(0x80 | ((CodePoint >> 6) & 0x3F)));
		Text.push_back(static_cast<char>(0x80 | (CodePoint & 0x3F)));
	}
	else
	{
		Text.push_back(static_cast<char>(0xF0 | (CodePoint >> 18)));
		Text.push_back(static_cast<char>(0x80 | ((CodePoint >> 12) & 0x3F)));
		Text.push_back(static_cast<char>(0x80 | ((CodePoint >> 6) & 0x3F)));
		Text.push_back(static_cast<char>(0x80 | (CodePoint & 0x3F)));
	}
}

std::optional<char32_t> FUtf8::ReadCharacter(std::string_view Text, std::size_t& Index)
{
	WW_CHECKF(Index < Text.size(), "there is no byte {} in text of {} bytes", Index, Text.size());

	// The first byte says how many follow it, and holds the highest bits of the value; each that follows begins
	// with the bits 10 and holds six more. A value is written with as few bytes as it needs.
	const uint32 First = static_cast<uint8>(Text[Index]);
	std::size_t FollowingCount = 0;
	uint32 Value = 0;
	uint32 Smallest = 0;
	if (First < 0x80)
	{
		++Index;
		return static_cast<char32_t>(First);
	}
	if ((First & 0xE0) == 0xC0)
	{
		FollowingCount = 1;
		Value = First & 0x1F;
		Smallest = 0x80;
	}
	else if ((First & 0xF0) == 0xE0)
	{
		FollowingCount = 2;
		Value = First & 0x0F;
		Smallest = 0x800;
	}
	else if ((First & 0xF8) == 0xF0)
	{
		FollowingCount = 3;
		Value = First & 0x07;
		Smallest = 0x10000;
	}
	else
	{
		++Index;
		return std::nullopt;
	}

	if (Text.size() - Index - 1 < FollowingCount)
	{
		++Index;
		return std::nullopt;
	}
	for (std::size_t Offset = 1; Offset <= FollowingCount; ++Offset)
	{
		const uint32 Following = static_cast<uint8>(Text[Index + Offset]);
		if ((Following & 0xC0) != 0x80)
		{
			++Index;
			return std::nullopt;
		}
		Value = (Value << 6) | (Following & 0x3F);
	}
	const char32_t Character = static_cast<char32_t>(Value);
	if (Value < Smallest || !IsCharacter(Character))
	{
		++Index;
		return std::nullopt;
	}
	Index += 1 + FollowingCount;
	return Character;
}

bool FUtf8::IsValid(std::string_view Text)
{
	for (std::size_t Index = 0; Index < Text.size();)
	{
		if (!ReadCharacter(Text, Index).has_value())
		{
			return false;
		}
	}
	return true;
}

std::string FUtf8::MakeValid(std::string_view Text)
{
	std::string Valid;
	Valid.reserve(Text.size());
	for (std::size_t Index = 0; Index < Text.size();)
	{
		const std::size_t Start = Index;
		if (ReadCharacter(Text, Index).has_value())
		{
			Valid.append(Text.substr(Start, Index - Start));
		}
		else
		{
			AppendCharacter(Valid, ReplacementCharacter);
		}
	}
	return Valid;
}

std::string FUtf8::MakeValidName(std::string_view Text)
{
	std::string Name;
	Name.reserve(Text.size());
	for (const char Character : MakeValid(Text))
	{
		if (Character == '\0')
		{
			AppendCharacter(Name, ReplacementCharacter);
		}
		else
		{
			Name.push_back(Character);
		}
	}
	return Name;
}

std::optional<std::string> FUtf8::FromUtf16(std::u16string_view Text)
{
	return ConvertFromUtf16(Text, ELoneHalf::Refuse);
}

std::string FUtf8::FromUtf16Mended(std::u16string_view Text)
{
	return *ConvertFromUtf16(Text, ELoneHalf::Replace);
}

std::optional<std::u16string> FUtf8::ToUtf16(std::string_view Text)
{
	constexpr uint32 FirstPaired = 0x10000;
	std::u16string Result;
	Result.reserve(Text.size());
	for (std::size_t Index = 0; Index < Text.size();)
	{
		const std::optional<char32_t> Character = ReadCharacter(Text, Index);
		if (!Character.has_value())
		{
			return std::nullopt;
		}
		const uint32 CodePoint = static_cast<uint32>(*Character);
		if (CodePoint < FirstPaired)
		{
			Result.push_back(static_cast<char16_t>(CodePoint));
			continue;
		}
		// Ten bits in each half of a surrogate pair, the high half first.
		const uint32 Bits = CodePoint - FirstPaired;
		Result.push_back(static_cast<char16_t>(0xD800 + (Bits >> 10)));
		Result.push_back(static_cast<char16_t>(0xDC00 + (Bits & 0x3FF)));
	}
	return Result;
}
