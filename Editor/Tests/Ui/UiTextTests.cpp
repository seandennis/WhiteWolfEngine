#include "Ui/UiText.h"

#include "TestSupport/ScopedLogCapture.h"

#include <doctest/doctest.h>

#include <ostream>
#include <string>
#include <string_view>
#include <vector>

namespace
{
	/** A measure for FitEnd under which every byte of a text is one wide. */
	float MeasureBytes(std::string_view Text)
	{
		return static_cast<float>(Text.size());
	}
}

TEST_SUITE("FUiText")
{
	TEST_CASE("SplitWords puts a space where a capital begins a word")
	{
		CHECK(FUiText::SplitWords("CastShadows") == "Cast Shadows");
		CHECK(FUiText::SplitWords("RelativeTransform") == "Relative Transform");
		CHECK(FUiText::SplitWords("metallicRoughnessTexture") == "metallic Roughness Texture");
		CHECK(FUiText::SplitWords("Intensity") == "Intensity");
	}

	TEST_CASE("SplitWords keeps a run of capitals together, and ends it where a word in small letters begins")
	{
		CHECK(FUiText::SplitWords("HDRImage") == "HDR Image");
		CHECK(FUiText::SplitWords("EntityID") == "Entity ID");
		CHECK(FUiText::SplitWords("UVScale") == "UV Scale");
		CHECK(FUiText::SplitWords("UV") == "UV");
		CHECK(FUiText::SplitWords("X") == "X");
	}

	TEST_CASE("SplitWords sets a number apart, with the capitals that belong to it")
	{
		CHECK(FUiText::SplitWords("Level2Boss") == "Level 2 Boss");
		CHECK(FUiText::SplitWords("Vector3D") == "Vector 3D");
		CHECK(FUiText::SplitWords("Slot12") == "Slot 12");
		CHECK(FUiText::SplitWords("2ndPass") == "2nd Pass");
	}

	TEST_CASE("SplitWords leaves alone what is words already, and what it has no rule for")
	{
		CHECK(FUiText::SplitWords("") == "");
		CHECK(FUiText::SplitWords("Point Light") == "Point Light");
		CHECK(FUiText::SplitWords("snake_case_name") == "snake case name");
		CHECK(FUiText::SplitWords("lowercase") == "lowercase");
		// Letters beyond A to Z are neither capitals nor small letters here: nothing is put between them.
		CHECK(FUiText::SplitWords("Größe") == "Größe");
	}

	TEST_CASE("MakePropertyLabel leaves out the b of a boolean")
	{
		CHECK(FUiText::MakePropertyLabel("bCastShadows") == "Cast Shadows");
		CHECK(FUiText::MakePropertyLabel("bVisible") == "Visible");
		CHECK(FUiText::MakePropertyLabel("BaseColor") == "Base Color");

		// A b is the prefix only before a capital.
		CHECK(FUiText::MakePropertyLabel("ballSpeed") == "ball Speed");
		CHECK(FUiText::MakePropertyLabel("b") == "b");
		CHECK(FUiText::MakePropertyLabel("") == "");
	}

	TEST_CASE("MakeClassLabel leaves out the letter that says what kind of type a class is")
	{
		CHECK(FUiText::MakeClassLabel("WPointLightComponent") == "Point Light Component");
		CHECK(FUiText::MakeClassLabel("WEntity") == "Entity");
		CHECK(FUiText::MakeClassLabel("FTransform") == "Transform");
		CHECK(FUiText::MakeClassLabel("WHDRImage") == "HDR Image");

		// A first letter is the prefix only before a capital, and only if it is one of the prefixes.
		CHECK(FUiText::MakeClassLabel("Widget") == "Widget");
		CHECK(FUiText::MakeClassLabel("XRayComponent") == "X Ray Component");
		CHECK(FUiText::MakeClassLabel("W") == "W");
		CHECK(FUiText::MakeClassLabel("") == "");
	}

	TEST_CASE("ContainsIgnoringCase finds a part whatever its capitals")
	{
		CHECK(FUiText::ContainsIgnoringCase("Point Light", "light"));
		CHECK(FUiText::ContainsIgnoringCase("Point Light", "POINT"));
		CHECK(FUiText::ContainsIgnoringCase("Point Light", "t L"));
		CHECK(FUiText::ContainsIgnoringCase("Point Light", "Point Light"));
		CHECK(FUiText::ContainsIgnoringCase("Point Light", ""));
		CHECK(FUiText::ContainsIgnoringCase("", ""));

		CHECK_FALSE(FUiText::ContainsIgnoringCase("Point Light", "Lights"));
		CHECK_FALSE(FUiText::ContainsIgnoringCase("Point Light", "PointLight"));
		CHECK_FALSE(FUiText::ContainsIgnoringCase("", "a"));
	}

	TEST_CASE("FitEnd returns a text that fits as it is")
	{
		CHECK(FUiText::FitEnd("C:/Games/Tetris", 15.0f, MeasureBytes) == "C:/Games/Tetris");
		CHECK(FUiText::FitEnd("C:/Games/Tetris", 400.0f, MeasureBytes) == "C:/Games/Tetris");
		CHECK(FUiText::FitEnd("", 0.0f, MeasureBytes) == "");
	}

	TEST_CASE("FitEnd keeps the longest end of a text that fits after the dots")
	{
		CHECK(FUiText::FitEnd("C:/Games/Tetris", 14.0f, MeasureBytes) == "...ames/Tetris");
		CHECK(FUiText::FitEnd("C:/Games/Tetris", 10.0f, MeasureBytes) == ".../Tetris");
		CHECK(FUiText::FitEnd("C:/Games/Tetris", 10.9f, MeasureBytes) == ".../Tetris");
		CHECK(FUiText::FitEnd("C:/Games/Tetris", 4.0f, MeasureBytes) == "...s");
	}

	TEST_CASE("FitEnd returns the dots alone where nothing fits beside them")
	{
		CHECK(FUiText::FitEnd("C:/Games/Tetris", 3.0f, MeasureBytes) == "...");
		CHECK(FUiText::FitEnd("C:/Games/Tetris", 0.0f, MeasureBytes) == "...");
		CHECK(FUiText::FitEnd("C:/Games/Tetris", -1.0f, MeasureBytes) == "...");
	}

	TEST_CASE("FitEnd leaves a character of several bytes out whole")
	{
		// "wxyz", then the letter e with an acute accent, which is two bytes in UTF-8, then "ab".
		const std::string Text = "wxyz\xC3\xA9"
								 "ab";

		// There is room for three bytes after the dots, and the last three are half of the accented letter and
		// "ab". Half a letter is no character: the letter is left out whole.
		CHECK(FUiText::FitEnd(Text, 6.0f, MeasureBytes) == "...ab");
		// With room for one more byte the letter is there whole.
		CHECK(FUiText::FitEnd(Text, 7.0f, MeasureBytes) ==
			"...\xC3\xA9"
			"ab");
	}

	TEST_CASE("FitEnd measures what it is about to return, dots and all")
	{
		// Every letter is one wide, and a dot is two.
		const auto MeasureWideDots = [](std::string_view Text)
		{
			float Width = 0.0f;
			for (const char Character : Text)
			{
				Width += Character == '.' ? 2.0f : 1.0f;
			}
			return Width;
		};

		// The three dots are six wide, which leaves room for six letters in twelve, not for nine.
		CHECK(FUiText::FitEnd("Projects/Tetris", 12.0f, MeasureWideDots) == "...Tetris");
		CHECK(FUiText::FitEnd("Projects/Tetris", 15.0f, MeasureWideDots) == "Projects/Tetris");
		// Where the dots alone are too wide, they are still what is returned.
		CHECK(FUiText::FitEnd("Projects/Tetris", 5.0f, MeasureWideDots) == "...");
	}

	TEST_CASE("FitLines returns a text that fits as one line, and no line for no text")
	{
		CHECK(FUiText::FitLines("Crate", 5.0f, 2, MeasureBytes) == std::vector<std::string>{"Crate"});
		CHECK(FUiText::FitLines("Crate", 40.0f, 2, MeasureBytes) == std::vector<std::string>{"Crate"});
		CHECK(FUiText::FitLines("", 10.0f, 2, MeasureBytes).empty());
	}

	TEST_CASE("FitLines ends a line after a space, an underscore, a hyphen or a period where it can")
	{
		// The space at which a line ends is not shown.
		CHECK(
			FUiText::FitLines("Big Red Crate", 8.0f, 2, MeasureBytes) == std::vector<std::string>{"Big Red", "Crate"});
		CHECK(
			FUiText::FitLines("Big_Red_Crate", 8.0f, 2, MeasureBytes) == std::vector<std::string>{"Big_Red_", "Crate"});
		CHECK(
			FUiText::FitLines("Big-Red-Crate", 8.0f, 2, MeasureBytes) == std::vector<std::string>{"Big-Red-", "Crate"});
		CHECK(
			FUiText::FitLines("Big.Red.Crate", 8.0f, 2, MeasureBytes) == std::vector<std::string>{"Big.Red.", "Crate"});
	}

	TEST_CASE("FitLines ends a line inside a word that has nowhere else to end")
	{
		CHECK(FUiText::FitLines("Woodenbarrel", 6.0f, 2, MeasureBytes) == std::vector<std::string>{"Wooden", "barrel"});
	}

	TEST_CASE("FitLines ends its last line in the dots where the text goes on")
	{
		CHECK(FUiText::FitLines("Big Red Crate Of Wood", 8.0f, 2, MeasureBytes) ==
			std::vector<std::string>{"Big Red", "Crate..."});
		CHECK(
			FUiText::FitLines("Big Red Crate Of Wood", 8.0f, 1, MeasureBytes) == std::vector<std::string>{"Big R..."});
		// Nor is a space shown before the dots.
		CHECK(FUiText::FitLines("Long Name", 8.0f, 1, MeasureBytes) == std::vector<std::string>{"Long..."});
	}

	TEST_CASE("FitLines gives a line one character where not even that fits, and its last line the dots alone")
	{
		CHECK(FUiText::FitLines("Crate", 0.0f, 3, MeasureBytes) == std::vector<std::string>{"C", "r", "..."});
	}

	TEST_CASE("FitLines leaves a character of several bytes on one line, whole")
	{
		// "ab", then the letter e with an acute accent, which is two bytes in UTF-8, then "cd".
		const std::string Text = "ab\xC3\xA9"
								 "cd";

		// Room for three bytes is not room for the accented letter after "ab".
		CHECK(FUiText::FitLines(Text, 3.0f, 2, MeasureBytes) == std::vector<std::string>{"ab", "..."});
		CHECK(FUiText::FitLines(Text, 4.0f, 2, MeasureBytes) == std::vector<std::string>{"ab\xC3\xA9", "cd"});
	}

	TEST_CASE("FitLines leaves characters of several bytes whole on every line, not only on the first")
	{
		// On the second line, before the dots, there is room for one byte, which is half the next letter.
		const std::string Accented = "ab\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9";
		CHECK(FUiText::FitLines(Accented, 4.0f, 2, MeasureBytes) == std::vector<std::string>{"ab\xC3\xA9", "..."});
		CHECK(FUiText::FitLines(Accented, 4.0f, 3, MeasureBytes) ==
			std::vector<std::string>{"ab\xC3\xA9", "\xC3\xA9\xC3\xA9", "\xC3\xA9"});

		// Where nothing fits, each line has one whole character: a face of four bytes, then a letter, then the dots.
		const std::string Face = "\xF0\x9F\x98\x80"
								 "ab";
		CHECK(
			FUiText::FitLines(Face, 0.0f, 3, MeasureBytes) == std::vector<std::string>{"\xF0\x9F\x98\x80", "a", "..."});
	}

	TEST_CASE("FitLines is a fatal error for no line at all")
	{
		const FScopedLogCapture Capture;

		CHECK_THROWS_AS(FUiText::FitLines("Crate", 10.0f, 0, MeasureBytes), FFatalErrorException);
	}
}
