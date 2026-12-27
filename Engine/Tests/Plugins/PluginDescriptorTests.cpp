#include "Plugins/PluginDescriptor.h"

#include "Core/FileHelper.h"
#include "Json/JsonReader.h"
#include "Json/JsonValue.h"
#include "TestSupport/ScopedTempDirectory.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <format>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

namespace
{
	/** Returns the text of a descriptor whose format and version are right, with the given members after them. */
	std::string MakeDescriptor(std::string_view Members)
	{
		return std::format(R"({{"Format": "WhiteWolfPlugin", "Version": 1, {}}})", Members);
	}

	/** Returns the text of a descriptor of the given name and dependencies, which is right in every other way. */
	std::string MakeNamedDescriptor(std::string_view Name, std::string_view Dependencies = "[]")
	{
		return MakeDescriptor(
			std::format(R"("Name": "{}", "PluginVersion": "1.0.0", "Dependencies": {})", Name, Dependencies));
	}

	/** Returns the error with which a descriptor's text is refused, and checks that nothing was warned about. */
	std::string FindParseError(std::string_view Text)
	{
		std::string Error;
		std::vector<std::string> Warnings;
		const std::optional<FPluginDescriptor> Descriptor = FPluginDescriptor::Parse(Text, Error, Warnings);
		CHECK_FALSE(Descriptor.has_value());
		CHECK(Warnings.empty());
		return Error;
	}
}

TEST_SUITE("FPluginDescriptor")
{
	TEST_CASE("Parse reads the name, the version, the description and the dependencies of a descriptor")
	{
		const std::string Text = R"({
			"Format": "WhiteWolfPlugin",
			"Version": 1,
			"Name": "Wheels2",
			"PluginVersion": "2.10.3",
			"Description": "Vehicles with wheels.",
			"Dependencies": ["Physics", "Audio"]
		})";
		std::string Error;
		std::vector<std::string> Warnings;

		const std::optional<FPluginDescriptor> Descriptor = FPluginDescriptor::Parse(Text, Error, Warnings);

		REQUIRE(Descriptor.has_value());
		CHECK(Descriptor->Name == "Wheels2");
		CHECK(Descriptor->Version == FVersion{2, 10, 3});
		CHECK(Descriptor->Description == "Vehicles with wheels.");
		// In the order the descriptor gives them.
		CHECK(Descriptor->Dependencies == std::vector<std::string>{"Physics", "Audio"});
		CHECK(Warnings.empty());
		CHECK(Error.empty());
	}

	TEST_CASE("Parse reads a descriptor without a description and without dependencies")
	{
		std::string Error;
		std::vector<std::string> Warnings;

		const std::optional<FPluginDescriptor> Descriptor =
			FPluginDescriptor::Parse(MakeNamedDescriptor("Alone"), Error, Warnings);

		REQUIRE(Descriptor.has_value());
		CHECK(Descriptor->Name == "Alone");
		CHECK(Descriptor->Description.empty());
		CHECK(Descriptor->Dependencies.empty());
		CHECK(Warnings.empty());
	}

	TEST_CASE("Parse refuses text that is not JSON, with the reader's reason")
	{
		const std::string Text = R"({"Format": "WhiteWolfPlugin", "Version": 1,)";
		FJsonValue Ignored;
		std::string ReaderError;
		REQUIRE_FALSE(FJsonReader::Parse(Text, Ignored, ReaderError));

		CHECK(FindParseError(Text) == "the descriptor is not valid JSON: " + ReaderError);
	}

	TEST_CASE("Parse refuses a descriptor whose Format is not WhiteWolfPlugin")
	{
		std::string Text;
		SUBCASE("No format")
		{
			Text = R"({"Version": 1, "Name": "Wheels", "PluginVersion": "1.0.0", "Dependencies": []})";
		}
		SUBCASE("The format of another file")
		{
			Text = R"({"Format": "WhiteWolfProject", "Version": 1, "Name": "Wheels"})";
		}
		SUBCASE("A format that is not a string")
		{
			Text = R"({"Format": 7, "Version": 1})";
		}

		CHECK(FindParseError(Text) == "this is not a plugin's descriptor: \"Format\" must be \"WhiteWolfPlugin\"");
	}

	TEST_CASE("Parse refuses a document that is not a JSON object")
	{
		CHECK(FindParseError(R"(["WhiteWolfPlugin"])") == "a plugin's descriptor must be a JSON object, not an array");
	}

	TEST_CASE("Parse refuses a newer format version, naming both versions, and a version that is not one")
	{
		CHECK(FindParseError(R"({"Format": "WhiteWolfPlugin", "Version": 2, "Name": "Wheels"})") ==
			"the descriptor is of format version 2, but this build reads only up to version 1");

		for (const std::string_view Version : {"0", "-1", "\"1\"", "1.5", "null"})
		{
			CAPTURE(Version);
			CHECK(FindParseError(std::format(R"({{"Format": "WhiteWolfPlugin", "Version": {}}})", Version)) ==
				"\"Version\" must be a positive whole number");
		}
		CHECK(FindParseError(R"({"Format": "WhiteWolfPlugin"})") == "\"Version\" must be a positive whole number");
	}

	TEST_CASE("Parse refuses a descriptor without a Name, a PluginVersion or Dependencies, or with a wrong type")
	{
		std::string Members;
		std::string ExpectedError;
		SUBCASE("No name")
		{
			Members = R"("PluginVersion": "1.0.0", "Dependencies": [])";
			ExpectedError = "the descriptor has no \"Name\"";
		}
		SUBCASE("A name that is not a string")
		{
			Members = R"("Name": 12, "PluginVersion": "1.0.0", "Dependencies": [])";
			ExpectedError = "\"Name\" must be a string, not a number";
		}
		SUBCASE("No version of the plugin")
		{
			Members = R"("Name": "Wheels", "Dependencies": [])";
			ExpectedError = "the descriptor has no \"PluginVersion\"";
		}
		SUBCASE("A version of the plugin that is not a string")
		{
			Members = R"("Name": "Wheels", "PluginVersion": [1, 0, 0], "Dependencies": [])";
			ExpectedError = "\"PluginVersion\" must be a string, not an array";
		}
		SUBCASE("No dependencies")
		{
			Members = R"("Name": "Wheels", "PluginVersion": "1.0.0")";
			ExpectedError = "the descriptor has no \"Dependencies\"";
		}
		SUBCASE("Dependencies that are not an array")
		{
			Members = R"("Name": "Wheels", "PluginVersion": "1.0.0", "Dependencies": "Physics")";
			ExpectedError = "\"Dependencies\" must be an array, not a string";
		}
		SUBCASE("A dependency that is not a string")
		{
			Members = R"("Name": "Wheels", "PluginVersion": "1.0.0", "Dependencies": ["Physics", {}])";
			ExpectedError = "each of \"Dependencies\" must be the name of a plugin, not an object";
		}
		SUBCASE("A description that is not a string")
		{
			Members = R"("Name": "Wheels", "PluginVersion": "1.0.0", "Description": false, "Dependencies": [])";
			ExpectedError = "\"Description\" must be a string, not a boolean";
		}

		CHECK(FindParseError(MakeDescriptor(Members)) == ExpectedError);
	}

	TEST_CASE("Parse refuses a name that is not letters and digits beginning with a letter, or is a device's")
	{
		constexpr std::string_view Rule = "a name is made of ASCII letters and digits, and begins with a letter";
		for (const std::string_view Name : {"", "9Lives", "Hot Wheels", "Wheels_2", "Wheels-2", "Räder", "a.b"})
		{
			CAPTURE(Name);
			CHECK(FindParseError(MakeNamedDescriptor(Name)) ==
				std::format("\"{}\" cannot be the name of a plugin: {}", Name, Rule));
			CHECK_FALSE(FPluginDescriptor::IsValidName(Name));
		}

		CHECK(FindParseError(MakeNamedDescriptor("Com1")) ==
			"\"Com1\" cannot be the name of a plugin: it is the device COM1 to Windows, which keeps no file under it");
		CHECK_FALSE(FPluginDescriptor::IsValidName("nul"));

		for (const std::string_view Name : {"W", "Wheels", "ChronoPhysics", "Http2", "Console"})
		{
			CAPTURE(Name);
			CHECK(FPluginDescriptor::IsValidName(Name));
		}
	}

	TEST_CASE("Parse refuses a name that begins with WhiteWolf in any capitals, as the engine's own libraries do")
	{
		// The library of such a plugin would be one of the engine's own, also in other capitals on Windows.
		for (const std::string_view Name : {"WhiteWolfEngine", "WhiteWolfEditorCore", "whitewolfengine", "WHITEWOLF"})
		{
			CAPTURE(Name);
			CHECK(FindParseError(MakeNamedDescriptor(Name)) ==
				std::format("\"{}\" cannot be the name of a plugin: it begins with WhiteWolf, as the names of the "
							"engine's own libraries do",
					Name));
			CHECK_FALSE(FPluginDescriptor::IsValidName(Name));
		}

		for (const std::string_view Name : {"WhiteWol", "Whitewash", "MyWhiteWolfEngine"})
		{
			CAPTURE(Name);
			CHECK(FPluginDescriptor::IsValidName(Name));
		}
	}

	TEST_CASE("Parse refuses a PluginVersion that is not a version")
	{
		for (const std::string_view Version : {"", "1.0", "v1.0.0", "1.0.0-beta", "01.0.0"})
		{
			CAPTURE(Version);
			CHECK(FindParseError(MakeDescriptor(
					  std::format(R"("Name": "Wheels", "PluginVersion": "{}", "Dependencies": [])", Version))) ==
				std::format("\"PluginVersion\" must be a version such as \"1.0.0\", not \"{}\"", Version));
		}
	}

	TEST_CASE("Parse refuses a plugin that depends on itself, names one dependency twice or a name that is not one")
	{
		CHECK(FindParseError(MakeNamedDescriptor("Wheels", R"(["Physics", "Wheels"])")) ==
			"the plugin Wheels depends on itself");
		CHECK(FindParseError(MakeNamedDescriptor("Wheels", R"(["Physics", "Audio", "Physics"])")) ==
			"the plugin Wheels names its dependency Physics twice");
		CHECK(FindParseError(MakeNamedDescriptor("Wheels", R"(["Chrono Physics"])")) ==
			"the dependency \"Chrono Physics\" cannot be the name of a plugin: a name is made of ASCII letters and "
			"digits, and begins with a letter");
		CHECK(FindParseError(MakeNamedDescriptor("Wheels", R"(["Aux"])")) ==
			"the dependency \"Aux\" cannot be the name of a plugin: it is the device AUX to Windows, which keeps no "
			"file under it");
		CHECK(FindParseError(MakeNamedDescriptor("Wheels", R"(["WhiteWolfEngine"])")) ==
			"the dependency \"WhiteWolfEngine\" cannot be the name of a plugin: it begins with WhiteWolf, as the names "
			"of the engine's own libraries do");
	}

	TEST_CASE("Parse reads the classes of a descriptor in their order")
	{
		// A name need not begin with W, and two names that differ only in their capitals are two names.
		const std::string Text = MakeDescriptor(
			R"("Name": "Wheels", "PluginVersion": "1.0.0", "Dependencies": [],
				"Classes": ["WWheel", "WAxle_2", "_hub", "WWHEEL"])");
		std::string Error;
		std::vector<std::string> Warnings;

		const std::optional<FPluginDescriptor> Descriptor = FPluginDescriptor::Parse(Text, Error, Warnings);

		REQUIRE_MESSAGE(Descriptor.has_value(), Error);
		CHECK(Descriptor->Classes == std::vector<std::string>{"WWheel", "WAxle_2", "_hub", "WWHEEL"});
		CHECK(Warnings.empty());
	}

	TEST_CASE("Parse reads a descriptor without classes and one with an empty list as the same")
	{
		for (const std::string_view Classes : {"", R"(, "Classes": [])"})
		{
			CAPTURE(Classes);
			std::string Error;
			std::vector<std::string> Warnings;

			const std::optional<FPluginDescriptor> Descriptor = FPluginDescriptor::Parse(
				MakeDescriptor(
					std::format(R"("Name": "Wheels", "PluginVersion": "1.0.0", "Dependencies": []{})", Classes)),
				Error,
				Warnings);

			REQUIRE_MESSAGE(Descriptor.has_value(), Error);
			CHECK(Descriptor->Classes.empty());
			CHECK(Warnings.empty());
		}
	}

	TEST_CASE("Parse refuses classes that are no list of the names of classes")
	{
		const auto FindClassesError = [](std::string_view Classes)
		{
			return FindParseError(MakeDescriptor(std::format(
				R"("Name": "Wheels", "PluginVersion": "1.0.0", "Dependencies": [], "Classes": {})", Classes)));
		};
		SUBCASE("An object")
		{
			CHECK(FindClassesError("{}") == "\"Classes\" must be an array, not an object");
		}
		SUBCASE("Null")
		{
			CHECK(FindClassesError("null") == "\"Classes\" must be an array, not null");
		}
		SUBCASE("A class that is not a string")
		{
			CHECK(FindClassesError(R"(["WWheel", 3])") ==
				"each of \"Classes\" must be the name of a class, not a number");
		}
		SUBCASE("A name that no class can have")
		{
			for (const std::string_view Name : {"", "2Wheels", "W-heel", "W heel", "WRäder"})
			{
				CAPTURE(Name);
				CHECK(FindClassesError(std::format(R"(["{}"])", Name)) ==
					std::format("\"{}\" cannot be the name of a class: a name is made of ASCII letters, digits and "
								"underscores, and does not begin with a digit",
						Name));
			}
		}
	}

	TEST_CASE("Parse refuses a descriptor that names a class twice")
	{
		CHECK(FindParseError(MakeDescriptor(R"("Name": "Wheels", "PluginVersion": "1.0.0", "Dependencies": [],
				"Classes": ["WWheel", "WAxle", "WWheel"])")) == "the plugin Wheels names its class WWheel twice");
	}

	TEST_CASE("Parse warns about a key it does not know and reads the rest")
	{
		const std::string Text = MakeDescriptor(
			R"("Name": "Wheels", "Author": "Someone", "PluginVersion": "1.0.0", "Dependencies": [], "Icon": 3)");
		std::string Error;
		std::vector<std::string> Warnings;

		const std::optional<FPluginDescriptor> Descriptor = FPluginDescriptor::Parse(Text, Error, Warnings);

		REQUIRE(Descriptor.has_value());
		CHECK(Descriptor->Name == "Wheels");
		CHECK(Warnings ==
			std::vector<std::string>{"the descriptor has the unknown key \"Author\", which was ignored",
				"the descriptor has the unknown key \"Icon\", which was ignored"});
	}

	TEST_CASE("Parse warns about no key of a descriptor that it refuses")
	{
		CHECK(FindParseError(MakeDescriptor(R"("Name": "Wheels", "Author": "Someone", "Dependencies": [])")) ==
			"the descriptor has no \"PluginVersion\"");
	}

	TEST_CASE("LoadFromFile reads a descriptor whose file is called after its plugin")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path File = Directory.GetPath() / "Wheels.wwplugin";
		std::string Error;
		REQUIRE(FFileHelper::SaveStringToFile(
			MakeDescriptor(R"("Name": "Wheels", "PluginVersion": "3.0.1", "Dependencies": ["Physics"], "Logo": 1)"),
			File,
			Error));
		std::vector<std::string> Warnings;

		const std::optional<FPluginDescriptor> Descriptor = FPluginDescriptor::LoadFromFile(File, Error, Warnings);

		REQUIRE(Descriptor.has_value());
		CHECK(Descriptor->Name == "Wheels");
		CHECK(Descriptor->Version == FVersion{3, 0, 1});
		CHECK(Descriptor->Dependencies == std::vector<std::string>{"Physics"});
		CHECK(Warnings == std::vector<std::string>{"the descriptor has the unknown key \"Logo\", which was ignored"});
	}

	TEST_CASE("LoadFromFile refuses a file that is not called after its plugin, letter for letter, naming the file")
	{
		const FScopedTempDirectory Directory;
		std::string FileName;
		SUBCASE("Another name")
		{
			FileName = "Tyres.wwplugin";
		}
		SUBCASE("Other capitals")
		{
			FileName = "wheels.wwplugin";
		}
		const std::filesystem::path File = Directory.GetPath() / FileName;
		std::string Error;
		REQUIRE(FFileHelper::SaveStringToFile(
			MakeDescriptor(R"("Name": "Wheels", "PluginVersion": "1.0.0", "Dependencies": [], "Logo": 1)"),
			File,
			Error));
		std::vector<std::string> Warnings;

		CHECK_FALSE(FPluginDescriptor::LoadFromFile(File, Error, Warnings).has_value());

		CHECK(Error ==
			std::format("{}: the descriptor of the plugin Wheels must be called Wheels.wwplugin",
				FFileHelper::PathToUtf8(File)));
		CHECK(Warnings.empty());
	}

	TEST_CASE("LoadFromFile refuses a file that is not a descriptor or cannot be read, naming the file")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path File = Directory.GetPath() / "Wheels.wwplugin";
		std::string Error;
		std::vector<std::string> Warnings;

		SUBCASE("A file that is not there")
		{
			CHECK_FALSE(FPluginDescriptor::LoadFromFile(File, Error, Warnings).has_value());
			CHECK(Error == std::format("cannot open '{}' for reading", FFileHelper::PathToUtf8(File)));
		}
		SUBCASE("A file that is not a descriptor")
		{
			REQUIRE(FFileHelper::SaveStringToFile(R"({"Format": "WhiteWolfMaterial", "Version": 1})", File, Error));

			CHECK_FALSE(FPluginDescriptor::LoadFromFile(File, Error, Warnings).has_value());
			CHECK(Error ==
				std::format("{}: this is not a plugin's descriptor: \"Format\" must be \"WhiteWolfPlugin\"",
					FFileHelper::PathToUtf8(File)));
		}
		CHECK(Warnings.empty());
	}
}
