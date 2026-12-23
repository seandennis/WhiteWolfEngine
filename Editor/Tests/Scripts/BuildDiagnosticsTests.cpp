#include "Scripts/BuildDiagnostics.h"

#include "Core/FileHelper.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "TestSupport/ScopedWorkingDirectory.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

namespace
{
	constexpr EBuildDiagnosticSeverity Error = EBuildDiagnosticSeverity::Error;
	constexpr EBuildDiagnosticSeverity Warning = EBuildDiagnosticSeverity::Warning;

	/** The directory of the project: letters of another language, a space and a bracket after it. */
#if defined(_WIN32)
	const std::string Project = "D:\\Games\\Башня [1]";
#else
	const std::string Project = "/Games/Башня [1]";
#endif

	/** The project file that MSBuild names at the end of a line, in the project's own folder. */
	const std::string ProjectSuffix = " [D:\\Games\\Башня [1]\\Intermediate\\Scripts\\Build\\WhiteWolfGame.vcxproj]";

	std::vector<FBuildDiagnostic> Parse(const std::string& Text)
	{
		return FBuildDiagnostics::Parse(Text, FFileHelper::PathFromUtf8(Project));
	}

	/** Reads a text that has to have one diagnostic. */
	FBuildDiagnostic ParseOne(const std::string& Text)
	{
		const std::vector<FBuildDiagnostic> Diagnostics = Parse(Text);
		INFO(Text);
		REQUIRE(Diagnostics.size() == 1);
		return Diagnostics.front();
	}

	/** Checks what a diagnostic holds, each part by itself, so that a failure says which is wrong. */
	void CheckDiagnostic(const FBuildDiagnostic& Diagnostic, const FBuildDiagnostic& Expected)
	{
		CHECK(Diagnostic.File == Expected.File);
		CHECK(Diagnostic.Line == Expected.Line);
		CHECK(Diagnostic.Column == Expected.Column);
		CHECK((Diagnostic.Severity == Expected.Severity));
		CHECK(Diagnostic.Code == Expected.Code);
		CHECK(Diagnostic.Message == Expected.Message);
	}
}

TEST_SUITE("FBuildDiagnostics")
{
	TEST_CASE("The messages of MSVC are read with and without a column")
	{
		CheckDiagnostic(ParseOne(Project + "\\Source\\Doors\\Big Door.cpp(5,11): error C2065: 'Open': undeclared: x"),
			{"Source/Doors/Big Door.cpp", 5, 11, Error, "C2065", "'Open': undeclared: x"});
		CheckDiagnostic(ParseOne(Project + "\\Source\\Дверь.h(12): warning C4100: 'Speed': not used"),
			{"Source/Дверь.h", 12, 0, Warning, "C4100", "'Speed': not used"});
		CheckDiagnostic(ParseOne(Project + "\\Source\\Door.cpp(1,10): fatal error C1083: Cannot open 'No.h'"),
			{"Source/Door.cpp", 1, 10, Error, "C1083", "Cannot open 'No.h'"});
	}

	TEST_CASE("The project that MSBuild names at the end of a line is no part of the message")
	{
		CheckDiagnostic(ParseOne(Project + "\\Source\\Door.cpp(7,1): error C2143: missing ';'" + ProjectSuffix),
			{"Source/Door.cpp", 7, 1, Error, "C2143", "missing ';'"});
		CheckDiagnostic(ParseOne("Door.cpp(7): error C2143: missing [Slot] [WhiteWolfGame.vcxproj]"),
			{"Door.cpp", 7, 0, Error, "C2143", "missing [Slot]"});
		// A bracket at the end that is the compiler's own stays.
		CHECK(ParseOne("Door.cpp(7): error C2143: missing [Slot]").Message == "missing [Slot]");
	}

	TEST_CASE("The messages of the linker name an object file or a library, or no file")
	{
		CheckDiagnostic(ParseOne("Door.obj : error LNK2019: unresolved \"void __cdecl Open(void)\"" + ProjectSuffix),
			{"Door.obj", 0, 0, Error, "LNK2019", "unresolved \"void __cdecl Open(void)\""});
		CheckDiagnostic(ParseOne("Doors.lib(Door.obj) : error LNK2005: Open already defined"),
			{"Doors.lib(Door.obj)", 0, 0, Error, "LNK2005", "Open already defined"});
		CheckDiagnostic(ParseOne("Doors.lib(1Door.obj) : error LNK2005: Open already defined"),
			{"Doors.lib(1Door.obj)", 0, 0, Error, "LNK2005", "Open already defined"});
		CheckDiagnostic(ParseOne(Project + "\\Intermediate\\WhiteWolfGame.dll : fatal error LNK1120: 1 unresolved"),
			{"Intermediate/WhiteWolfGame.dll", 0, 0, Error, "LNK1120", "1 unresolved"});
		CheckDiagnostic(ParseOne("LINK : fatal error LNK1104: cannot open file 'WhiteWolfGame.dll'"),
			{"", 0, 0, Error, "LNK1104", "cannot open file 'WhiteWolfGame.dll'"});
	}

	TEST_CASE("The messages of the header tool are read as it writes them and as MSBuild does")
	{
		const std::string Header = Project + "/Source/Door.h";
		const std::string Twice = "class WDoor is already declared at " + Header + "(8); class names must be unique";
		CheckDiagnostic(ParseOne(Header + "(4): error: class WDoor needs WW_DECLARE_CLASS"),
			{"Source/Door.h", 4, 0, Error, "", "class WDoor needs WW_DECLARE_CLASS"});
		CheckDiagnostic(ParseOne(Header + "(4): error : class WDoor needs WW_DECLARE_CLASS" + ProjectSuffix),
			{"Source/Door.h", 4, 0, Error, "", "class WDoor needs WW_DECLARE_CLASS"});
		CheckDiagnostic(
			ParseOne(Project + "/Source/Gate.h(9): error: " + Twice), {"Source/Gate.h", 9, 0, Error, "", Twice});
		CheckDiagnostic(ParseOne("error: cannot read 'D:/Door.h'"), {"", 0, 0, Error, "", "cannot read 'D:/Door.h'"});
		CheckDiagnostic(ParseOne("EXEC : error : cannot read 'D:/Door.h'" + ProjectSuffix),
			{"", 0, 0, Error, "", "cannot read 'D:/Door.h'"});
	}

	TEST_CASE("The messages of GCC and Clang are read, with the option that a warning belongs to")
	{
		CheckDiagnostic(ParseOne(Project + "/Source/Big Door.cpp:5:11: error: 'Open' was not declared"),
			{"Source/Big Door.cpp", 5, 11, Error, "", "'Open' was not declared"});
		CheckDiagnostic(ParseOne(Project + "/Source/Door.cpp:12:3: warning: unused 'Speed' [-Wunused-parameter]"),
			{"Source/Door.cpp", 12, 3, Warning, "-Wunused-parameter", "unused 'Speed'"});
		CheckDiagnostic(ParseOne(Project + "/Source/Door.cpp:12: error: no column"),
			{"Source/Door.cpp", 12, 0, Error, "", "no column"});
		CheckDiagnostic(ParseOne(Project + "/Source/Door.cpp:1:10: fatal error: No.h: No such file"),
			{"Source/Door.cpp", 1, 10, Error, "", "No.h: No such file"});
		CheckDiagnostic(
			ParseOne("collect2: error: ld returned 1 exit status"), {"", 0, 0, Error, "", "ld returned 1 exit status"});
	}

	TEST_CASE("The messages of CMake are read with the lines that they go on in")
	{
		const std::vector<FBuildDiagnostic> Diagnostics = Parse(R"(-- The compiler is MSVC
CMake Error at D:/Engine (new)/CMakeLists.txt:18 (message):
  The build of a game module needs
  WW_GAME_SOURCE_DIRECTORY.

  It is a whole path.
Call Stack (most recent call first):
  CMakeLists.txt:20 (include)


CMake Warning (dev) in CMakeLists.txt:
  A policy is not set.
CMake Error: The source directory does not exist.
CMake Generate step failed.
)");
		REQUIRE(Diagnostics.size() == 3);
		CheckDiagnostic(Diagnostics[0],
			{"D:/Engine (new)/CMakeLists.txt",
				18,
				0,
				Error,
				"",
				"The build of a game module needs WW_GAME_SOURCE_DIRECTORY. It is a whole path."});
		CheckDiagnostic(Diagnostics[1], {"CMakeLists.txt", 0, 0, Warning, "", "A policy is not set."});
		CheckDiagnostic(Diagnostics[2], {"", 0, 0, Error, "", "The source directory does not exist."});
	}

	TEST_CASE("A message of CMake that a build prints further to the right ends where its lines do")
	{
		const std::vector<FBuildDiagnostic> Diagnostics = Parse(R"(
  CMake Error at CMakeLists.txt:4 (message):
    No such directory.
  error : the configure failed
)");
		REQUIRE(Diagnostics.size() == 2);
		CheckDiagnostic(Diagnostics[0], {"CMakeLists.txt", 4, 0, Error, "", "No such directory."});
		CHECK(Diagnostics[1].Message == "the configure failed");
	}

	TEST_CASE("The messages of MSBuild and of the compiler's command line are read")
	{
		CheckDiagnostic(ParseOne("C:\\VC\\Microsoft.CppCommon.targets(254,5): error MSB8066: Custom build: code 1."),
			{"C:/VC/Microsoft.CppCommon.targets", 254, 5, Error, "MSB8066", "Custom build: code 1."});
		CheckDiagnostic(ParseOne("cl : Command line warning D9025: overriding '/W3' with '/W4'"),
			{"", 0, 0, Warning, "D9025", "overriding '/W3' with '/W4'"});
	}

	TEST_CASE("Lines that are no error and no warning are passed over")
	{
		CHECK(Parse("").empty());
		CHECK(Parse(R"(  Door.cpp
  error.cpp
-- Configuring incomplete, errors occurred!
Door.cpp(5,11): note: see the declaration of 'Open'
Door.cpp:5:11: note: declared here
  Door handling: error handling: done
0 errors
)")
				  .empty());
	}

	TEST_CASE("Notes and lines of source are passed over, also where what they show reads as an error")
	{
		const std::string Notes = "Door.cpp:5:11: note: in 'x: error: y'\n"
								  "D:\\Door.cpp(5,11): note: see 'x: error: y'\n"
								  "Door.cpp(5): note: 'x: warning: y'\n"
								  "Door.cpp(5): note : 'x: error: y'" +
			ProjectSuffix + "\nnote: 'x: error: y'\n";
		CHECK(Parse(Notes).empty());
		const std::string Source = "   12 |  Print(\"door: error: no\");\n"
								   "      |  ~~~~~ door: error: no\n"
								   "12345 | // x: warning: y\n";
		CHECK(Parse(Source).empty());

		// A failure that wrote nothing else still has an error.
		const std::vector<FBuildDiagnostic> Failed =
			FBuildDiagnostics::ParseFailure(1, Notes + Source, FFileHelper::PathFromUtf8(Project));
		REQUIRE(Failed.size() == 1);
		CHECK(Failed[0].Message.starts_with("the program ended with the exit code 1; the last that it wrote:\n"));
	}

	TEST_CASE("An error whose own text has a note or a bar in it is an error")
	{
		CheckDiagnostic(ParseOne("Door.cpp:5:11: error: x: note: y"), {"Door.cpp", 5, 11, Error, "", "x: note: y"});
		CheckDiagnostic(ParseOne("Door.cpp(5,11): error C1: 12 | x"), {"Door.cpp", 5, 11, Error, "C1", "12 | x"});
	}

	TEST_CASE("A message that is written twice is one, and two that differ in one part are two")
	{
		const std::string Line = "Door.cpp(5): error C2065: 'Open'\n";
		const std::vector<FBuildDiagnostic> Diagnostics = Parse(Line + "Door.cpp(6): error C2065: 'Open'\n" + Line);
		REQUIRE(Diagnostics.size() == 2);
		CHECK(Diagnostics[0].Line == 5);
		CHECK(Diagnostics[1].Line == 6);
	}

	TEST_CASE("A file inside the project is named from its directory and another whole")
	{
		CHECK(ParseOne(Project + "\\Source\\Doors\\..\\Door.cpp(5): error C1: x").File == "Source/Door.cpp");
		// A folder whose name only begins as the project's does is another.
		CHECK(ParseOne("D:\\Games\\Башня [1]2\\Door.cpp(5): error C1: x").File == "D:/Games/Башня [1]2/Door.cpp");
		CHECK(ParseOne("Door.cpp(5): error C1: x").File == "Door.cpp");
#if defined(_WIN32)
		CHECK(ParseOne("d:\\games\\башня [1]\\source\\Door.cpp(5): error C1: x").File == "source/Door.cpp");
#endif
	}

	TEST_CASE("The directory of a project that is given by a relative path is taken by its whole one")
	{
		const FScopedTempDirectory Directory;
		const FScopedWorkingDirectory WorkingDirectory(Directory.GetPath());
		const std::string File = FFileHelper::PathToUtf8(std::filesystem::current_path() / "Tower/Source/Door.cpp");

		const std::vector<FBuildDiagnostic> Diagnostics =
			FBuildDiagnostics::Parse(File + ":5:1: error: x", std::filesystem::path("Tower"));

		REQUIRE(Diagnostics.size() == 1);
		CHECK(Diagnostics[0].File == "Source/Door.cpp");
	}

	TEST_CASE(
		"A byte order mark, line ends of Windows and bytes that are no text do not keep a message from being read")
	{
		CheckDiagnostic(ParseOne("\xEF\xBB\xBF"
								 "Door.cpp(5): error C1: x\r\n"),
			{"Door.cpp", 5, 0, Error, "C1", "x"});
		CHECK(ParseOne("Door.cpp(5): error C1: '\xC4'\r\n").Message == "'\xEF\xBF\xBD'");
	}

	TEST_CASE("A line number that is too large is no line number")
	{
		const FBuildDiagnostic Diagnostic = ParseOne("Door.cpp(99999999999): error C1: x");
		CHECK(Diagnostic.Line == 0);
		CHECK(Diagnostic.File == "Door.cpp(99999999999)");
	}

	TEST_CASE("A failure without an error in its log is one, with its exit code and the last lines of the log")
	{
		std::string Log = "\xEF\xBB\xBF";
		for (int32 Line = 1; Line <= 12; ++Line)
		{
			Log += "line " + std::to_string(Line) + "\r\n\r\n";
		}
		const std::vector<FBuildDiagnostic> Diagnostics =
			FBuildDiagnostics::ParseFailure(3, Log, FFileHelper::PathFromUtf8(Project));

		REQUIRE(Diagnostics.size() == 1);
		CheckDiagnostic(Diagnostics[0],
			{"",
				0,
				0,
				Error,
				"",
				"the program ended with the exit code 3; the last that it wrote:\n"
				"line 3\nline 4\nline 5\nline 6\nline 7\nline 8\nline 9\nline 10\nline 11\nline 12"});
		CHECK(FBuildDiagnostics::MakeFailure(-5, "\r\n").Message ==
			"the program ended with the exit code -5 and wrote nothing");
		CHECK(FBuildDiagnostics::MakeFailure(1, "\xEF\xBB\xBFone").Message ==
			"the program ended with the exit code 1; the last that it wrote:\none");
	}

	TEST_CASE("A failure whose log has warnings alone is given an error after them, and one with an error none")
	{
		const std::filesystem::path Directory = FFileHelper::PathFromUtf8(Project);
		const std::vector<FBuildDiagnostic> Warned =
			FBuildDiagnostics::ParseFailure(1, "Door.cpp(5): warning C1: x", Directory);
		REQUIRE(Warned.size() == 2);
		CHECK((Warned[0].Severity == Warning));
		CHECK((Warned[1].Severity == Error));
		CHECK(Warned[1].Message ==
			"the program ended with the exit code 1; the last that it wrote:\nDoor.cpp(5): warning C1: x");

		const std::vector<FBuildDiagnostic> Failed =
			FBuildDiagnostics::ParseFailure(1, "Door.cpp(5): error C1: x", Directory);
		REQUIRE(Failed.size() == 1);
		CHECK(Failed[0].Code == "C1");
	}
}
