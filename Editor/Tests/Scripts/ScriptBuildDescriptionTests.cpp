#include "Scripts/ScriptBuildDescription.h"

#include "Core/FileHelper.h"
#include "Json/JsonReader.h"
#include "Json/JsonValue.h"
#include "Json/JsonWriter.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "TestSupport/ScopedWorkingDirectory.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>

namespace
{
	/** The text of a file with every value that is read, each another, and some that are passed over. */
	constexpr std::string_view WholeText = R"({
		"Format": "WhiteWolfGameModuleBuild", "Version": 1,
		"CMake": "C:/Tools/cmake.exe", "Generator": "A Generator", "GeneratorPlatform": "a platform",
		"GeneratorToolset": "a toolset", "GeneratorInstance": "an instance", "MakeProgram": "C:/Tools/make.exe",
		"CxxCompiler": "C:/Tools/Компилятор.exe", "CompilerId": "A Compiler", "CompilerVersion": "1.2",
		"Configuration": "Release", "Sanitizers": "", "EngineSourceDirectory": "C:/Engine", "Another": 3})";

	/** Writes a text into a file of a temporary directory and expects it to be refused. Returns the reason. */
	std::string FindRefusal(const std::string& Text)
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path File = Directory.GetPath() / "GameModule.json";
		std::string Error;
		REQUIRE(FFileHelper::SaveStringToFile(Text, File, Error));
		CHECK_FALSE(FScriptBuildDescription::LoadFromFile(File, Error).has_value());

		// The reason begins with the file, whose name is another in each test.
		const std::string Beginning = FFileHelper::PathToUtf8(File) + ": ";
		REQUIRE(Error.starts_with(Beginning));
		return Error.substr(Beginning.size());
	}
}

TEST_SUITE("FScriptBuildDescription")
{
	TEST_CASE("What the engine's build wrote is read, each value into its own place")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path File = Directory.GetPath() / "GameModule.json";
		std::string Error;
		REQUIRE(FFileHelper::SaveStringToFile(WholeText, File, Error));

		const std::optional<FScriptBuildDescription> Description = FScriptBuildDescription::LoadFromFile(File, Error);

		REQUIRE_MESSAGE(Description.has_value(), Error);
		CHECK(Description->File == File);
		CHECK(Description->Text == WholeText);
		CHECK(Description->CMake == std::filesystem::path("C:/Tools/cmake.exe"));
		CHECK(Description->Generator == "A Generator");
		CHECK(Description->GeneratorPlatform == "a platform");
		CHECK(Description->GeneratorToolset == "a toolset");
		CHECK(Description->GeneratorInstance == "an instance");
		CHECK(Description->MakeProgram == std::filesystem::path("C:/Tools/make.exe"));
		CHECK(Description->CxxCompiler == FFileHelper::PathFromUtf8("C:/Tools/Компилятор.exe"));
		CHECK(Description->CompilerId == "A Compiler");
		CHECK(Description->Configuration == "Release");
		CHECK(Description->EngineSourceDirectory == std::filesystem::path("C:/Engine"));
	}

	TEST_CASE("A file that is named by a relative path is kept by its whole one")
	{
		const FScopedTempDirectory Directory;
		std::string Error;
		REQUIRE(FFileHelper::SaveStringToFile(WholeText, Directory.GetPath() / "GameModule.json", Error));
		const FScopedWorkingDirectory WorkingDirectory(Directory.GetPath());

		const std::optional<FScriptBuildDescription> Description =
			FScriptBuildDescription::LoadFromFile("GameModule.json", Error);

		REQUIRE_MESSAGE(Description.has_value(), Error);
		CHECK(Description->File.is_absolute());
		CHECK(std::filesystem::equivalent(Description->File, Directory.GetPath() / "GameModule.json"));
	}

	TEST_CASE("The engine that runs has such a file beside its library")
	{
		std::string Error;
		const std::optional<FScriptBuildDescription> Description =
			FScriptBuildDescription::LoadFromFile(FScriptBuildDescription::GetEngineFile(), Error);

		REQUIRE_MESSAGE(Description.has_value(), Error);
		CHECK(std::filesystem::is_regular_file(Description->CMake));
		CHECK(std::filesystem::is_regular_file(Description->CxxCompiler));
		CHECK(std::filesystem::is_regular_file(
			Description->EngineSourceDirectory / "CMake" / "GameModule" / "CMakeLists.txt"));
	}

	TEST_CASE("A file that is not there is refused with its path")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path File = Directory.GetPath() / "GameModule.json";
		std::string Error;

		CHECK_FALSE(FScriptBuildDescription::LoadFromFile(File, Error).has_value());

		CHECK(Error.find(FFileHelper::PathToUtf8(File)) != std::string::npos);
	}

	TEST_CASE("A file of another format or version is refused")
	{
		const std::string NoFormat =
			"this does not say what a game module is built with: \"Format\" must be \"WhiteWolfGameModuleBuild\"";

		CHECK(FindRefusal("{").starts_with("this is not valid JSON: "));
		CHECK(FindRefusal("[]") == NoFormat);
		CHECK(FindRefusal(R"({"Version": 1})") == NoFormat);
		CHECK(FindRefusal(R"({"Format": "WhiteWolfGameModule", "Version": 1})") == NoFormat);
		CHECK(FindRefusal(R"({"Format": "WhiteWolfGameModuleBuild"})") == "\"Version\" must be a whole number");
		CHECK(FindRefusal(R"({"Format": "WhiteWolfGameModuleBuild", "Version": "1"})") ==
			"\"Version\" must be a whole number");
		CHECK(FindRefusal(R"({"Format": "WhiteWolfGameModuleBuild", "Version": 2})") ==
			"this is of format version 2, and this editor reads version 1");
	}

	TEST_CASE("A value that is not a string is refused by its name")
	{
		for (const std::string Key : {"CMake",
				 "Generator",
				 "GeneratorPlatform",
				 "GeneratorToolset",
				 "GeneratorInstance",
				 "MakeProgram",
				 "CxxCompiler",
				 "CompilerId",
				 "Configuration",
				 "EngineSourceDirectory"})
		{
			CAPTURE(Key);
			FJsonValue Document;
			std::string Error;
			REQUIRE(FJsonReader::Parse(WholeText, Document, Error));
			Document.SetMember(Key, FJsonValue(true));
			CHECK(FindRefusal(FJsonWriter::Write(Document)) == "\"" + Key + "\" must be a string");
		}
	}
}
