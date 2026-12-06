#include "Ui/UiLayoutText.h"

#include <doctest/doctest.h>

#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <utility>

namespace
{
	/** Settings as the library writes them, for the tests that seal and open some. */
	constexpr std::string_view SomeSettings =
		"[Window][Viewport]\nPos=0,48\nSize=996,440\nCollapsed=0\nDockId=0x00000004,0\n\n[Docking][Data]\n";
}

TEST_SUITE("FUiLayoutText")
{
	TEST_CASE("A layout text is settings behind a line that says what they are, in which version, and their checksum")
	{
		// The checksums are those that the FNV-1a hash of 64 bits is published with: a layout that one build of the
		// editor wrote is opened by the next only for as long as these stay what they are.
		CHECK(FUiLayoutText::Seal("a") == "WhiteWolfEditorLayout 1 af63dc4c8601ec8c\na");
		CHECK(FUiLayoutText::Seal("foobar") == "WhiteWolfEditorLayout 1 85944171f73967e8\nfoobar");
		CHECK(FUiLayoutText::Seal("") == "WhiteWolfEditorLayout 1 cbf29ce484222325\n");
		// Sixteen digits, also where the first of them are zeros.
		CHECK(FUiLayoutText::Seal("Selected") == "WhiteWolfEditorLayout 1 00a84204340a1db4\nSelected");
	}

	TEST_CASE("The version of a layout text is the first")
	{
		CHECK(FUiLayoutText::FormatVersion == 1);
	}

	TEST_CASE("The settings of a text that was sealed are opened as they were, where they are in the text")
	{
		const std::string Text = FUiLayoutText::Seal(SomeSettings);
		std::string Error;

		const std::optional<std::string_view> Opened = FUiLayoutText::Open(Text, Error);

		INFO("Error: ", Error);
		REQUIRE(Opened.has_value());
		CHECK(*Opened == SomeSettings);
		CHECK(Opened->data() == Text.data() + (Text.size() - SomeSettings.size()));
		CHECK(Error.empty());
	}

	TEST_CASE("Settings of any bytes are sealed and opened as they were")
	{
		std::string Settings;
		SUBCASE("One character")
		{
			Settings = "a";
		}
		SUBCASE("Letters outside ASCII, as UTF-8")
		{
			Settings = "[Window][Caf\xC3\xA9]\nPos=1,2\n";
		}
		SUBCASE("Bytes that are no text")
		{
			Settings = "\xFF\xFE\x80 and a line\n";
		}
		SUBCASE("Line breaks of two characters")
		{
			Settings = "[Window][Viewport]\r\nPos=1,2\r\n";
		}
		SUBCASE("U+0000 in the middle")
		{
			Settings = std::string("Before") + '\0' + "After\n";
		}
		SUBCASE("A first line that looks like the line of a layout text")
		{
			Settings = "WhiteWolfEditorLayout 1 af63dc4c8601ec8c\na";
		}
		SUBCASE("Nothing but line breaks")
		{
			Settings = "\n\n";
		}
		SUBCASE("Settings whose checksum begins with zeros")
		{
			Settings = "Selected";
		}
		CAPTURE(Settings);
		const std::string Text = FUiLayoutText::Seal(Settings);
		std::string Error;

		const std::optional<std::string_view> Opened = FUiLayoutText::Open(Text, Error);

		INFO("Error: ", Error);
		REQUIRE(Opened.has_value());
		CHECK(*Opened == Settings);
	}

	TEST_CASE("Every change of the settings makes another checksum")
	{
		const std::string Sealed = FUiLayoutText::Seal(SomeSettings);
		std::string Changed(SomeSettings);
		SUBCASE("Another digit")
		{
			Changed[Changed.find("996")] = '8';
		}
		SUBCASE("Two characters the other way round")
		{
			std::swap(Changed[3], Changed[4]);
		}
		SUBCASE("A character more at the end")
		{
			Changed += '\n';
		}
		SUBCASE("A character less at the end")
		{
			Changed.pop_back();
		}
		REQUIRE(Changed != SomeSettings);

		const std::string SealedChanged = FUiLayoutText::Seal(Changed);

		// The first lines differ, and so the checksums: the word and the version are the same.
		CHECK(SealedChanged.substr(0, SealedChanged.find('\n')) != Sealed.substr(0, Sealed.find('\n')));
	}

	TEST_CASE("A text that is not as it was sealed is refused, with the reason")
	{
		std::string Text;
		std::string ExpectedError;
		SUBCASE("No text")
		{
			ExpectedError = "it does not begin as a layout of the editor's user interface does";
		}
		SUBCASE("Settings without a line before them")
		{
			Text = std::string(SomeSettings);
			ExpectedError = "it does not begin as a layout of the editor's user interface does";
		}
		SUBCASE("A first line that does not end")
		{
			Text = "WhiteWolfEditorLayout 1 cbf29ce484222325";
			ExpectedError = "it does not begin as a layout of the editor's user interface does";
		}
		SUBCASE("A first line of one word")
		{
			Text = "WhiteWolfEditorLayout\na";
			ExpectedError = "it does not begin as a layout of the editor's user interface does";
		}
		SUBCASE("A first line without a version")
		{
			Text = "WhiteWolfEditorLayout af63dc4c8601ec8c\na";
			ExpectedError = "it does not begin as a layout of the editor's user interface does";
		}
		SUBCASE("Another word")
		{
			Text = "WhiteWolfEditorSettings 1 af63dc4c8601ec8c\na";
			ExpectedError = "it does not begin as a layout of the editor's user interface does";
		}
		SUBCASE("The word in other capitals")
		{
			Text = "whitewolfeditorlayout 1 af63dc4c8601ec8c\na";
			ExpectedError = "it does not begin as a layout of the editor's user interface does";
		}
		SUBCASE("The word with something before it")
		{
			Text = " WhiteWolfEditorLayout 1 af63dc4c8601ec8c\na";
			ExpectedError = "it does not begin as a layout of the editor's user interface does";
		}
		SUBCASE("A version that is no number")
		{
			Text = "WhiteWolfEditorLayout one af63dc4c8601ec8c\na";
			ExpectedError = "it does not begin as a layout of the editor's user interface does";
		}
		SUBCASE("A version with a sign")
		{
			Text = "WhiteWolfEditorLayout -1 af63dc4c8601ec8c\na";
			ExpectedError = "it does not begin as a layout of the editor's user interface does";
		}
		SUBCASE("A version with something after its digits")
		{
			Text = "WhiteWolfEditorLayout 1.0 af63dc4c8601ec8c\na";
			ExpectedError = "it does not begin as a layout of the editor's user interface does";
		}
		SUBCASE("A version of no digits, between two spaces")
		{
			Text = "WhiteWolfEditorLayout  1 af63dc4c8601ec8c\na";
			ExpectedError = "it does not begin as a layout of the editor's user interface does";
		}
		SUBCASE("A version of more digits than a number holds")
		{
			Text = "WhiteWolfEditorLayout 99999999999999999999 af63dc4c8601ec8c\na";
			ExpectedError = "it does not begin as a layout of the editor's user interface does";
		}
		SUBCASE("The version with a zero before it, as it is never written")
		{
			Text = "WhiteWolfEditorLayout 01 af63dc4c8601ec8c\na";
			ExpectedError = "it does not begin as a layout of the editor's user interface does";
		}
		SUBCASE("A later version")
		{
			Text = "WhiteWolfEditorLayout 2 af63dc4c8601ec8c\na";
			ExpectedError = "it is of version 2 of the layout's format, and this editor reads version 1";
		}
		SUBCASE("A version before the first")
		{
			Text = "WhiteWolfEditorLayout 0 af63dc4c8601ec8c\na";
			ExpectedError = "it is of version 0 of the layout's format, and this editor reads version 1";
		}
		SUBCASE("Settings that were changed")
		{
			Text = "WhiteWolfEditorLayout 1 af63dc4c8601ec8c\nb";
			ExpectedError = "it is not as the editor wrote it";
		}
		SUBCASE("Settings that were cut short")
		{
			Text = "WhiteWolfEditorLayout 1 85944171f73967e8\nfooba";
			ExpectedError = "it is not as the editor wrote it";
		}
		SUBCASE("Settings with something after them")
		{
			Text = "WhiteWolfEditorLayout 1 af63dc4c8601ec8c\na\n";
			ExpectedError = "it is not as the editor wrote it";
		}
		SUBCASE("Settings that are gone")
		{
			Text = "WhiteWolfEditorLayout 1 af63dc4c8601ec8c\n";
			ExpectedError = "it is not as the editor wrote it";
		}
		SUBCASE("A checksum in capitals")
		{
			Text = "WhiteWolfEditorLayout 1 AF63DC4C8601EC8C\na";
			ExpectedError = "it is not as the editor wrote it";
		}
		SUBCASE("A checksum without its first digit")
		{
			Text = "WhiteWolfEditorLayout 1 f63dc4c8601ec8c\na";
			ExpectedError = "it is not as the editor wrote it";
		}
		SUBCASE("A checksum without the zeros that it begins with")
		{
			Text = "WhiteWolfEditorLayout 1 a84204340a1db4\nSelected";
			ExpectedError = "it is not as the editor wrote it";
		}
		SUBCASE("A checksum with something after it")
		{
			Text = "WhiteWolfEditorLayout 1 af63dc4c8601ec8c \na";
			ExpectedError = "it is not as the editor wrote it";
		}
		SUBCASE("No checksum")
		{
			Text = "WhiteWolfEditorLayout 1 \na";
			ExpectedError = "it is not as the editor wrote it";
		}
		SUBCASE("A first line that ends with two characters")
		{
			Text = "WhiteWolfEditorLayout 1 af63dc4c8601ec8c\r\na";
			ExpectedError = "it is not as the editor wrote it";
		}
		SUBCASE("No settings, sealed as they are")
		{
			Text = FUiLayoutText::Seal("");
			ExpectedError = "it holds no settings";
		}
		CAPTURE(Text);
		std::string Error;

		CHECK_FALSE(FUiLayoutText::Open(Text, Error).has_value());

		CHECK(Error == ExpectedError);
	}
}
