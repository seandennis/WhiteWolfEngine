#include "Ui/UiText.h"

#include <algorithm>
#include <cstddef>

namespace
{
	// Names are ASCII as far as their structure goes; anything else is a letter like any other and is left alone.

	bool IsUpper(char Character)
	{
		return Character >= 'A' && Character <= 'Z';
	}

	bool IsLower(char Character)
	{
		return Character >= 'a' && Character <= 'z';
	}

	bool IsDigit(char Character)
	{
		return Character >= '0' && Character <= '9';
	}

	char ToLower(char Character)
	{
		return IsUpper(Character) ? static_cast<char>(Character - 'A' + 'a') : Character;
	}

	/** The letters that names of types begin with: object classes, other types, enums, interfaces and templates. */
	constexpr std::string_view TypePrefixes = "WFEIT";

	/**
	 * Returns true if a byte of UTF-8 text is the first of a character. A character may take several bytes, and
	 * all of them but the first have 10 as their two highest bits.
	 */
	bool BeginsCharacter(char Byte)
	{
		constexpr uint8 HighestBits = 0xC0;
		constexpr uint8 FollowingByteBits = 0x80;
		return (static_cast<uint8>(Byte) & HighestBits) != FollowingByteBits;
	}
}

std::string FUiText::SplitWords(std::string_view Name)
{
	std::string Words;
	Words.reserve(Name.size() + 8);
	for (std::size_t Index = 0; Index < Name.size(); ++Index)
	{
		const char Character = Name[Index];
		if (Character == '_')
		{
			Words.push_back(' ');
			continue;
		}

		if (Index > 0)
		{
			const char Previous = Name[Index - 1];
			const bool bIsFollowedByLower = Index + 1 < Name.size() && IsLower(Name[Index + 1]);

			// A capital begins a word after a small letter, and where a run of capitals or digits ends in a word
			// that goes on in small letters: the I of "HDRImage", the B of "Level2Boss".
			const bool bCapitalBeginsWord = IsUpper(Character) &&
				(IsLower(Previous) || ((IsUpper(Previous) || IsDigit(Previous)) && bIsFollowedByLower));
			// A number begins a word after a letter, and takes the capitals after it along: "Vector 3D".
			const bool bDigitBeginsWord = IsDigit(Character) && (IsLower(Previous) || IsUpper(Previous));
			if (bCapitalBeginsWord || bDigitBeginsWord)
			{
				Words.push_back(' ');
			}
		}
		Words.push_back(Character);
	}
	return Words;
}

std::string FUiText::MakePropertyLabel(std::string_view PropertyName)
{
	const bool bHasBooleanPrefix = PropertyName.size() >= 2 && PropertyName[0] == 'b' && IsUpper(PropertyName[1]);
	return SplitWords(bHasBooleanPrefix ? PropertyName.substr(1) : PropertyName);
}

std::string FUiText::MakeClassLabel(std::string_view ClassName)
{
	const bool bHasTypePrefix =
		ClassName.size() >= 2 && TypePrefixes.find(ClassName[0]) != std::string_view::npos && IsUpper(ClassName[1]);
	return SplitWords(bHasTypePrefix ? ClassName.substr(1) : ClassName);
}

bool FUiText::ContainsIgnoringCase(std::string_view Text, std::string_view Part)
{
	const auto Found = std::search(Text.begin(),
		Text.end(),
		Part.begin(),
		Part.end(),
		[](char Left, char Right) { return ToLower(Left) == ToLower(Right); });
	return Part.empty() || Found != Text.end();
}

std::string FUiText::FitEnd(std::string_view Text, float Width, const std::function<float(std::string_view)>& Measure)
{
	if (Measure(Text) <= Width)
	{
		return std::string(Text);
	}

	// Going from the left, the first end that fits is the longest one that does.
	for (std::size_t Start = 1; Start < Text.size(); ++Start)
	{
		if (BeginsCharacter(Text[Start]))
		{
			std::string Shortened(Ellipsis);
			Shortened += Text.substr(Start);
			if (Measure(Shortened) <= Width)
			{
				return Shortened;
			}
		}
	}
	return std::string(Ellipsis);
}

std::vector<std::string> FUiText::FitLines(
	std::string_view Text, float Width, int32 LineCount, const std::function<float(std::string_view)>& Measure)
{
	WW_CHECKF(LineCount >= 1, "A text cannot be shown on {} lines", LineCount);

	std::vector<std::string> Lines;
	std::string_view Rest = Text;

	// Where the next character of what is left begins, after the one that begins at Start: the places are those of the
	// rest, which shrinks with every line, and never beyond its end.
	const auto NextCharacter = [&Rest](std::size_t Start)
	{
		std::size_t Next = Start + 1;
		while (Next < Rest.size() && !BeginsCharacter(Rest[Next]))
		{
			++Next;
		}
		return std::min(Next, Rest.size());
	};

	while (!Rest.empty())
	{
		if (Measure(Rest) <= Width)
		{
			Lines.emplace_back(Rest);
			break;
		}

		const bool bIsLastLine = static_cast<int32>(Lines.size()) + 1 == LineCount;
		if (bIsLastLine)
		{
			// As much of the beginning as fits before the ellipsis, which is all that is left if nothing does.
			std::size_t Fitting = 0;
			for (std::size_t End = NextCharacter(0); End <= Rest.size(); End = NextCharacter(End))
			{
				std::string Shortened(Rest.substr(0, End));
				Shortened += Ellipsis;
				if (Measure(Shortened) > Width)
				{
					break;
				}
				Fitting = End;
				if (End == Rest.size())
				{
					break;
				}
			}
			// No space is shown before the ellipsis either.
			std::string_view Kept = Rest.substr(0, Fitting);
			while (!Kept.empty() && Kept.back() == ' ')
			{
				Kept.remove_suffix(1);
			}
			std::string LastLine(Kept);
			LastLine += Ellipsis;
			Lines.push_back(std::move(LastLine));
			break;
		}

		// The longest beginning that fits, at least one character, ended where a word ends if it holds one.
		std::size_t Fitting = NextCharacter(0);
		std::size_t WordEnd = 0;
		for (std::size_t End = Fitting; End < Rest.size(); End = NextCharacter(End))
		{
			if (Measure(Rest.substr(0, End)) > Width)
			{
				break;
			}
			Fitting = End;
			const char Last = Rest[End - 1];
			if (Last == ' ' || Last == '_' || Last == '-' || Last == '.')
			{
				WordEnd = End;
			}
		}
		const std::size_t LineEnd = WordEnd > 0 ? WordEnd : Fitting;
		std::string_view Line = Rest.substr(0, LineEnd);
		if (Line.size() > 1 && Line.back() == ' ')
		{
			Line.remove_suffix(1);
		}
		Lines.emplace_back(Line);
		Rest.remove_prefix(LineEnd);
	}
	return Lines;
}
