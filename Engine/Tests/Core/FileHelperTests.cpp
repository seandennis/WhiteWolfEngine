#include "Core/FileHelper.h"

#include "Core/Utf8.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "TestSupport/TestDirectoryListing.h"

#include <doctest/doctest.h>

#include <cstddef>
#include <filesystem>
#include <format>
#include <fstream>
#include <initializer_list>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

TEST_SUITE("FFileHelper")
{
	TEST_CASE("A saved string is loaded back byte for byte")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path Path = Directory.GetPath() / "Text.txt";
		// Line endings of both kinds, UTF-8 and a zero byte: none of them may be translated or cut off.
		const std::string Original =
			std::string("first line\nsecond line\r\ncaf\xC3\xA9\n") + std::string(1, '\0') + "binary";
		std::string Error;
		std::string Loaded;

		REQUIRE(FFileHelper::SaveStringToFile(Original, Path, Error));
		REQUIRE(FFileHelper::LoadFileToString(Path, Loaded, Error));

		CHECK(Loaded == Original);
		CHECK(Error.empty());
	}

	TEST_CASE("An empty string makes an empty file")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path Path = Directory.GetPath() / "Empty.txt";
		std::string Error;
		std::string Loaded = "not empty";

		REQUIRE(FFileHelper::SaveStringToFile("", Path, Error));
		REQUIRE(FFileHelper::LoadFileToString(Path, Loaded, Error));

		CHECK(Loaded.empty());
		CHECK(std::filesystem::file_size(Path) == 0);
	}

	TEST_CASE("Saving creates the directories of the path")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path Path = Directory.GetPath() / "Saved" / "Scenes" / "Level.json";
		std::string Error;

		REQUIRE(FFileHelper::SaveStringToFile("{}", Path, Error));

		CHECK(std::filesystem::is_regular_file(Path));
	}

	TEST_CASE("Saving replaces an existing file and leaves no temporary file behind")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path Path = Directory.GetPath() / "Text.txt";
		std::string Error;
		std::string Loaded;
		REQUIRE(FFileHelper::SaveStringToFile("a much longer first version", Path, Error));

		REQUIRE(FFileHelper::SaveStringToFile("second", Path, Error));
		REQUIRE(FFileHelper::LoadFileToString(Path, Loaded, Error));

		CHECK(Loaded == "second");
		CHECK(ListTestDirectory(Directory.GetPath()) == std::vector<std::string>{"Text.txt"});
	}

	TEST_CASE("Loading a file that does not exist fails, names the file and leaves the output unchanged")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path Path = Directory.GetPath() / "Missing.txt";
		std::string Error;
		std::string Loaded = "unchanged";

		CHECK_FALSE(FFileHelper::LoadFileToString(Path, Loaded, Error));

		CHECK(Loaded == "unchanged");
		CHECK(Error.find("Missing.txt") != std::string::npos);
	}

	TEST_CASE("Saving to a path that cannot be a file fails and names the path")
	{
		const FScopedTempDirectory Directory;
		// The target is an existing directory, which a file cannot replace.
		const std::filesystem::path Path = Directory.GetPath() / "Folder";
		std::filesystem::create_directory(Path);
		std::filesystem::create_directory(Path / "Inside");
		std::string Error;

		CHECK_FALSE(FFileHelper::SaveStringToFile("text", Path, Error));

		CHECK(Error.find("Folder") != std::string::npos);
		CHECK(std::filesystem::is_directory(Path));
		CHECK_FALSE(
			std::filesystem::exists(Directory.GetPath() / ("Folder" + std::string(FFileHelper::TemporaryFileSuffix))));
	}

	TEST_CASE("Saving is not kept from its temporary file by what has the name that a virus scanner gives its copies")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path Path = Directory.GetPath() / "Text.txt";
		std::string Error;
		REQUIRE(FFileHelper::SaveStringToFile("first", Path, Error));
		// A scanner may keep a copy of a file that a program changes under the file's name with ".tmp", which cannot be
		// opened for a moment (D-100): a folder of that name cannot be opened as a file either.
		std::filesystem::create_directory(Directory.GetPath() / "Text.txt.tmp");

		CHECK(FFileHelper::SaveStringToFile("second", Path, Error));

		std::string Loaded;
		REQUIRE(FFileHelper::LoadFileToString(Path, Loaded, Error));
		CHECK(Loaded == "second");
		CHECK_FALSE(std::filesystem::exists(
			Directory.GetPath() / ("Text.txt" + std::string(FFileHelper::TemporaryFileSuffix))));
	}

	TEST_CASE("A save that fails takes away the folders that it made for the file, and only those")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path There = Directory.GetPath() / "There";
		std::filesystem::create_directory(There);
		// No file system takes a name of 300 letters: the folders above such a name can be made, and it cannot.
		const std::string TooLong(300, 'a');
		std::string Error;

		SUBCASE("A file whose name no file system takes")
		{
			CHECK_FALSE(FFileHelper::SaveStringToFile("text", There / "Made" / "Deeper" / (TooLong + ".txt"), Error));
		}
		SUBCASE("A folder whose name no file system takes")
		{
			CHECK_FALSE(FFileHelper::SaveStringToFile("text", There / "Made" / TooLong / "File.txt", Error));
		}

		CHECK_FALSE(Error.empty());
		CHECK(std::filesystem::is_directory(There));
		CHECK_FALSE(std::filesystem::exists(There / "Made"));
	}

	TEST_CASE("HaveSameBytes tells files of the same bytes from files that differ anywhere, also in a later part")
	{
		const FScopedTempDirectory Directory;
		const auto Write = [&Directory](const std::string& Name, std::string_view Content)
		{
			const std::filesystem::path Path = Directory.GetPath() / Name;
			std::string Error;
			REQUIRE(FFileHelper::SaveStringToFile(Content, Path, Error));
			return Path;
		};
		// Longer than the 64 KiB that are read at a time, and not a whole number of them.
		std::string Bytes(200 * 1024 + 7, '\0');
		for (std::size_t Index = 0; Index < Bytes.size(); ++Index)
		{
			Bytes[Index] = static_cast<char>(Index % 251);
		}
		std::string FirstDiffers = Bytes;
		FirstDiffers.front() = static_cast<char>(FirstDiffers.front() + 1);
		std::string LastDiffers = Bytes;
		LastDiffers.back() = static_cast<char>(LastDiffers.back() + 1);
		const std::filesystem::path Original = Write("Original.bin", Bytes);

		CHECK(FFileHelper::HaveSameBytes(Original, Write("Copy.bin", Bytes)));
		CHECK(FFileHelper::HaveSameBytes(Original, Original));
		CHECK_FALSE(FFileHelper::HaveSameBytes(Original, Write("FirstDiffers.bin", FirstDiffers)));
		CHECK_FALSE(FFileHelper::HaveSameBytes(Original, Write("LastDiffers.bin", LastDiffers)));
		CHECK_FALSE(FFileHelper::HaveSameBytes(
			Original, Write("Shorter.bin", std::string_view(Bytes).substr(0, Bytes.size() - 1))));
		CHECK_FALSE(FFileHelper::HaveSameBytes(Original, Write("Longer.bin", Bytes + "x")));
		CHECK_FALSE(FFileHelper::HaveSameBytes(Write("LongerFirst.bin", Bytes + "x"), Original));

		// Two whole parts, which end where a part ends.
		const std::string WholeParts = Bytes.substr(0, 128 * 1024);
		std::string WholePartsDiffer = WholeParts;
		WholePartsDiffer.back() = static_cast<char>(WholePartsDiffer.back() + 1);
		const std::filesystem::path WholePartsPath = Write("WholeParts.bin", WholeParts);
		CHECK(FFileHelper::HaveSameBytes(WholePartsPath, Write("WholePartsCopy.bin", WholeParts)));
		CHECK_FALSE(FFileHelper::HaveSameBytes(WholePartsPath, Write("WholePartsDiffer.bin", WholePartsDiffer)));

		// Nothing.
		const std::filesystem::path Empty = Write("Empty.bin", "");
		CHECK(FFileHelper::HaveSameBytes(Empty, Write("EmptyCopy.bin", "")));
		CHECK_FALSE(FFileHelper::HaveSameBytes(Empty, Write("One.bin", "a")));
	}

	TEST_CASE("HaveSameBytes takes what cannot be read as a file to differ from every file, itself included")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path File = Directory.GetPath() / "File.txt";
		const std::filesystem::path Missing = Directory.GetPath() / "Missing.txt";
		const std::filesystem::path Folder = Directory.GetPath() / "Folder";
		std::string Error;
		REQUIRE(FFileHelper::SaveStringToFile("text", File, Error));
		std::filesystem::create_directory(Folder);

		CHECK_FALSE(FFileHelper::HaveSameBytes(File, Missing));
		CHECK_FALSE(FFileHelper::HaveSameBytes(Missing, File));
		CHECK_FALSE(FFileHelper::HaveSameBytes(Missing, Missing));
		CHECK_FALSE(FFileHelper::HaveSameBytes(File, Folder));
		CHECK_FALSE(FFileHelper::HaveSameBytes(Folder, Folder));
	}

	TEST_CASE("DescribeError gives the words of the operating system without what it ends them with")
	{
		// The numbers of a few errors that every system has: no such file, no permission, the file exists.
		for (const int Code : {2, 5, 13, 17})
		{
			CAPTURE(Code);
			const std::error_code Error(Code, std::system_category());
			const std::string Words = FFileHelper::DescribeError(Error);

			REQUIRE_FALSE(Words.empty());
			CHECK(Words.back() != '.');
			CHECK(Words.back() != ' ');
			CHECK(Words.back() != '\n');
			CHECK(Words.back() != '\r');
			// Nothing but its end is taken away.
			CHECK(Error.message().starts_with(Words));
		}
	}

	TEST_CASE("The reason why a file cannot be saved goes into a sentence: it does not end in a full stop")
	{
		const FScopedTempDirectory Directory;
		std::string Error;
		REQUIRE(FFileHelper::SaveStringToFile("text", Directory.GetPath() / "File", Error));

		// Below a file there is no room for another file.
		CHECK_FALSE(FFileHelper::SaveStringToFile("text", Directory.GetPath() / "File" / "Inside", Error));

		REQUIRE_FALSE(Error.empty());
		CHECK(Error.back() != '.');
		CHECK(Error.find("File") != std::string::npos);
	}

	TEST_CASE("IsSameNameIgnoringCase tells names apart by everything but the case of their letters")
	{
		CHECK(FFileHelper::IsSameNameIgnoringCase("Materials/Red.wwmaterial", "materials/RED.WWMATERIAL"));
		CHECK(FFileHelper::IsSameNameIgnoringCase("Red", "Red"));
		CHECK(FFileHelper::IsSameNameIgnoringCase("", ""));
		CHECK_FALSE(FFileHelper::IsSameNameIgnoringCase("Materials/Red.wwmaterial", "Materials/Rod.wwmaterial"));
		CHECK_FALSE(FFileHelper::IsSameNameIgnoringCase("Red", "Red "));
		CHECK_FALSE(FFileHelper::IsSameNameIgnoringCase("Red", "Reds"));
		CHECK_FALSE(FFileHelper::IsSameNameIgnoringCase("Red", ""));

		// Letters beyond A to Z have capitals too, as O with two dots: Windows does not tell those apart in the names
		// of files either, and elsewhere only A to Z are compared without their case.
		constexpr const char* CapitalOil = "\xC3\x96l";
		constexpr const char* SmallOil = "\xC3\xB6l";
#if defined(_WIN32)
		CHECK(FFileHelper::IsSameNameIgnoringCase(CapitalOil, SmallOil));
#else
		CHECK_FALSE(FFileHelper::IsSameNameIgnoringCase(CapitalOil, SmallOil));
#endif
	}

	TEST_CASE("FindWindowsDeviceName finds the names that Windows takes for devices, and no others")
	{
		struct FName
		{
			std::string Name;
			std::string Device;
		};
		const std::vector<FName> Devices = {
			{"CON", "CON"},
			{"PRN", "PRN"},
			{"AUX", "AUX"},
			{"NUL", "NUL"},
			// In any capitals.
			{"con", "CON"},
			{"Nul", "NUL"},
			// Followed by a period or a colon and anything, and with spaces after it.
			{"aux.png", "AUX"},
			{"NUL.tar.gz", "NUL"},
			{"nul.", "NUL"},
			{"NUL:", "NUL"},
			{"com1:", "COM1"},
			{"nul:stream", "NUL"},
			{"CON ", "CON"},
			{"con  .wwmaterial", "CON"},
			{"prn :x", "PRN"},
			// The ports, with one digit, which may be a superscript 1, 2 or 3.
			{"COM1", "COM1"},
			{"com9.wwmaterial", "COM9"},
			{"COM0", "COM0"},
			{"LPT1", "LPT1"},
			{"lpt0.txt", "LPT0"},
			{"COM\xC2\xB9", "COM\xC2\xB9"},
			{"com\xC2\xB2", "COM\xC2\xB2"},
			{"lpt\xC2\xB3.txt", "LPT\xC2\xB3"},
			// The two ends of the console, in capitals and in small letters.
			{"CONIN$", "CONIN$"},
			{"conin$", "CONIN$"},
			{"CONOUT$", "CONOUT$"},
			{"conout$.log", "CONOUT$"},
		};
		for (const FName& Name : Devices)
		{
			CAPTURE(Name.Name);
			const std::optional<std::string> Device = FFileHelper::FindWindowsDeviceName(Name.Name);
			REQUIRE(Device.has_value());
			CHECK(*Device == Name.Device);
		}

		// Names that only begin or end like a device's, or have one after a period, are names like any other.
		for (const char* const Name : {"",
				 ".",
				 "..",
				 ".CON",
				 "CO",
				 "CONSOLE",
				 "NULL",
				 "NUL1",
				 "ACON",
				 "A.CON",
				 "CON-1",
				 "AUX_",
				 "A:CON",
				 " CON",
				 "C ON",
				 "COM",
				 "COMA",
				 "COM10",
				 "COM1A",
				 "LPT",
				 "LPT12",
				 "PRN$",
				 "CONIN",
				 "CONOUT$$",
				 // Another character of Latin-1 after the letters, and a byte that is no character.
				 "COM\xC2\xB4",
				 "COM\xB9",
				 "Red.wwmaterial"})
		{
			CAPTURE(Name);
			CHECK_FALSE(FFileHelper::FindWindowsDeviceName(Name).has_value());
		}
	}

	TEST_CASE("IsFreeOfDeviceNames judges what making a path would make, and nothing that is there")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path Root = Directory.GetPath();
		std::ofstream(Root / "Notes.txt") << "Notes";
		struct FName
		{
			std::filesystem::path Path;
			std::string Name;
			std::string Device;
		};
		const std::vector<FName> Refused = {
			{Root / "NUL", "NUL", "NUL"},
			{Root / "aux.png", "aux.png", "AUX"},
			// A folder that is not there, below one that is not there either, and below a file.
			{Root / "con" / "Red.wwmaterial", "con", "CON"},
			{Root / "New" / "COM1" / "Brick.wwmaterial", "COM1", "COM1"},
			{Root / "Notes.txt" / "lpt9.png", "lpt9.png", "LPT9"},
			// Of two, the outermost.
			{Root / "Prn" / "Aux.txt", "Prn", "PRN"},
		};
		for (const FName& Name : Refused)
		{
			CAPTURE(FFileHelper::PathToUtf8(Name.Path));
			std::string Error;
			CHECK_FALSE(FFileHelper::IsFreeOfDeviceNames(Name.Path, Error));
			CHECK(Error ==
				std::format("the name \"{}\" is the device {} to Windows, which keeps no file or folder under it",
					Name.Name,
					Name.Device));
		}

		// Names that only begin like a device's are free, and so is the directory itself.
		std::string Error;
		CHECK(FFileHelper::IsFreeOfDeviceNames(Root / "Console.wwmaterial", Error));
		CHECK(FFileHelper::IsFreeOfDeviceNames(Root / "Null" / "Aux1.png", Error));
		CHECK(FFileHelper::IsFreeOfDeviceNames(Root, Error));

		// What is there under such a name was named by whoever made it, where the system keeps it at all: Windows 10
		// takes both names for devices, and makes neither, where Windows 11 and other systems make both.
		std::ofstream(Root / "nul.txt") << "Notes";
		std::error_code ErrorCode;
		if (std::filesystem::is_regular_file(Root / "nul.txt", ErrorCode))
		{
			CHECK(FFileHelper::IsFreeOfDeviceNames(Root / "nul.txt", Error));
		}
		std::filesystem::create_directory(Root / "Aux", ErrorCode);
		if (std::filesystem::is_directory(Root / "Aux", ErrorCode))
		{
			CHECK(FFileHelper::IsFreeOfDeviceNames(Root / "Aux", Error));
			CHECK(FFileHelper::IsFreeOfDeviceNames(Root / "Aux" / "Wood.png", Error));
			CHECK_FALSE(FFileHelper::IsFreeOfDeviceNames(Root / "Aux" / "Con" / "Wood.png", Error));
		}
	}

	TEST_CASE("SaveStringToFile writes no file and makes no folder under a name that Windows takes for a device")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path Path = Directory.GetPath() / "Levels" / "aux" / "Level.wwscene";
		std::string Error;

		CHECK_FALSE(FFileHelper::SaveStringToFile("Text", Path, Error));

		CHECK(Error ==
			std::format(
				"cannot write '{}': the name \"aux\" is the device AUX to Windows, which keeps no file or folder "
				"under it",
				FFileHelper::PathToUtf8(Path)));
		CHECK_FALSE(std::filesystem::exists(Directory.GetPath() / "Levels"));

		const std::filesystem::path File = Directory.GetPath() / "con.wwscene";
		CHECK_FALSE(FFileHelper::SaveStringToFile("Text", File, Error));
		std::error_code ErrorCode;
		CHECK_FALSE(std::filesystem::is_regular_file(File, ErrorCode));
	}

	TEST_CASE("SaveStringToFile writes over a file that is there under such a name, where the system keeps one")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path File = Directory.GetPath() / "nul.txt";
		std::ofstream(File) << "First";
		std::string Error;
		std::error_code ErrorCode;
		if (std::filesystem::is_regular_file(File, ErrorCode))
		{
			REQUIRE(FFileHelper::SaveStringToFile("Second", File, Error));
			std::string Loaded;
			REQUIRE(FFileHelper::LoadFileToString(File, Loaded, Error));
			CHECK(Loaded == "Second");
			// The temporary file beside it, which has the name of the device too, is gone.
			CHECK(ListTestDirectory(Directory.GetPath()) == std::vector<std::string>{"nul.txt"});
		}
		else
		{
			// Windows 10 takes the name for its null device, and keeps no file under it: nothing is written to that.
			CHECK_FALSE(FFileHelper::SaveStringToFile("Second", File, Error));
		}
	}

	TEST_CASE("PathToUtf8 returns the path as UTF-8 text")
	{
		const std::filesystem::path Path = std::filesystem::path(u8"Scènes") / "Level.json";

		const std::string Text = FFileHelper::PathToUtf8(Path);

		CHECK(Text.starts_with("Sc\xC3\xA8nes"));
		CHECK(Text.ends_with("Level.json"));
	}

	TEST_CASE("PathFromUtf8 returns the path that UTF-8 text names")
	{
		const std::filesystem::path Path = FFileHelper::PathFromUtf8("Sc\xC3\xA8nes/Level.json");

		CHECK(Path == std::filesystem::path(u8"Scènes") / "Level.json");
		CHECK(FFileHelper::PathFromUtf8("").empty());
	}

	TEST_CASE("PathFromUtf8 takes text that is not UTF-8 with the replacement character in the place of what is not")
	{
		CHECK(FFileHelper::PathFromUtf8("Wood\xFF.png") == FFileHelper::PathFromUtf8("Wood\xEF\xBF\xBD.png"));
		CHECK(FFileHelper::PathFromUtf8("Caf\xC3") == FFileHelper::PathFromUtf8("Caf\xEF\xBF\xBD"));
	}

	TEST_CASE("PathFromUtf8 takes U+0000, at which the system would end a name, as the replacement character")
	{
		const std::filesystem::path Path = FFileHelper::PathFromUtf8(std::string_view("Wood\0.png", 9));

		CHECK(Path == FFileHelper::PathFromUtf8("Wood\xEF\xBF\xBD.png"));
		CHECK(Path.native().find(std::filesystem::path::value_type{0}) == std::filesystem::path::string_type::npos);
	}

	TEST_CASE("PathToUtf8 makes text of every path, and ConvertPathToUtf8 only of a path that text can name exactly")
	{
		const std::filesystem::path Path = FFileHelper::PathFromUtf8("Sc\xC3\xA8nes/Level \xF0\x9F\x90\xBA.json");
		CHECK(FFileHelper::ConvertPathToUtf8(Path) == "Sc\xC3\xA8nes/Level \xF0\x9F\x90\xBA.json");
		CHECK(FFileHelper::ConvertPathToUtf8(std::filesystem::path()) == "");

		const std::string Replacement = "\xEF\xBF\xBD";
#if defined(_WIN32)
		// A name on Windows can hold half of a surrogate pair of UTF-16 without the other, which no text can.
		const wchar_t High = static_cast<wchar_t>(0xD83D);
		const wchar_t Low = static_cast<wchar_t>(0xDC3A);
		const std::filesystem::path Whole(std::wstring{L'a', High, Low, L'b'});
		CHECK(FFileHelper::PathToUtf8(Whole) ==
			"a\xF0\x9F\x90\xBA"
			"b");
		CHECK(FFileHelper::ConvertPathToUtf8(Whole) ==
			"a\xF0\x9F\x90\xBA"
			"b");
		for (const std::wstring& Name : {std::wstring{L'a', High},
				 std::wstring{L'a', High, L'b'},
				 std::wstring{L'a', Low, L'b'},
				 std::wstring{Low, High}})
		{
			const std::filesystem::path Unpaired(Name);
			const std::string Text = FFileHelper::PathToUtf8(Unpaired);
			CHECK(FUtf8::IsValid(Text));
			CHECK(Text.find(Replacement) != std::string::npos);
			CHECK_FALSE(FFileHelper::ConvertPathToUtf8(Unpaired).has_value());
		}
		CHECK(FFileHelper::PathToUtf8(std::filesystem::path(std::wstring{L'a', Low, L'b'})) == "a" + Replacement + "b");
#else
		// A name elsewhere can hold bytes that are not UTF-8.
		const std::filesystem::path Unpaired(std::string("Wood\xFF.png"));
		CHECK(FFileHelper::PathToUtf8(Unpaired) == "Wood" + Replacement + ".png");
		CHECK_FALSE(FFileHelper::ConvertPathToUtf8(Unpaired).has_value());
#endif
	}

	TEST_CASE("A path survives the round trip through UTF-8 text")
	{
		const std::filesystem::path Path = std::filesystem::path(u8"Szenen") / u8"Übung 日本.json";

		CHECK(FFileHelper::PathFromUtf8(FFileHelper::PathToUtf8(Path)) == Path);
	}
}
