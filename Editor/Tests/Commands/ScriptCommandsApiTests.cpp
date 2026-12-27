#include "Commands/CommandResult.h"
#include "Core/FileHelper.h"
#include "Editor.h"
#include "Json/JsonValue.h"
#include "Json/JsonWriter.h"
#include "Object/Class.h"
#include "Plugins/PluginManager.h"
#include "Scripting/GameModule.h"
#include "Scripts/ScriptBuildDescription.h"
#include "Scripts/TestScriptBuilds.h"
#include "TestEditorObjects.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "TestSupport/ScopedTestPlugins.h"
#include "TestSupport/TestFolderLinks.h"

#include <doctest/doctest.h>

#include <algorithm>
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
	/** An editor without a project that is asked what a script can use of the engine. */
	struct FScriptApiTest
	{
		FCommandResult ListClass(const std::string& Name)
		{
			FJsonValue Arguments = FJsonValue::MakeObject();
			Arguments.SetMember("Class", Name);
			return Editor.ExecuteCommand("Script.ListApi", Arguments);
		}

		/** Returns the entry of a class, asked for alone. */
		FJsonValue DescribeClass(const std::string& Name)
		{
			CAPTURE(Name);
			const FCommandResult Result = ListClass(Name);
			REQUIRE_MESSAGE(Result.HasSucceeded(), Result.GetError());
			const FJsonValue* const Classes = Result.GetValue().FindMember("Classes");
			REQUIRE(Classes != nullptr);
			REQUIRE(Classes->GetElements().size() == 1);
			CHECK(*Classes->GetElements().front().FindMember("Name") == FJsonValue(Name));
			return Classes->GetElements().front();
		}

		FCommandResult ReadHeader(const std::string& Header)
		{
			FJsonValue Arguments = FJsonValue::MakeObject();
			Arguments.SetMember("Header", Header);
			return Editor.ExecuteCommand("Script.ReadEngineHeader", Arguments);
		}

		void CheckHeaderRefused(const std::string& Header, const std::string& Reason)
		{
			CAPTURE(Header);
			CHECK(ReadHeader(Header).GetError() == "The header was not read: " + Reason + ".");
		}

		FScopedEditorTest EditorTest;
		FEditor Editor;
	};

	/** Returns the entry of a name in one of the lists of a class, or null for one that is not in it. */
	FJsonValue FindEntry(const FJsonValue& Class, std::string_view List, std::string_view Name)
	{
		const FJsonValue* const Entries = Class.FindMember(List);
		REQUIRE(Entries != nullptr);
		for (const FJsonValue& Entry : Entries->GetElements())
		{
			if (*Entry.FindMember("Name") == FJsonValue(Name))
			{
				return Entry;
			}
		}
		return FJsonValue();
	}

	/** Returns the names of the classes that Script.ListApi lists when it is asked for no class. */
	std::vector<std::string> ListClassNames(FEditor& Editor)
	{
		const FCommandResult Result = Editor.ExecuteCommand("Script.ListApi", FJsonValue());
		REQUIRE_MESSAGE(Result.HasSucceeded(), Result.GetError());
		std::vector<std::string> Names;
		for (const FJsonValue& Class : Result.GetValue().FindMember("Classes")->GetElements())
		{
			Names.push_back(Class.FindMember("Name")->GetString());
		}
		return Names;
	}

	bool Contains(const std::vector<std::string>& Names, std::string_view Name)
	{
		return std::ranges::find(Names, Name) != Names.end();
	}

	std::string DescribeBadHeader(std::string_view Header)
	{
		return std::format(
			R"("{}" is not a path from the engine's Engine/Public as "Core/Version.h" is, of names with )"
			R"("/" between them, none of which is empty, "." or ".." or has a "\" or a ":" in it)",
			Header);
	}

	std::string DescribeOtherClass(std::string_view Name)
	{
		return std::format("The class was not listed: \"{}\" is not a class that a script can name, which are the "
						   "classes of the engine and those of the scripts that are loaded.",
			Name);
	}

	/** The engine's own description of its build, to name other directories in. */
	FJsonValue ReadEngineDescription()
	{
		std::string Text;
		std::string Error;
		const bool bIsRead = FFileHelper::LoadFileToString(FScriptBuildDescription::GetEngineFile(), Text, Error);
		REQUIRE_MESSAGE(bIsRead, Error);
		return ParseTestJson(Text);
	}

	void WriteFile(const std::filesystem::path& File, std::string_view Text)
	{
		std::string Error;
		const bool bIsWritten = FFileHelper::SaveStringToFile(Text, File, Error);
		REQUIRE_MESSAGE(bIsWritten, Error);
	}

	/** Has an editor take the sources of the engine to be in another directory, and returns the description's file. */
	std::filesystem::path MoveEngineSources(
		FEditor& Editor, const FScopedTempDirectory& Directory, const std::filesystem::path& SourceDirectory)
	{
		FJsonValue Description = ReadEngineDescription();
		Description.SetMember("EngineSourceDirectory", FFileHelper::PathToUtf8(SourceDirectory));
		const std::filesystem::path File = Directory.GetPath() / "GameModule.json";
		WriteFile(File, FJsonWriter::Write(Description));
		Editor.SetScriptBuildDescription(File);
		return File;
	}
}

TEST_SUITE("Script API commands")
{
	TEST_CASE("Script.ListApi describes a class with its base, its functions and its properties, without a project")
	{
		FScriptApiTest Test;
		REQUIRE(Test.Editor.GetProject() == nullptr);

		const FJsonValue Entity = Test.DescribeClass("WEntity");

		CHECK(*Entity.FindMember("Base") == FJsonValue("WObject"));
		CHECK(*Entity.FindMember("Abstract") == FJsonValue(false));
		CHECK(WriteTestJson(FindEntry(Entity, "Functions", "SetParent")) == WriteTestJson(ParseTestJson(R"({
			"Name": "SetParent", "Kind": "Callable", "Category": "Hierarchy",
			"Parameters": [{"Name": "NewParent", "Type": "TObjectPtr<WEntity>"},
				{"Name": "TransformRule", "Type": "ETransformRule"}],
			"Returns": "bool"})")));
		CHECK(WriteTestJson(FindEntry(Entity, "Functions", "SetName")) == WriteTestJson(ParseTestJson(R"({
			"Name": "SetName", "Kind": "Callable", "Category": "Entity",
			"Parameters": [{"Name": "NewName", "Type": "std::string"}], "Returns": null})")));
		CHECK(WriteTestJson(FindEntry(Test.DescribeClass("WRigidBodyComponent"), "Properties", "Mass")) ==
			WriteTestJson(
				ParseTestJson(R"({"Name": "Mass", "Type": "float", "Access": "ReadWrite", "Category": "Physics"})")));
	}

	TEST_CASE(
		"Script.ListApi tells a function that changes nothing, a property that is only read and an abstract class")
	{
		FScriptApiTest Test;

		const FJsonValue Scene = Test.DescribeClass("WScene");
		CHECK(*FindEntry(Scene, "Functions", "GetOriginRebaseDistance").FindMember("Kind") == FJsonValue("Pure"));
		CHECK(*FindEntry(Scene, "Functions", "SetOriginRebaseDistance").FindMember("Kind") == FJsonValue("Callable"));
		// A property that scripts have no access to is not listed, though it is saved.
		REQUIRE(WClass::FindByName("WScene")->FindProperty("OriginRebaseDistance") != nullptr);
		CHECK(FindEntry(Scene, "Properties", "OriginRebaseDistance").IsNull());

		const FJsonValue Collider = Test.DescribeClass("WColliderComponent");
		CHECK(*Collider.FindMember("Abstract") == FJsonValue(true));
		CHECK(*FindEntry(Collider, "Properties", "Friction").FindMember("Access") == FJsonValue("ReadOnly"));
		// What a class inherits is said of its base.
		const FJsonValue Box = Test.DescribeClass("WBoxColliderComponent");
		CHECK(FindEntry(Box, "Properties", "Friction").IsNull());
		REQUIRE(WClass::FindByName("WBoxColliderComponent")->FindFunction("GetOwner") != nullptr);
		CHECK(FindEntry(Box, "Functions", "GetOwner").IsNull());

		CHECK(Test.DescribeClass("WObject").FindMember("Base")->IsNull());
	}

	TEST_CASE("Script.ListApi marks the parameters through which a function returns values, and no other")
	{
		FScriptApiTest Test;

		const FJsonValue RayCast = FindEntry(Test.DescribeClass("WScene"), "Functions", "RayCastPhysics");

		// It warns of what it refuses, so it is no pure function, though it is const.
		CHECK(*RayCast.FindMember("Kind") == FJsonValue("Callable"));
		CHECK(WriteTestJson(*RayCast.FindMember("Parameters")) == WriteTestJson(ParseTestJson(R"([
			{"Name": "Start", "Type": "FVector"},
			{"Name": "Direction", "Type": "FVector3f"},
			{"Name": "MaxDistance", "Type": "double"},
			{"Name": "OutEntity", "Type": "TObjectPtr<WEntity>", "Out": true},
			{"Name": "OutPoint", "Type": "FVector", "Out": true},
			{"Name": "OutNormal", "Type": "FVector3f", "Out": true}])")));
	}

	TEST_CASE(
		"Script.ListApi lists the classes of the engine and of the loaded scripts, and none of a plugin or a test")
	{
		// Before the editor, which is destroyed with the project open, and so leaves no plugin active, first.
		const FScopedTestPlugins Plugins;
		const FScopedEditorTest EditorTest;
		const FScriptBuildTest Build;
		FEditor Editor;
		Build.OpenIn(Editor);
		std::string Error;
		REQUIRE(Editor.LoadGameModule(Build.StageModule("First"), Error));
		REQUIRE(FPluginManager::Activate({"TestPluginBase"}, Error));
		REQUIRE(WClass::FindByName("WTestPluginComponent") != nullptr);
		REQUIRE(WClass::FindByName("WEditorTestGadgetComponent") != nullptr);

		const std::vector<std::string> Names = ListClassNames(Editor);

		// A class comes after its base.
		REQUIRE(Contains(Names, "WObject"));
		REQUIRE(Contains(Names, "WEntity"));
		REQUIRE(Contains(Names, "WScript"));
		REQUIRE(Contains(Names, "WTestGameMover"));
		CHECK(std::ranges::find(Names, "WObject") < std::ranges::find(Names, "WEntity"));
		CHECK(std::ranges::find(Names, "WScript") < std::ranges::find(Names, "WTestGameMover"));
		CHECK_FALSE(Contains(Names, "WTestPluginComponent"));
		CHECK_FALSE(Contains(Names, "WEditorTestGadgetComponent"));

		// Every class of the engine's library is one, and so is every class of the scripts.
		std::size_t ExpectedCount = Editor.GetGameModule()->GetClasses().size();
		for (const WClass* const Class : WClass::GetAllClasses())
		{
			ExpectedCount += Class->GetModuleFile() == WClass::FindByName("WScene")->GetModuleFile() ? std::size_t{1}
																									 : std::size_t{0};
		}
		CHECK(Names.size() == ExpectedCount);

		// Of the functions of a class, those that scripts call are listed, and one that is reflected alone is not.
		REQUIRE(WClass::FindByName("WTestGameCounter")->FindFunction("ResetCount") != nullptr);
		const FCommandResult Counter =
			Editor.ExecuteCommand("Script.ListApi", ParseTestJson(R"({"Class": "WTestGameCounter"})"));
		REQUIRE_MESSAGE(Counter.HasSucceeded(), Counter.GetError());
		const FJsonValue::FArray& Entries = Counter.GetValue().FindMember("Classes")->GetElements();
		REQUIRE(Entries.size() == 1);
		CHECK(WriteTestJson(*Entries.front().FindMember("Functions")) == WriteTestJson(ParseTestJson(R"([{
			"Name": "AddToCount", "Kind": "Callable", "Category": "Test",
			"Parameters": [{"Name": "Amount", "Type": "int32"}], "Returns": "int32"}])")));
	}

	TEST_CASE("Script.ListApi refuses a class of a test or a plugin, and a name that no class has")
	{
		const FScopedTestPlugins Plugins;
		FScriptApiTest Test;
		std::string Error;
		REQUIRE(FPluginManager::Activate({"TestPluginBase"}, Error));

		CHECK(Test.ListClass("WEditorTestGadgetComponent").GetError() ==
			DescribeOtherClass("WEditorTestGadgetComponent"));
		CHECK(Test.ListClass("WTestPluginComponent").GetError() == DescribeOtherClass("WTestPluginComponent"));
		CHECK(Test.ListClass("WNoSuchClass").GetError() == DescribeOtherClass("WNoSuchClass"));
		// Not loaded here.
		CHECK(Test.ListClass("WTestGameMover").GetError() == DescribeOtherClass("WTestGameMover"));
	}

	TEST_CASE("Script.ReadEngineHeader gives the text of a header of the engine as it is on disk, without a project")
	{
		FScriptApiTest Test;
		REQUIRE(Test.Editor.GetProject() == nullptr);
		const FJsonValue Description = ReadEngineDescription();
		const std::filesystem::path Sources =
			FFileHelper::PathFromUtf8(Description.FindMember("EngineSourceDirectory")->GetString());
		std::string Text;
		std::string Error;
		REQUIRE(FFileHelper::LoadFileToString(Sources / "Engine" / "Public" / "Core" / "Version.h", Text, Error));

		const FCommandResult Result = Test.ReadHeader("Core/Version.h");

		REQUIRE_MESSAGE(Result.HasSucceeded(), Result.GetError());
		FJsonValue Expected = FJsonValue::MakeObject();
		Expected.SetMember("Header", "Core/Version.h");
		Expected.SetMember("Text", Text);
		CHECK(WriteTestJson(Result.GetValue()) == WriteTestJson(Expected));
	}

	TEST_CASE("Script.ReadEngineHeader refuses what is no path of a header of the engine")
	{
		FScriptApiTest Test;

		for (const std::string& Header : {std::string("../Private/Core/Version.cpp"),
				 std::string("../Public/Core/Version.h"),
				 std::string("/Core/Version.h"),
				 std::string("C:Core/Version.h"),
				 std::string("C:/Core/Version.h"),
				 std::string("Core/./Version.h"),
				 std::string("Core//Version.h"),
				 std::string("Core\\Version.h"),
				 std::string()})
		{
			Test.CheckHeaderRefused(Header, DescribeBadHeader(Header));
		}
		for (const std::string& Header :
			{std::string("Core/Version.cpp"), std::string("Core/Version.H"), std::string("Core")})
		{
			Test.CheckHeaderRefused(Header,
				std::format(
					"\"{}\" does not end in \".h\", in small letters, as the headers of the engine do", Header));
		}
		Test.CheckHeaderRefused("Core/Missing.h", "the engine has no header \"Core/Missing.h\"");
		Test.CheckHeaderRefused("Core/.h", "the engine has no header \"Core/.h\"");
	}

	TEST_CASE(
		"Script.ReadEngineHeader reads through no link out of Engine/Public, no folder and no text that is not UTF-8")
	{
		const FScopedTempDirectory Directory;
		FScriptApiTest Test;
		const std::filesystem::path Sources = Directory.GetPath() / "Sources";
		const std::filesystem::path Public = Sources / "Engine" / "Public";
		WriteFile(Public / "Core" / "Version.h", "A header.\n");
		WriteFile(Public / "Core" / "Broken.h", "\xFF\xFE");
		WriteFile(Sources / "Engine" / "Private" / "Secret.h", "No header of a script.\n");
		std::filesystem::create_directories(Public / "Core" / "Folder.h");
		REQUIRE(MakeTestFolderLink(Public / "Out", Sources / "Engine" / "Private"));
		REQUIRE(MakeTestFolderLink(Public / "Inside", Public / "Core"));
		MoveEngineSources(Test.Editor, Directory, Sources);

		const std::filesystem::path Secret = std::filesystem::canonical(Sources / "Engine" / "Private" / "Secret.h");
		Test.CheckHeaderRefused("Out/Secret.h",
			std::format("\"Out/Secret.h\" leads out of the engine's Engine/Public, through a link to '{}'",
				FFileHelper::PathToUtf8(Secret)));
		Test.CheckHeaderRefused("Core/Folder.h", "the engine has no header \"Core/Folder.h\"");
		Test.CheckHeaderRefused("Core/Broken.h", "\"Core/Broken.h\" is not UTF-8 text");

		// A link that stays inside is a folder like any other.
		for (const std::string& Header : {std::string("Core/Version.h"), std::string("Inside/Version.h")})
		{
			CAPTURE(Header);
			const FCommandResult Result = Test.ReadHeader(Header);
			REQUIRE_MESSAGE(Result.HasSucceeded(), Result.GetError());
			CHECK(*Result.GetValue().FindMember("Text") == FJsonValue("A header.\n"));
		}
	}

	TEST_CASE("Script.ReadEngineHeader says what a build says where the engine's build or its sources are gone")
	{
		const FScopedEditorTest EditorTest;
		const FScopedTempDirectory Directory;
		const FScriptBuildTest Build;
		FEditor Editor;
		Build.OpenIn(Editor);
		const FJsonValue Arguments = ParseTestJson(R"({"Header": "Core/Version.h"})");

		const std::filesystem::path Gone = Directory.GetPath() / "Gone";
		const std::filesystem::path File = MoveEngineSources(Editor, Directory, Gone);
		std::string BuildError;
		REQUIRE_FALSE(Editor.StartScriptBuild(BuildError));
		CHECK(BuildError ==
			std::format("the sources that the engine was built from are not there any more: '{}'",
				FFileHelper::PathToUtf8(Gone)));
		CHECK(Editor.ExecuteCommand("Script.ReadEngineHeader", Arguments).GetError() ==
			"The header was not read: " + BuildError + ".");

		WriteFile(File, "{}");
		REQUIRE_FALSE(Editor.StartScriptBuild(BuildError));
		CHECK(BuildError.find("this does not say what a game module is built with") != std::string::npos);
		CHECK(Editor.ExecuteCommand("Script.ReadEngineHeader", Arguments).GetError() ==
			"The header was not read: " + BuildError + ".");

		// The header can be read where what else a build needs is gone.
		FJsonValue Description = ReadEngineDescription();
		Description.SetMember("CMake", FFileHelper::PathToUtf8(Gone));
		Description.SetMember("CxxCompiler", FFileHelper::PathToUtf8(Gone));
		WriteFile(File, FJsonWriter::Write(Description));
		REQUIRE_FALSE(Editor.StartScriptBuild(BuildError));
		CHECK(Editor.ExecuteCommand("Script.ReadEngineHeader", Arguments).HasSucceeded());
	}
}
