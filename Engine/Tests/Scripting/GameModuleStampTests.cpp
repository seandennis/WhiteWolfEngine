#include "Scripting/GameModuleStamp.h"

#include "Core/FileHelper.h"
#include "Scripting/TestGameModules.h"
#include "TestSupport/ScopedTempDirectory.h"

#include <doctest/doctest.h>

#include <cstddef>
#include <filesystem>
#include <format>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

namespace
{
	/** The text of a stamp, with every key that one has and one that none has. */
	constexpr std::string_view StampText = R"({
		"Format": "WhiteWolfGameModule",
		"Version": 1,
		"CompilerId": "GNU",
		"CompilerVersion": "13.2.0",
		"Configuration": "Release",
		"Sanitizers": "address;undefined",
		"EngineInterface": "0123456789abcdef",
		"SourceDirectory": "/games/Tower/Source",
		"Library": {"Size": 4096, "WriteTimeSeconds": 1700000000},
		"Classes": ["WDoor", "WHinge"],
		"Mood": "good"
	})";

	/** Returns StampText with one part of it replaced, which has to be in it. */
	std::string ReplaceInStamp(std::string_view Part, std::string_view Replacement)
	{
		std::string Text(StampText);
		const std::size_t Position = Text.find(Part);
		REQUIRE(Position != std::string::npos);
		return Text.replace(Position, Part.size(), Replacement);
	}

	/** Returns the error with which a text is refused. */
	std::string FindParseError(std::string_view Text)
	{
		std::string Error;
		const std::optional<FGameModuleStamp> Stamp = FGameModuleStamp::Parse(Text, Error);
		CHECK_FALSE(Stamp.has_value());
		return Error;
	}
}

TEST_SUITE("FGameModuleStamp")
{
	TEST_CASE("Parse reads every value of a stamp and passes over a key that none has")
	{
		std::string Error;

		const std::optional<FGameModuleStamp> Stamp = FGameModuleStamp::Parse(StampText, Error);

		REQUIRE_MESSAGE(Stamp.has_value(), Error);
		CHECK(Error.empty());
		CHECK(Stamp->CompilerId == "GNU");
		CHECK(Stamp->CompilerVersion == "13.2.0");
		CHECK(Stamp->Configuration == "Release");
		CHECK(Stamp->Sanitizers == "address;undefined");
		CHECK(Stamp->EngineInterface == "0123456789abcdef");
		CHECK(Stamp->SourceDirectory == "/games/Tower/Source");
		CHECK(Stamp->LibrarySize == 4096);
		CHECK(Stamp->LibraryWriteTimeSeconds == 1'700'000'000);
		CHECK(Stamp->Classes == std::vector<std::string>{"WDoor", "WHinge"});
	}

	TEST_CASE("Parse refuses what is not a stamp of the version that it reads, and says why")
	{
		CHECK(FindParseError("{").starts_with("the stamp of a game module is not valid JSON: "));
		CHECK(FindParseError("[]") ==
			"this is not the stamp of a game module: \"Format\" must be \"WhiteWolfGameModule\"");
		CHECK(FindParseError(ReplaceInStamp("WhiteWolfGameModule", "WhiteWolfPlugin")) ==
			"this is not the stamp of a game module: \"Format\" must be \"WhiteWolfGameModule\"");
		CHECK(FindParseError(ReplaceInStamp("\"Version\": 1", "\"Version\": \"1\"")) ==
			"\"Version\" must be a whole number");
		CHECK(FindParseError(ReplaceInStamp("\"Version\": 1", "\"Version\": 2")) ==
			"the stamp of the game module is of format version 2, and this build reads version 1");
		CHECK(FindParseError(ReplaceInStamp("\"Version\": 1", "\"Version\": 0")) ==
			"the stamp of the game module is of format version 0, and this build reads version 1");
	}

	TEST_CASE("Parse refuses a stamp that lacks a value or has one of another type")
	{
		for (const std::string_view Key :
			{"CompilerId", "CompilerVersion", "Configuration", "Sanitizers", "EngineInterface", "SourceDirectory"})
		{
			CAPTURE(Key);
			const std::string Expected = std::format("\"{}\" must be a string", Key);
			CHECK(FindParseError(ReplaceInStamp(std::format("\"{}\"", Key), "\"Other\"")) == Expected);
			CHECK(FindParseError(ReplaceInStamp(
					  std::format("\"{}\": ", Key), std::format("\"{}\": 5, \"Other\": ", Key))) == Expected);
		}
		const std::string LibraryError =
			"\"Library\" must have a \"Size\" and a \"WriteTimeSeconds\", which are whole numbers";
		CHECK(FindParseError(ReplaceInStamp("\"Library\"", "\"Other\"")) == LibraryError);
		CHECK(FindParseError(ReplaceInStamp("\"Size\"", "\"Other\"")) == LibraryError);
		CHECK(FindParseError(ReplaceInStamp("4096", "-1")) == LibraryError);
		CHECK(FindParseError(ReplaceInStamp("4096", "0.5")) == LibraryError);
		CHECK(FindParseError(ReplaceInStamp("\"WriteTimeSeconds\"", "\"Other\"")) == LibraryError);
		CHECK(FindParseError(ReplaceInStamp("\"Classes\"", "\"Other\"")) == "\"Classes\" must be an array");
		CHECK(
			FindParseError(ReplaceInStamp("\"WHinge\"", "7")) == "each of \"Classes\" must be a string, not a number");
	}

	TEST_CASE("ToText writes what Parse reads again")
	{
		FGameModuleStamp Stamp;
		Stamp.CompilerId = "MSVC";
		Stamp.CompilerVersion = "19.44";
		Stamp.Configuration = "Debug";
		Stamp.Sanitizers = "address";
		Stamp.EngineInterface = "fedcba9876543210";
		Stamp.SourceDirectory = "C:/Игры/\"Tower\"";
		Stamp.LibrarySize = 5'000'000'000;
		Stamp.LibraryWriteTimeSeconds = 1'800'000'000;
		Stamp.Classes = {"WTower"};
		std::string Error;

		const std::optional<FGameModuleStamp> Read = FGameModuleStamp::Parse(Stamp.ToText(), Error);

		REQUIRE_MESSAGE(Read.has_value(), Error);
		CHECK(*Read == Stamp);
	}

	TEST_CASE("LoadFromFile reads the stamp of a built module and names a file that is none")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path File = Directory.GetPath() / "WhiteWolfGame.wwmodule";
		std::string Error;

		CHECK_FALSE(FGameModuleStamp::LoadFromFile(File, Error).has_value());
		CHECK(Error == std::format("cannot open '{}' for reading", FFileHelper::PathToUtf8(File)));
		REQUIRE(FFileHelper::SaveStringToFile("[]", File, Error));
		CHECK_FALSE(FGameModuleStamp::LoadFromFile(File, Error).has_value());
		CHECK(Error ==
			std::format("{}: this is not the stamp of a game module: \"Format\" must be \"WhiteWolfGameModule\"",
				FFileHelper::PathToUtf8(File)));

		const FGameModuleStamp Stamp = FTestGameModules::ReadStamp(FTestGameModules::GetBuiltDirectory("Second"));
		CHECK(Stamp.Classes == std::vector<std::string>{"WTestGameMover", "WTestGameNew"});
	}
}
