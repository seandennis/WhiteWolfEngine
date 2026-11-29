#include "EditorApplication.h"

#include "Core/FileHelper.h"
#include "Editor.h"
#include "EditorWindowDescription.h"
#include "Math/Color.h"
#include "Platform/Platform.h"
#include "Rendering/Image.h"
#include "Rendering/ImageFile.h"
#include "TestEditorObjects.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "TestSupport/TestDirectoryListing.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <format>
#include <ostream>
#include <sstream>
#include <string>
#include <vector>

namespace
{
	/** Runs the editor with a command line and an input, and keeps what it wrote and returned. */
	struct FEditorApplicationRun
	{
		FEditorApplicationRun(const std::vector<std::string>& Arguments, const std::string& InputText)
		{
			std::istringstream Input(InputText);
			ExitCode = FEditorApplication::Run(Arguments, Input, Output, ErrorOutput);
		}

		/** Runs it with a command line of UTF-16, as Windows keeps one. */
		FEditorApplicationRun(const std::vector<std::u16string>& Arguments, const std::string& InputText)
		{
			std::istringstream Input(InputText);
			ExitCode = FEditorApplication::RunUtf16(Arguments, Input, Output, ErrorOutput);
		}

		FScopedEditorTest EditorTest;
		std::ostringstream Output;
		std::ostringstream ErrorOutput;
		int32 ExitCode = -1;
	};
}

TEST_SUITE("FEditorApplication")
{
	TEST_CASE("--mcp serves an agent until its input ends, and writes nothing but answers to the output")
	{
		const FEditorApplicationRun Run({"--mcp"},
			"{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}\n"
			"{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\",\"params\":{\"name\":\"Entity.Create\","
			"\"arguments\":{\"Name\":\"Player\"}}}\n");

		CHECK(Run.ExitCode == 0);
		CHECK(Run.Output.str() ==
			"{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{}}\n"
			"{\"jsonrpc\":\"2.0\",\"id\":2,\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"{\\n  \\\"Id\\\": "
			"1\\n}\"}],"
			"\"isError\":false}}\n");
		CHECK(Run.ErrorOutput.str().empty());
	}

	TEST_CASE("--mcp writes the warnings of the log to the error output, where they do not disturb the protocol")
	{
		// A scene file with a property that entities do not have: opening it is a warning in the log.
		const FScopedTempDirectory Directory;
		const std::filesystem::path Path = Directory.GetPath() / "Level.json";
		std::string Error;
		REQUIRE(FFileHelper::SaveStringToFile(
			R"({
				"Format": "WhiteWolfScene",
				"Version": 1,
				"NextId": 2,
				"Properties": { "Name": "Level 1" },
				"Entities": [ { "Id": 1, "Properties": { "Name": "Player", "Mood": "Happy" }, "Components": [] } ]
			})",
			Path,
			Error));
		FJsonValue Arguments = FJsonValue::MakeObject();
		Arguments.SetMember("Path", FFileHelper::PathToUtf8(Path));
		const std::string Message = std::format(
			R"({{"jsonrpc":"2.0","id":1,"method":"tools/call","params":{{"name":"Scene.Open","arguments":{}}}}})",
			WriteTestJson(Arguments));

		const FEditorApplicationRun Run({"--mcp"}, Message + "\n");

		CHECK(Run.ExitCode == 0);
		// The output is the answer and nothing else: one line.
		const std::string Output = Run.Output.str();
		CHECK(std::ranges::count(Output, '\n') == 1);
		CHECK(Output.starts_with(R"({"jsonrpc":"2.0","id":1,"result":)"));
		const std::string Errors = Run.ErrorOutput.str();
		CHECK(Errors.find("Warning") != std::string::npos);
		CHECK(Errors.find("Mood") != std::string::npos);

		// The editor stopped listening to the log when it ended.
		WW_LOG(LogEditor, Warning, "Logged after the editor has ended");
		CHECK(Run.ErrorOutput.str() == Errors);
	}

	TEST_CASE("--mcp answers a tool call that fails on the output, and says why on the error output too")
	{
		const FEditorApplicationRun Run({"--mcp"},
			"{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":\"Entity.Delete\","
			"\"arguments\":{\"Entity\":99}}}\n");

		CHECK(Run.ExitCode == 0);
		// The answer is one line that says that the call failed, and why.
		const std::string Output = Run.Output.str();
		CHECK(std::ranges::count(Output, '\n') == 1);
		CHECK(Output.find(R"("isError":true)") != std::string::npos);
		CHECK(Output.find("There is no entity with the identifier 99.") != std::string::npos);

		// A command that fails is a warning of the log, and the warnings of the log go to the error output.
		const std::string Errors = Run.ErrorOutput.str();
		CHECK(Errors.find("Warning") != std::string::npos);
		CHECK(Errors.find("Command Entity.Delete failed: There is no entity with the identifier 99.") !=
			std::string::npos);
	}

	TEST_CASE("--mcp hands an agent the picture of Viewport.Capture as an image")
	{
		const FEditorApplicationRun Run({"--mcp"},
			"{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":\"Viewport.Capture\","
			"\"arguments\":{\"Width\":64,\"Height\":36}}}\n");

		CHECK(Run.ExitCode == 0);
		const std::string Output = Run.Output.str();
		CHECK(std::ranges::count(Output, '\n') == 1);
		CHECK(Output.find(R"("isError":false)") != std::string::npos);
		CHECK(Output.find(R"("type":"image")") != std::string::npos);
		CHECK(Output.find(R"("mimeType":"image/png")") != std::string::npos);
	}

	TEST_CASE("--help prints how to start the editor")
	{
		const FEditorApplicationRun Run({"--help"}, "");

		CHECK(Run.ExitCode == 0);
		CHECK(Run.Output.str().find("--mcp") != std::string::npos);
		CHECK(Run.Output.str().find("--screenshot") != std::string::npos);
		CHECK(Run.Output.str().find("--help") != std::string::npos);
		CHECK(Run.ErrorOutput.str().empty());
	}

	TEST_CASE("--screenshot draws the editor without a window and saves the picture")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path Path = Directory.GetPath() / "Editor.png";

		const FEditorApplicationRun Run({"--screenshot", FFileHelper::PathToUtf8(Path)}, "");

		INFO("Errors: ", Run.ErrorOutput.str());
		CHECK(Run.ExitCode == 0);
		CHECK(Run.Output.str().empty());
		CHECK(Run.ErrorOutput.str().empty());

		// The picture has the size the editor's window opens with, and is a picture of something.
		FImage Picture;
		std::string Error;
		REQUIRE(FImageFile::Load(Path, Picture, Error));
		CHECK(Picture.GetWidth() == FEditorWindowDescription().Width);
		CHECK(Picture.GetHeight() == FEditorWindowDescription().Height);
		const std::vector<FColor>& Pixels = Picture.GetPixels();
		std::vector<FColor> DistinctColors;
		for (const FColor& Pixel : Pixels)
		{
			if (DistinctColors.size() < 8 && std::ranges::find(DistinctColors, Pixel) == DistinctColors.end())
			{
				DistinctColors.push_back(Pixel);
			}
		}
		CHECK(DistinctColors.size() == 8);

		// The platform layer was shut down again.
		CHECK_FALSE(FPlatform::IsInitialized());
	}

	TEST_CASE("--screenshot says why when the picture cannot be saved")
	{
		const FScopedTempDirectory Directory;
		// A directory is where the file should be.
		const std::filesystem::path Path = Directory.GetPath();

		const FEditorApplicationRun Run({"--screenshot", FFileHelper::PathToUtf8(Path)}, "");

		CHECK(Run.ExitCode == 1);
		CHECK(Run.Output.str().empty());
		CHECK(Run.ErrorOutput.str().starts_with("The picture of the editor was not saved: "));
		CHECK_FALSE(FPlatform::IsInitialized());
	}

	TEST_CASE("A command line the editor does not understand is an error, and nothing is served")
	{
		std::vector<std::string> Arguments;

		SUBCASE("An option it does not have")
		{
			Arguments = {"--fullscreen"};
		}
		SUBCASE("An option too many")
		{
			Arguments = {"--mcp", "--verbose"};
		}
		SUBCASE("An option in other letters")
		{
			Arguments = {"--MCP"};
		}
		SUBCASE("A screenshot without a file to save it in")
		{
			Arguments = {"--screenshot"};
		}
		SUBCASE("A screenshot with two files")
		{
			Arguments = {"--screenshot", "One.png", "Two.png"};
		}

		const FEditorApplicationRun Run(Arguments, "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}\n");

		CHECK(Run.ExitCode == 2);
		CHECK(Run.Output.str().empty());
		CHECK(Run.ErrorOutput.str().starts_with("The editor does not understand its command line."));
	}

	TEST_CASE("An argument that is not UTF-8 is refused, and nothing is drawn or saved")
	{
		const FScopedTempDirectory Directory;
		// A path made of what can be read of it would name another file, which the screenshot would be saved as.
		const std::string Folder = FFileHelper::PathToUtf8(Directory.GetPath());

		const FEditorApplicationRun Run({"--screenshot", Folder + "/Editor\xFF.png"}, "");

		CHECK(Run.ExitCode == FEditorApplication::UsageErrorExitCode);
		CHECK(Run.Output.str().empty());
		CHECK(Run.ErrorOutput.str() ==
			std::format(
				"The editor cannot read its command line: \"{}/Editor\xEF\xBF\xBD.png\" is not UTF-8.\n", Folder));
		CHECK(ListTestDirectory(Directory.GetPath()) == std::vector<std::string>());
		CHECK_FALSE(FPlatform::IsInitialized());
	}

	TEST_CASE("A command line of UTF-16, as Windows keeps it, is read as UTF-8")
	{
		const FEditorApplicationRun Help({u"--help"}, "");

		CHECK(Help.ExitCode == FEditorApplication::SuccessExitCode);
		CHECK(Help.Output.str().find("--screenshot") != std::string::npos);

		// A character of a surrogate pair is read whole, into an option that the editor does not have.
		const FEditorApplicationRun Wolf({std::u16string(u"--help\U0001F43A")}, "");

		CHECK(Wolf.ExitCode == FEditorApplication::UsageErrorExitCode);
		CHECK(Wolf.ErrorOutput.str().starts_with("The editor does not understand its command line."));
	}

	TEST_CASE(
		"An argument of UTF-16 with half of a surrogate pair without the other half is refused, and nothing is saved")
	{
		const FScopedTempDirectory Directory;
		// Windows lets a name hold such a half, which no text can: a path made of what can be read of it would name
		// another file, which the screenshot would be saved as.
		const std::u16string File = Directory.GetPath().u16string() + u"/Editor" + char16_t{0xD800} + u".png";

		const FEditorApplicationRun Run({u"--screenshot", File}, "");

		CHECK(Run.ExitCode == FEditorApplication::UsageErrorExitCode);
		CHECK(Run.Output.str().empty());
		CHECK(Run.ErrorOutput.str() ==
			std::format(
				"The editor cannot read its command line: \"{}/Editor\xEF\xBF\xBD.png\" holds half of a surrogate "
				"pair without the other half.\n",
				FFileHelper::PathToUtf8(Directory.GetPath())));
		CHECK(ListTestDirectory(Directory.GetPath()) == std::vector<std::string>());
		CHECK_FALSE(FPlatform::IsInitialized());
	}
}
