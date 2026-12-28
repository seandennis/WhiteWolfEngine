#include "Commands/CommandResult.h"
#include "Commands/TestAssetCommands.h"
#include "Core/FileHelper.h"
#include "Editor.h"
#include "Json/JsonValue.h"
#include "Object/Class.h"
#include "Plugins/PluginManager.h"
#include "Scripting/GameModule.h"
#include "Scripts/TestScriptBuilds.h"
#include "TestEditorObjects.h"
#include "TestSupport/ScopedTestPlugins.h"
#include "TestSupport/TestDirectoryListing.h"
#include "TestSupport/TestFolderLinks.h"

#include <doctest/doctest.h>

#include <cstddef>
#include <filesystem>
#include <format>
#include <fstream>
#include <ostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
	constexpr std::string_view NoProjectSentence = "No project is open, and scripts belong to a project. Create one "
												   "with Project.New or open one with Project.Open.";

	/** What Script.Create writes for the name Mover, written out again. */
	constexpr std::string_view MoverHeader = R"(#pragma once

#include "CoreMinimal.h"

#include "Object/ObjectMacros.h"
#include "Scripting/Script.h"

/**
 * A script: a component that acts in a game through the events below and through the functions of the scene, its
 * entities and their components. Data that is saved with the scene and shown in the editor is a member with
 * WPROPERTY() before it, and a function that others call by its name one with WFUNCTION() before it.
 *
 * A script starts no thread, keeps no object of the engine in a static, and hands the engine no pointer into its own
 * code other than through objects. It keeps an object from one frame to the next only in a TObjectPtr or a
 * TWeakObjectPtr with WPROPERTY() before it, or by its identifier.
 */
WCLASS()
class WMover : public WScript
{
	WW_DECLARE_CLASS(WMover, WScript)

public:
	WMover();

protected:
	/** Called once, when the script begins play. */
	void BeginPlay() override;

	/** Called in every frame of the game, with the length of a frame in seconds. */
	void Tick(double DeltaSeconds) override;

	/** Called once, when the script ends play, with the reason. */
	void EndPlay(EEndPlayReason Reason) override;
};
)";

	constexpr std::string_view MoverSource = R"(#include "Mover.h"

WMover::WMover()
{
	// False for a script that has nothing to do in every frame.
	bCanEverTick = true;
}

void WMover::BeginPlay()
{
	Super::BeginPlay();
}

void WMover::Tick(double DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
}

void WMover::EndPlay(EEndPlayReason Reason)
{
	Super::EndPlay(Reason);
}
)";

	/** Returns arguments that are strings, each a name and a value. */
	FJsonValue MakeArguments(const std::vector<std::pair<std::string, std::string>>& Values)
	{
		FJsonValue Arguments = FJsonValue::MakeObject();
		for (const auto& [Name, Value] : Values)
		{
			Arguments.SetMember(Name, Value);
		}
		return Arguments;
	}

	/** An editor with a project, and its files as a test looks at them. */
	struct FScriptCommandTest : FAssetCommandTest
	{
		std::filesystem::path GetProjectDirectory() const
		{
			return Directory.GetPath() / "Project";
		}

		std::filesystem::path GetPath(std::string_view File) const
		{
			return GetProjectDirectory() / FFileHelper::PathFromUtf8(File);
		}

		/** Writes a file of the project as another program would, with the folders that it is in. */
		void PutFile(std::string_view File, std::string_view Text) const
		{
			std::string Error;
			const bool bIsWritten = FFileHelper::SaveStringToFile(Text, GetPath(File), Error);
			REQUIRE_MESSAGE(bIsWritten, Error);
		}

		std::string GetText(std::string_view File) const
		{
			std::string Text;
			std::string Error;
			const bool bIsRead = FFileHelper::LoadFileToString(GetPath(File), Text, Error);
			REQUIRE_MESSAGE(bIsRead, Error);
			return Text;
		}

		/** Returns every file and folder of the project's directory, each file with what it holds after it. */
		std::vector<std::string> DescribeFiles() const
		{
			std::vector<std::string> Files = ListTestDirectory(GetProjectDirectory());
			for (std::string& File : Files)
			{
				if (std::filesystem::is_regular_file(GetPath(File)))
				{
					File += ": " + GetText(File);
				}
			}
			return Files;
		}

		FCommandResult Create(const std::string& Name)
		{
			return Editor.ExecuteCommand("Script.Create", MakeArguments({{"Name", Name}}));
		}

		FCommandResult Write(const std::string& File, const std::string& Text)
		{
			return Editor.ExecuteCommand("Script.Write", MakeArguments({{"File", File}, {"Text", Text}}));
		}

		FCommandResult Replace(const std::string& File, const std::string& Text)
		{
			FJsonValue Arguments = MakeArguments({{"File", File}, {"Text", Text}});
			Arguments.SetMember("Overwrite", true);
			return Editor.ExecuteCommand("Script.Write", Arguments);
		}

		FCommandResult Read(const std::string& File)
		{
			return Editor.ExecuteCommand("Script.Read", MakeArguments({{"File", File}}));
		}

		FCommandResult Delete(const std::string& File)
		{
			return Editor.ExecuteCommand("Script.Delete", MakeArguments({{"File", File}}));
		}

		/** Checks that Script.Create refuses a name for a reason and leaves the files as they are. */
		void CheckCreateRefused(const std::string& Name, const std::string& Reason)
		{
			CAPTURE(Name);
			const std::vector<std::string> Before = DescribeFiles();
			CHECK(Create(Name).GetError() == "The script was not created: " + Reason + ".");
			CHECK(DescribeFiles() == Before);
		}

		/** Checks that each command which takes a file refuses a path for a reason and leaves the files as they are. */
		void CheckPathRefused(const std::string& File, const std::string& Reason)
		{
			CAPTURE(File);
			const std::vector<std::string> Before = DescribeFiles();
			CHECK(Write(File, "New.").GetError() == "The file was not written: " + Reason + ".");
			CHECK(Replace(File, "New.").GetError() == "The file was not written: " + Reason + ".");
			CHECK(Read(File).GetError() == "The file was not read: " + Reason + ".");
			CHECK(Delete(File).GetError() == "The file was not deleted: " + Reason + ".");
			CHECK(DescribeFiles() == Before);
		}
	};

	/** An editor with a project whose scripts can be the game modules of the engine's tests. */
	struct FLoadedScriptTest
	{
		FLoadedScriptTest()
		{
			// No case leaves its scripts to the next.
			REQUIRE_FALSE(FGameModule::IsLoaded());
			Build.OpenIn(Editor);
		}

		void Load(std::string_view Name)
		{
			std::string Error;
			const bool bIsLoaded = Editor.LoadGameModule(Build.StageModule(Name), Error);
			REQUIRE_MESSAGE(bIsLoaded, Error);
		}

		std::string List()
		{
			const FCommandResult Result = Editor.ExecuteCommand("Script.List", FJsonValue());
			REQUIRE_MESSAGE(Result.HasSucceeded(), Result.GetError());
			return WriteTestJson(Result.GetValue());
		}

		// The editor goes first, and unloads the scripts before the project's directory is removed.
		FScopedEditorTest EditorTest;
		FScriptBuildTest Build;
		FEditor Editor;
	};

	/** Returns why a path is refused that is no path from the project's directory. */
	std::string DescribeBadPath(std::string_view File)
	{
		return std::format(R"("{}" is not a path from the project's directory as "Source/Mover.cpp" is, of names with )"
						   R"("/" between them, none of which is empty, "." or ".." or has a "\" or a ":" in it)",
			File);
	}

	std::string DescribeOtherDirectory(std::string_view File)
	{
		return std::format(R"("{}" does not begin with "Source/", spelt so, where the scripts of a project are)", File);
	}

	std::string DescribeOtherExtension(std::string_view File)
	{
		return std::format(
			R"("{}" does not end in ".h" or ".cpp", in small letters, as the files of scripts do)", File);
	}

	std::string DescribeBadName(std::string_view Name)
	{
		return std::format("\"{}\" is not a name for a script, which is at most 64 letters from A to Z and digits, the "
						   "first of them a capital letter",
			Name);
	}
}

TEST_SUITE("Script commands")
{
	TEST_CASE("Script.Create writes a class that derives from WScript, and returns it with the texts of its files")
	{
		FScriptCommandTest Test;

		const FCommandResult Result = Test.Create("Mover");

		REQUIRE_MESSAGE(Result.HasSucceeded(), Result.GetError());
		FJsonValue Files = FJsonValue::MakeObject();
		Files.SetMember("Source/Mover.h", MoverHeader);
		Files.SetMember("Source/Mover.cpp", MoverSource);
		FJsonValue Expected = FJsonValue::MakeObject();
		Expected.SetMember("Class", "WMover");
		Expected.SetMember("Files", Files);
		CHECK(WriteTestJson(Result.GetValue()) == WriteTestJson(Expected));
		CHECK(Test.GetText("Source/Mover.h") == MoverHeader);
		CHECK(Test.GetText("Source/Mover.cpp") == MoverSource);
		CHECK(ListTestDirectory(Test.GetPath("Source")) == std::vector<std::string>{"Mover.cpp", "Mover.h"});
	}

	TEST_CASE("Script.Create takes a name that begins with a W, and one of 64 letters")
	{
		FScriptCommandTest Test;

		const FCommandResult Wheel = Test.Create("Wheel");
		REQUIRE_MESSAGE(Wheel.HasSucceeded(), Wheel.GetError());
		CHECK(*Wheel.GetValue().FindMember("Class") == FJsonValue("WWheel"));
		CHECK(Test.GetText("Source/Wheel.cpp").starts_with("#include \"Wheel.h\"\n\nWWheel::WWheel()\n"));

		const std::string LongestName = "A" + std::string(61, 'b') + "9Z";
		const FCommandResult Longest = Test.Create(LongestName);
		REQUIRE_MESSAGE(Longest.HasSucceeded(), Longest.GetError());
		CHECK(std::filesystem::is_regular_file(Test.GetPath("Source/" + LongestName + ".h")));
	}

	TEST_CASE("Script.Create refuses what is no name for a script")
	{
		FScriptCommandTest Test;

		const std::string TooLong = "A" + std::string(64, 'b');
		for (const std::string& Name : {std::string("mover"),
				 std::string("Mo-ver"),
				 std::string("Mo_ver"),
				 std::string("Enemies/Ghost"),
				 std::string("1Mover"),
				 std::string("T\xC3\xBCr"),
				 std::string(),
				 TooLong})
		{
			Test.CheckCreateRefused(Name, DescribeBadName(Name));
		}
		// Its two files would be the null device to Windows.
		Test.CheckCreateRefused("Nul",
			"\"Source/Nul.h\" cannot be the path of a file: the name \"Nul.h\" is the device NUL to Windows, which "
			"keeps no file or folder under it");
		CHECK_FALSE(std::filesystem::exists(Test.GetPath("Source")));
	}

	TEST_CASE("Script.Create refuses a name whose header or source is there already, and writes neither")
	{
		FScriptCommandTest Test;
		Test.PutFile("Source/Mover.h", "A header.");
		Test.PutFile("Source/Door.cpp", "A source.");

		Test.CheckCreateRefused("Mover", "the project already has a file \"Source/Mover.h\"");
		Test.CheckCreateRefused("Door", "the project already has a file \"Source/Door.cpp\"");
	}

	TEST_CASE("Script.Create takes the header back where the source cannot be written")
	{
		FScriptCommandTest Test;
		// A file is written through a temporary one beside it, and here a folder is in that one's way.
		Test.PutFile("Source/Mover.cpp.saving/Kept.txt", "In the way.");
		const std::vector<std::string> Before = Test.DescribeFiles();

		const FCommandResult Result = Test.Create("Mover");

		CHECK_FALSE(Result.HasSucceeded());
		CHECK(Result.GetError().starts_with("The script was not created: "));
		CHECK(Test.DescribeFiles() == Before);
	}

	TEST_CASE("Script.Create refuses the name of a class of the engine")
	{
		FScriptCommandTest Test;

		Test.CheckCreateRefused("Entity", "WEntity is a class of the engine");
		Test.CheckCreateRefused("Script", "WScript is a class of the engine");
	}

	TEST_CASE("Script.Create refuses the name of a class of a plugin, active or not")
	{
		// Before the editor, which is destroyed with the project open, and so leaves no plugin active, first.
		const FScopedTestPlugins Plugins;
		FScriptCommandTest Test;
		std::string Error;
		REQUIRE_MESSAGE(FPluginManager::Activate({"TestPluginBase"}, Error), Error);
		Test.CheckCreateRefused("TestPluginComponent", "WTestPluginComponent is a class of the plugin TestPluginBase");

		REQUIRE_MESSAGE(FPluginManager::Activate({}, Error), Error);
		REQUIRE(WClass::FindByName("WTestPluginComponent") == nullptr);
		Test.CheckCreateRefused("TestPluginComponent", "WTestPluginComponent is a class of the plugin TestPluginBase");
	}

	TEST_CASE("Script.Create refuses the name of a class of the scripts that are loaded")
	{
		FLoadedScriptTest Test;
		Test.Load("First");

		const FCommandResult Result =
			Test.Editor.ExecuteCommand("Script.Create", MakeArguments({{"Name", "TestGameMover"}}));

		CHECK(Result.GetError() ==
			"The script was not created: WTestGameMover is a class of the scripts that are loaded.");
		CHECK(ListTestDirectory(Test.Build.GetProjectDirectory() / "Source") == std::vector<std::string>{"Door.h"});
	}

	TEST_CASE("Script.Write makes the folders of a file and writes the text as it is")
	{
		FScriptCommandTest Test;
		const std::string Text = "// T\xC3\xBCr\r\n\tint A;\n\n";

		const FCommandResult Result = Test.Write("Source/Doors/Old/Door.cpp", Text);

		REQUIRE_MESSAGE(Result.HasSucceeded(), Result.GetError());
		CHECK(WriteTestJson(Result.GetValue()) == R"({"File":"Source/Doors/Old/Door.cpp","Bytes":18})");
		CHECK(Test.GetText("Source/Doors/Old/Door.cpp") == Text);
		CHECK(ListTestDirectory(Test.GetPath("Source")) ==
			std::vector<std::string>{"Doors", "Doors/Old", "Doors/Old/Door.cpp"});
	}

	TEST_CASE("Script.Write replaces a file only if Overwrite is true")
	{
		FScriptCommandTest Test;
		Test.PutFile("Source/Mover.h", "Old.");
		const std::string Refusal = "The file was not written: the project already has a file \"Source/Mover.h\", and "
									"Overwrite is not true.";

		CHECK(Test.Write("Source/Mover.h", "New.").GetError() == Refusal);
		FJsonValue Arguments = MakeArguments({{"File", "Source/Mover.h"}, {"Text", "New."}});
		Arguments.SetMember("Overwrite", false);
		CHECK(Test.Editor.ExecuteCommand("Script.Write", Arguments).GetError() == Refusal);
		CHECK(Test.GetText("Source/Mover.h") == "Old.");

		const FCommandResult Result = Test.Replace("Source/Mover.h", "Newer.");
		REQUIRE_MESSAGE(Result.HasSucceeded(), Result.GetError());
		CHECK(WriteTestJson(Result.GetValue()) == R"({"File":"Source/Mover.h","Bytes":6})");
		CHECK(Test.GetText("Source/Mover.h") == "Newer.");
		// A file that is not there is written with Overwrite as well.
		CHECK(Test.Replace("Source/Door.h", "A door.").HasSucceeded());
		CHECK(Test.GetText("Source/Door.h") == "A door.");
	}

	TEST_CASE("Script.Write writes a text of 4 MiB and refuses a longer one")
	{
		FScriptCommandTest Test;
		constexpr std::size_t LargestSize = 4 * 1024 * 1024;
		std::string Text(LargestSize, 'a');

		const FCommandResult Largest = Test.Write("Source/Large.h", Text);
		REQUIRE_MESSAGE(Largest.HasSucceeded(), Largest.GetError());
		CHECK(std::filesystem::file_size(Test.GetPath("Source/Large.h")) == LargestSize);

		Text += 'a';
		CHECK(Test.Write("Source/Larger.h", Text).GetError() ==
			"The file was not written: the text for \"Source/Larger.h\" has 4194305 bytes, and a file of scripts at "
			"most 4194304, which is 4 MiB.");
		CHECK_FALSE(std::filesystem::exists(Test.GetPath("Source/Larger.h")));
		// Nor does Overwrite let it take the place of a file.
		CHECK(Test.Replace("Source/Large.h", Text).GetError() ==
			"The file was not written: the text for \"Source/Large.h\" has 4194305 bytes, and a file of scripts at "
			"most 4194304, which is 4 MiB.");
		CHECK(std::filesystem::file_size(Test.GetPath("Source/Large.h")) == LargestSize);
	}

	TEST_CASE("Script.Write says why the system does not write a file, and leaves no folder behind")
	{
		FScriptCommandTest Test;
		// No system keeps a file under so long a name.
		const std::string File = "Source/New/" + std::string(300, 'a') + ".h";
		const std::vector<std::string> Before = Test.DescribeFiles();

		const FCommandResult Result = Test.Write(File, "Text.");

		CHECK_FALSE(Result.HasSucceeded());
		CHECK(Result.GetError().starts_with("The file was not written: "));
		CHECK(Test.DescribeFiles() == Before);
	}

	TEST_CASE("The commands refuse a path that is none of a file below the project's Source directory")
	{
		FScriptCommandTest Test;
		Test.PutFile("A.cpp", "Beside Source.");
		Test.PutFile("Source/A.txt", "No script.");
		Test.PutFile("Source/Mover.h", "A header.");

		const std::string Absolute = FFileHelper::PathToUtf8(Test.GetPath("Source/Mover.h"));
		for (const std::string& File : {std::string("Source/../A.cpp"),
				 std::string("../A.cpp"),
				 std::string("Source/./Mover.h"),
				 std::string("Source//Mover.h"),
				 std::string("Source\\Mover.h"),
				 std::string("/Source/Mover.h"),
				 std::string("C:/Source/Mover.h"),
				 std::string("C:Source/Mover.h"),
				 std::string("Source/A.txt:Mover.h"),
				 std::string("Source/"),
				 std::string(),
				 Absolute})
		{
			Test.CheckPathRefused(File, DescribeBadPath(File));
		}
		for (const std::string& File : {std::string("Content/A.cpp"),
				 std::string("source/Mover.h"),
				 std::string("Sources/A.cpp"),
				 std::string("A.cpp")})
		{
			Test.CheckPathRefused(File, DescribeOtherDirectory(File));
		}
		for (const std::string& File : {std::string("Source/A.txt"),
				 std::string("Source/A.CPP"),
				 std::string("Source/A.H"),
				 std::string("Source/A.cpp.txt"),
				 std::string("Source")})
		{
			Test.CheckPathRefused(File, DescribeOtherExtension(File));
		}
		Test.CheckPathRefused("Source/AUX.cpp",
			"\"Source/AUX.cpp\" cannot be the path of a file: the name \"AUX.cpp\" is the device AUX to Windows, which "
			"keeps no file or folder under it");
		Test.CheckPathRefused("Source/con/A.cpp",
			"\"Source/con/A.cpp\" cannot be the path of a file: the name \"con\" is the device CON to Windows, which "
			"keeps no file or folder under it");
	}

	TEST_CASE("A file that is named by its ending alone is a script, as it is to the build")
	{
		FScriptCommandTest Test;

		const FCommandResult Source = Test.Write("Source/.cpp", "// A source.\n");
		REQUIRE_MESSAGE(Source.HasSucceeded(), Source.GetError());
		const FCommandResult Header = Test.Write("Source/Folder/.h", "");
		REQUIRE_MESSAGE(Header.HasSucceeded(), Header.GetError());
		CHECK(WriteTestJson(Test.Execute("Script.List").GetValue()) ==
			R"({"Files":["Source/.cpp","Source/Folder/.h"],"Classes":[],"Stale":true})");

		const FCommandResult Read = Test.Read("Source/.cpp");
		REQUIRE_MESSAGE(Read.HasSucceeded(), Read.GetError());
		CHECK(Read.GetValue() == MakeArguments({{"Text", "// A source.\n"}}));
		const FCommandResult Deleted = Test.Delete("Source/.cpp");
		REQUIRE_MESSAGE(Deleted.HasSucceeded(), Deleted.GetError());
		CHECK(ListTestDirectory(Test.GetPath("Source")) == std::vector<std::string>{"Folder", "Folder/.h"});
	}

	TEST_CASE("A file is reached under another spelling of its name where the file system takes the two for one")
	{
		FScriptCommandTest Test;
		Test.PutFile("Source/Mover.cpp", "Old.");

		// As a rule the file systems of Windows take the two for one, and those of Linux do not.
		if (std::filesystem::exists(Test.GetPath("Source/mover.cpp")))
		{
			const std::vector<std::string> Before = Test.DescribeFiles();
			CHECK(Test.Write("Source/mover.cpp", "New.").GetError() ==
				"The file was not written: the project already has a file \"Source/mover.cpp\", and Overwrite is not "
				"true.");
			CHECK(Test.DescribeFiles() == Before);
			const FCommandResult Read = Test.Read("Source/mover.cpp");
			REQUIRE_MESSAGE(Read.HasSucceeded(), Read.GetError());
			CHECK(Read.GetValue() == MakeArguments({{"Text", "Old."}}));

			const FCommandResult Replaced = Test.Replace("Source/mover.cpp", "New.");
			REQUIRE_MESSAGE(Replaced.HasSucceeded(), Replaced.GetError());
			CHECK(WriteTestJson(Replaced.GetValue()) == R"({"File":"Source/mover.cpp","Bytes":4})");
			CHECK(Test.GetText("Source/Mover.cpp") == "New.");
			CHECK(ListTestDirectory(Test.GetPath("Source")).size() == 1);
			const FCommandResult Deleted = Test.Delete("Source/MOVER.cpp");
			REQUIRE_MESSAGE(Deleted.HasSucceeded(), Deleted.GetError());
			CHECK(ListTestDirectory(Test.GetPath("Source")).empty());
		}
		else
		{
			const FCommandResult Written = Test.Write("Source/mover.cpp", "New.");
			REQUIRE_MESSAGE(Written.HasSucceeded(), Written.GetError());
			CHECK(Test.GetText("Source/Mover.cpp") == "Old.");
			CHECK(WriteTestJson(Test.Execute("Script.List").GetValue()) ==
				R"({"Files":["Source/Mover.cpp","Source/mover.cpp"],"Classes":[],"Stale":true})");
		}
	}

	TEST_CASE("The commands refuse a path with a file in the place of a folder, or a folder in the place of the file")
	{
		FScriptCommandTest Test;
		Test.PutFile("Source/A.h", "A header.");
		Test.PutFile("Source/B.cpp/C.h", "In a folder.");

		Test.CheckPathRefused("Source/A.h/B.cpp", "the project has a file \"Source/A.h\" where a folder would be");
		Test.CheckPathRefused("Source/A.h/B/C.cpp", "the project has a file \"Source/A.h\" where a folder would be");
		Test.CheckPathRefused("Source/B.cpp", "the project has a folder \"Source/B.cpp\" where the file would be");
	}

	TEST_CASE("The commands follow no link out of the Source directory")
	{
		FScriptCommandTest Test;
		Test.PutFile("Elsewhere/A.h", "Elsewhere.");
		Test.PutFile("Source/Real/A.h", "In Source.");
		REQUIRE(MakeTestFolderLink(Test.GetPath("Source/Out"), Test.GetPath("Elsewhere")));
		REQUIRE(MakeTestFolderLink(Test.GetPath("Source/In"), Test.GetPath("Source/Real")));
		const std::filesystem::path Elsewhere = std::filesystem::canonical(Test.GetPath("Elsewhere"));

		for (const std::string& Name : {std::string("A.h"), std::string("New.h")})
		{
			Test.CheckPathRefused("Source/Out/" + Name,
				std::format("\"Source/Out/{}\" leads out of the project's Source directory, through a link to '{}'",
					Name,
					FFileHelper::PathToUtf8(Elsewhere / Name)));
		}
		CHECK(Test.GetText("Elsewhere/A.h") == "Elsewhere.");
		CHECK_FALSE(std::filesystem::exists(Test.GetPath("Elsewhere/New.h")));

		// A link that stays inside is a folder like any other.
		const FCommandResult Inside = Test.Read("Source/In/A.h");
		REQUIRE_MESSAGE(Inside.HasSucceeded(), Inside.GetError());
		CHECK(WriteTestJson(Inside.GetValue()) == R"({"Text":"In Source."})");
		// The list goes into no link, so that each file is in it once.
		CHECK(WriteTestJson(Test.Execute("Script.List").GetValue()) ==
			R"({"Files":["Source/Real/A.h"],"Classes":[],"Stale":true})");
	}

	TEST_CASE("Script.Read returns the text of a file as it is")
	{
		FScriptCommandTest Test;
		const std::string Text = "// T\xC3\xBCr \"quoted\"\r\n\tint A;\n";
		REQUIRE(Test.Write("Source/Doors/Door.h", Text).HasSucceeded());

		const FCommandResult Result = Test.Read("Source/Doors/Door.h");

		REQUIRE_MESSAGE(Result.HasSucceeded(), Result.GetError());
		CHECK(Result.GetValue() == MakeArguments({{"Text", Text}}));
	}

	TEST_CASE("Script.Read refuses a file that is not there and one that is no text")
	{
		FScriptCommandTest Test;
		Test.PutFile("Source/Latin.h", "// T\xFCr\n");

		CHECK(Test.Read("Source/Mover.h").GetError() ==
			"The file was not read: the project has no file \"Source/Mover.h\".");
		CHECK(Test.Read("Source/Latin.h").GetError() == "The file was not read: \"Source/Latin.h\" is not UTF-8 text.");
	}

	TEST_CASE("Script.Read gives back a file of 4 MiB and refuses a longer one")
	{
		FScriptCommandTest Test;
		constexpr std::size_t LargestSize = 4 * 1024 * 1024;
		std::string Text(LargestSize, 'a');
		Test.PutFile("Source/Largest.h", Text);
		Text += 'a';
		Test.PutFile("Source/Large.h", Text);

		const FCommandResult Largest = Test.Read("Source/Largest.h");
		REQUIRE_MESSAGE(Largest.HasSucceeded(), Largest.GetError());
		CHECK(Largest.GetValue().FindMember("Text")->GetString().size() == LargestSize);
		CHECK(Test.Read("Source/Large.h").GetError() ==
			"The file was not read: \"Source/Large.h\" has 4194305 bytes, and a file of scripts at most 4194304, "
			"which is 4 MiB.");
	}

	TEST_CASE("Script.Delete deletes a file and leaves its folder")
	{
		FScriptCommandTest Test;
		Test.PutFile("Source/Doors/Door.h", "A door.");

		const FCommandResult Result = Test.Delete("Source/Doors/Door.h");

		REQUIRE_MESSAGE(Result.HasSucceeded(), Result.GetError());
		CHECK(Result.GetValue().IsNull());
		CHECK(ListTestDirectory(Test.GetPath("Source")) == std::vector<std::string>{"Doors"});
		CHECK(Test.Delete("Source/Doors/Door.h").GetError() ==
			"The file was not deleted: the project has no file \"Source/Doors/Door.h\".");
	}

#if defined(_WIN32)
	// Windows deletes no file that a program has open as this one does; Linux deletes any.
	TEST_CASE("Script.Delete says why the system does not delete a file")
	{
		FScriptCommandTest Test;
		Test.PutFile("Source/Door.h", "A door.");
		const std::ifstream Reader(Test.GetPath("Source/Door.h"));
		REQUIRE(Reader.is_open());

		const FCommandResult Result = Test.Delete("Source/Door.h");

		CHECK_FALSE(Result.HasSucceeded());
		CHECK(Result.GetError().starts_with("The file was not deleted: \"Source/Door.h\" cannot be removed: "));
		CHECK(Test.GetText("Source/Door.h") == "A door.");
	}
#endif

	TEST_CASE(
		"Script.List names the files of the scripts in the order of their paths, and no class where none is loaded")
	{
		FScriptCommandTest Test;
		CHECK(WriteTestJson(Test.Execute("Script.List").GetValue()) == R"({"Files":[],"Classes":[],"Stale":false})");

		// A name in capitals is a script to a build, though the commands that take a path refuse it.
		Test.PutFile("Source/Mover.h", "");
		Test.PutFile("Source/Mover.cpp", "");
		Test.PutFile("Source/Door.CPP", "");
		Test.PutFile("Source/Doors/Old.h", "");
		Test.PutFile("Source/apple.h", "");
		Test.PutFile("Source/Zebra.h", "");
		Test.PutFile("Source/Notes.txt", "");
		std::filesystem::create_directories(Test.GetPath("Source/Folder.h"));
		Test.PutFile("Other/Else.h", "");
		CHECK(WriteTestJson(Test.Execute("Script.List").GetValue()) ==
			R"({"Files":["Source/Door.CPP","Source/Doors/Old.h","Source/Mover.cpp","Source/Mover.h","Source/Zebra.h",)"
			R"("Source/apple.h"],"Classes":[],"Stale":true})");
	}

	TEST_CASE("Script.List names the classes of the scripts that are loaded, which stay when a file is deleted")
	{
		FLoadedScriptTest Test;
		CHECK(Test.List() == R"({"Files":["Source/Door.h"],"Classes":[],"Stale":true})");

		Test.Load("Second");
		std::string Classes;
		for (const WClass* const Class : Test.Editor.GetGameModule()->GetClasses())
		{
			Classes += std::format(R"({}{{"Name":"{}","Base":"{}"}})",
				Classes.empty() ? "" : ",",
				Class->GetName(),
				Class->GetSuperClass()->GetName());
		}
		CHECK(Classes.find(R"({"Name":"WTestGameMover","Base":"WScript"})") != std::string::npos);
		CHECK(Test.List() == R"({"Files":["Source/Door.h"],"Classes":[)" + Classes + R"(],"Stale":true})");

		REQUIRE(Test.Editor.ExecuteCommand("Script.Delete", MakeArguments({{"File", "Source/Door.h"}})).HasSucceeded());
		CHECK(Test.List() == R"({"Files":[],"Classes":[)" + Classes + R"(],"Stale":true})");
		CHECK(WClass::FindByName("WTestGameMover") != nullptr);
	}

	TEST_CASE("The commands for scripts need a project")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;

		CHECK(
			Editor.ExecuteCommand("Script.Create", MakeArguments({{"Name", "Mover"}})).GetError() == NoProjectSentence);
		CHECK(Editor.ExecuteCommand("Script.Write", MakeArguments({{"File", "Source/A.h"}, {"Text", ""}})).GetError() ==
			NoProjectSentence);
		CHECK(Editor.ExecuteCommand("Script.Read", MakeArguments({{"File", "Source/A.h"}})).GetError() ==
			NoProjectSentence);
		CHECK(Editor.ExecuteCommand("Script.Delete", MakeArguments({{"File", "Source/A.h"}})).GetError() ==
			NoProjectSentence);
		CHECK(Editor.ExecuteCommand("Script.List", FJsonValue()).GetError() == NoProjectSentence);
	}

	TEST_CASE("The commands for scripts work while a game plays, and are no steps of the history")
	{
		FScriptCommandTest Test;
		REQUIRE(Test.Execute("Entity.Create", R"({"Name": "Player"})").HasSucceeded());
		const std::vector<std::string> Steps = Test.Editor.GetHistory().GetUndoStepNames();
		REQUIRE(Steps.size() == 1);
		REQUIRE(Test.Create("Door").HasSucceeded());
		CHECK(Test.Editor.GetHistory().GetUndoStepNames() == Steps);

		REQUIRE(Test.Execute("Play.Start").HasSucceeded());
		CHECK(Test.Create("Mover").HasSucceeded());
		CHECK(Test.Replace("Source/Mover.h", "Text.").HasSucceeded());
		CHECK(Test.Read("Source/Mover.h").HasSucceeded());
		CHECK(Test.Delete("Source/Mover.h").HasSucceeded());
		CHECK(Test.Execute("Script.List").HasSucceeded());
		REQUIRE(Test.Execute("Play.Stop").HasSucceeded());

		CHECK(Test.Editor.GetHistory().GetUndoStepNames() == Steps);
		CHECK(ListTestDirectory(Test.GetPath("Source")) == std::vector<std::string>{"Door.cpp", "Door.h", "Mover.cpp"});
	}
}
