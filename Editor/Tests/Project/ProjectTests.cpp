#include "Project/Project.h"

#include "Core/FileHelper.h"
#include "Platform/UserDirectories.h"
#include "TestSupport/FatalErrorException.h"
#include "TestSupport/ScopedLogCapture.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "TestSupport/TestDirectoryListing.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <format>
#include <initializer_list>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

namespace
{
	/** Writes a file, which a test expects to work. */
	void WriteFile(const std::filesystem::path& Path, const std::string& Text)
	{
		std::string Error;
		const bool bSaved = FFileHelper::SaveStringToFile(Text, Path, Error);
		INFO("Error: ", Error);
		REQUIRE(bSaved);
	}

	/** Writes a project file of version 2 for the project Game, with what it lists as its plugins, as JSON text. */
	void WriteProject(const std::filesystem::path& Path, std::string_view Plugins)
	{
		WriteFile(Path,
			std::format(R"({{"Format": "WhiteWolfProject", "Version": 2, "Name": "Game", "Plugins": {}}})", Plugins));
	}

	/** Returns the text of a file, which a test expects to be there. */
	std::string ReadFile(const std::filesystem::path& Path)
	{
		std::string Text;
		std::string Error;
		const bool bRead = FFileHelper::LoadFileToString(Path, Text, Error);
		INFO("Error: ", Error);
		REQUIRE(bRead);
		return Text;
	}
}

TEST_SUITE("FProject")
{
	TEST_CASE("Create makes the directory, the project file and the content directory")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path ProjectDirectory = Directory.GetPath() / "Games" / "Tetris";
		std::string Error;

		const std::optional<FProject> Project = FProject::Create(ProjectDirectory, "My Tetris", Error);

		INFO("Error: ", Error);
		REQUIRE(Project.has_value());
		CHECK(Project->GetName() == "My Tetris");
		CHECK(Project->GetFile() == ProjectDirectory / "My Tetris.wwproject");
		CHECK(Project->GetDirectory() == ProjectDirectory);
		CHECK(Project->GetContentDirectory() == ProjectDirectory / "Content");
		CHECK(Project->GetSourceDirectory() == ProjectDirectory / "Source");
		CHECK(Project->GetIntermediateDirectory() == ProjectDirectory / "Intermediate");
		// A project has scripts once somebody writes one, and what is made from them once they are built.
		CHECK_FALSE(std::filesystem::exists(Project->GetSourceDirectory()));
		CHECK_FALSE(std::filesystem::exists(Project->GetIntermediateDirectory()));
		CHECK(std::filesystem::is_regular_file(Project->GetFile()));
		CHECK(std::filesystem::is_directory(Project->GetContentDirectory()));

		std::string Text;
		REQUIRE(FFileHelper::LoadFileToString(Project->GetFile(), Text, Error));
		CHECK(Text ==
			"{\n  \"Format\": \"WhiteWolfProject\",\n  \"Version\": 2,\n  \"Name\": \"My Tetris\",\n  \"Plugins\": "
			"[]\n}\n");
	}

	TEST_CASE("A new project enables no plugin, also when it is opened again")
	{
		const FScopedTempDirectory Directory;
		std::string Error;
		const std::optional<FProject> Created = FProject::Create(Directory.GetPath(), "Tetris", Error);
		REQUIRE_MESSAGE(Created.has_value(), Error);

		const std::optional<FProject> Opened = FProject::Open(Created->GetFile(), Error);

		REQUIRE_MESSAGE(Opened.has_value(), Error);
		CHECK(Created->GetPlugins().empty());
		CHECK(Opened->GetPlugins().empty());
	}

	TEST_CASE("A project that was created can be opened by its file or by its directory")
	{
		const FScopedTempDirectory Directory;
		std::string Error;
		const std::optional<FProject> Created = FProject::Create(Directory.GetPath(), "Tetris", Error);
		REQUIRE(Created.has_value());
		std::filesystem::path Path;

		SUBCASE("By its file")
		{
			Path = Created->GetFile();
		}
		SUBCASE("By its directory")
		{
			Path = Directory.GetPath();
		}

		const std::optional<FProject> Opened = FProject::Open(Path, Error);

		INFO("Error: ", Error);
		REQUIRE(Opened.has_value());
		CHECK(Opened->GetName() == "Tetris");
		CHECK(Opened->GetFile() == Created->GetFile());
		CHECK(Opened->GetContentDirectory() == Directory.GetPath() / "Content");
	}

	TEST_CASE("Create refuses a name that could not name a file, and creates nothing")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path ProjectDirectory = Directory.GetPath() / "Game";
		std::string Name;

		SUBCASE("No name")
		{
			Name = "";
		}
		SUBCASE("Spaces only")
		{
			Name = "   ";
		}
		SUBCASE("A slash")
		{
			Name = "Games/Tetris";
		}
		SUBCASE("A dot")
		{
			Name = "Tetris.2";
		}
		SUBCASE("A colon")
		{
			Name = "Tetris: The Game";
		}

		std::string Error;
		CHECK_FALSE(FProject::Create(ProjectDirectory, Name, Error).has_value());

		CHECK(Error.find("cannot be the name of a project") != std::string::npos);
		CHECK_FALSE(std::filesystem::exists(ProjectDirectory));
	}

	TEST_CASE("Create refuses a name that Windows takes for a device, on every system, and creates nothing")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path ProjectDirectory = Directory.GetPath() / "Game";

		for (const char* const Name : {"aux", "NUL", "Com1"})
		{
			CAPTURE(Name);
			std::string Error;
			CHECK_FALSE(FProject::Create(ProjectDirectory, Name, Error).has_value());
			CHECK(Error.starts_with(std::format("\"{}\" cannot be the name of a project: it is the device ", Name)));
			CHECK_FALSE(std::filesystem::exists(ProjectDirectory));
		}

		// A name that only begins like a device's is a name like any other.
		std::string Error;
		CHECK(FProject::Create(ProjectDirectory, "Auxiliary", Error).has_value());
	}

	TEST_CASE("Create refuses a directory that it cannot use")
	{
		const FScopedTempDirectory Directory;
		std::string Error;

		SUBCASE("A directory that holds a project already")
		{
			REQUIRE(FProject::Create(Directory.GetPath(), "First", Error).has_value());

			CHECK_FALSE(FProject::Create(Directory.GetPath(), "Second", Error).has_value());

			CHECK(Error.find("holds a project already") != std::string::npos);
			CHECK_FALSE(std::filesystem::exists(Directory.GetPath() / "Second.wwproject"));
		}
		SUBCASE("A file")
		{
			WriteFile(Directory.GetPath() / "Notes.txt", "Not a directory");

			CHECK_FALSE(FProject::Create(Directory.GetPath() / "Notes.txt", "Game", Error).has_value());

			CHECK(Error.find("is a file, not a directory") != std::string::npos);
		}
		SUBCASE("No directory")
		{
			CHECK_FALSE(FProject::Create(std::filesystem::path(), "Game", Error).has_value());

			CHECK(Error == "a project needs a directory");
		}
	}

	TEST_CASE("A directory with other files in it can become a project")
	{
		const FScopedTempDirectory Directory;
		WriteFile(Directory.GetPath() / "Readme.txt", "Already here");
		std::string Error;

		CHECK(FProject::Create(Directory.GetPath(), "Game", Error).has_value());
		CHECK(std::filesystem::exists(Directory.GetPath() / "Readme.txt"));
	}

	TEST_CASE("Open says why it cannot open a project")
	{
		const FScopedTempDirectory Directory;
		std::filesystem::path Path = Directory.GetPath() / "Game.wwproject";
		std::string ExpectedReason;

		SUBCASE("A file that does not exist")
		{
			ExpectedReason = "cannot open";
		}
		SUBCASE("A directory without a project file")
		{
			Path = Directory.GetPath();
			ExpectedReason = "holds no project file (.wwproject)";
		}
		SUBCASE("A directory with two project files")
		{
			WriteFile(
				Directory.GetPath() / "A.wwproject", R"({"Format": "WhiteWolfProject", "Version": 1, "Name": "A"})");
			WriteFile(
				Directory.GetPath() / "B.wwproject", R"({"Format": "WhiteWolfProject", "Version": 1, "Name": "B"})");
			Path = Directory.GetPath();
			ExpectedReason = "holds 2 project files; say which one";
		}
		SUBCASE("A file that is not JSON")
		{
			WriteFile(Path, "{ not JSON");
			ExpectedReason = "is not a project file: ";
		}
		SUBCASE("A file of another format")
		{
			WriteFile(Path, R"({"Format": "WhiteWolfScene", "Version": 1, "Name": "Game"})");
			ExpectedReason = "is not a project file: it lacks \"Format\": \"WhiteWolfProject\"";
		}
		SUBCASE("A file that is not an object")
		{
			WriteFile(Path, "[1, 2, 3]");
			ExpectedReason = "is not a project file: it lacks \"Format\": \"WhiteWolfProject\"";
		}
		SUBCASE("A file without a version")
		{
			WriteFile(Path, R"({"Format": "WhiteWolfProject", "Name": "Game"})");
			ExpectedReason = "does not say which version of the project format it is";
		}
		SUBCASE("A file of a later version")
		{
			WriteFile(Path, R"({"Format": "WhiteWolfProject", "Version": 3, "Name": "Game", "Plugins": []})");
			ExpectedReason = "is of version 3 of the project format, and this editor reads up to version 2";
		}
		SUBCASE("A file without a name")
		{
			WriteFile(Path, R"({"Format": "WhiteWolfProject", "Version": 1})");
			ExpectedReason = "does not give the project a name";
		}
		SUBCASE("A file with an empty name")
		{
			WriteFile(Path, R"({"Format": "WhiteWolfProject", "Version": 1, "Name": ""})");
			ExpectedReason = "does not give the project a name";
		}

		std::string Error;
		CHECK_FALSE(FProject::Open(Path, Error).has_value());

		INFO("Error: ", Error);
		CHECK(Error.find(ExpectedReason) != std::string::npos);
	}

	TEST_CASE("The place suggested for a first project is a directory of the engine's in the user's documents")
	{
		const std::filesystem::path Documents = FUserDirectories::GetDocumentsDirectory();

		const std::filesystem::path Location = FProject::GetDefaultLocation();

		if (Documents.empty())
		{
			// A system that does not say where a person's documents are has no place to suggest.
			CHECK(Location.empty());
		}
		else
		{
			CHECK(Location == Documents / "White Wolf Projects");
		}
	}

	TEST_CASE("The name of a project is what its file says, whatever the file is called")
	{
		const FScopedTempDirectory Directory;
		WriteFile(Directory.GetPath() / "Renamed.wwproject",
			R"({"Format": "WhiteWolfProject", "Version": 1, "Name": "The Real Name"})");
		std::string Error;

		const std::optional<FProject> Project = FProject::Open(Directory.GetPath(), Error);

		REQUIRE(Project.has_value());
		CHECK(Project->GetName() == "The Real Name");
	}

	TEST_CASE("A project file of version 1 opens with no plugins, whatever it says of them")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path Path = Directory.GetPath() / "Old.wwproject";
		std::string Text;

		SUBCASE("A file that an older build wrote")
		{
			Text = R"({"Format": "WhiteWolfProject", "Version": 1, "Name": "Old"})";
		}
		SUBCASE("A file that names plugins, which version 1 does not have")
		{
			Text = R"({"Format": "WhiteWolfProject", "Version": 1, "Name": "Old", "Plugins": ["TestPluginBase"]})";
		}
		SUBCASE("A file whose plugins version 2 would refuse")
		{
			Text = R"({"Format": "WhiteWolfProject", "Version": 1, "Name": "Old", "Plugins": 7})";
		}
		WriteFile(Path, Text);
		std::string Error;

		const std::optional<FProject> Project = FProject::Open(Path, Error);

		REQUIRE_MESSAGE(Project.has_value(), Error);
		CHECK(Project->GetName() == "Old");
		CHECK(Project->GetPlugins().empty());
	}

	TEST_CASE("The plugins of a project are read as its file names them, in the order of their names")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path Path = Directory.GetPath() / "Game.wwproject";
		WriteProject(Path, R"(["TestPluginDependent", "ChronoPhysics", "Audio2"])");
		std::string Error;

		const std::optional<FProject> Project = FProject::Open(Path, Error);

		REQUIRE_MESSAGE(Project.has_value(), Error);
		CHECK(Project->GetPlugins() == std::vector<std::string>{"Audio2", "ChronoPhysics", "TestPluginDependent"});
	}

	TEST_CASE("Open refuses a project file whose plugins cannot be read, and says why")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path Path = Directory.GetPath() / "Game.wwproject";
		const std::string File = FFileHelper::PathToUtf8(Path);
		std::string ExpectedError;

		SUBCASE("No plugins in a file of version 2")
		{
			WriteFile(Path, R"({"Format": "WhiteWolfProject", "Version": 2, "Name": "Game"})");
			ExpectedError = std::format("'{}' does not say which plugins the project enables", File);
		}
		SUBCASE("The name of a plugin in the place of the list")
		{
			WriteProject(Path, R"("ChronoPhysics")");
			ExpectedError =
				std::format("\"Plugins\" in '{}' must be an array of the names of plugins, not a string", File);
		}
		SUBCASE("Null in the place of the list")
		{
			WriteProject(Path, "null");
			ExpectedError = std::format("\"Plugins\" in '{}' must be an array of the names of plugins, not null", File);
		}
		SUBCASE("A number among the names")
		{
			WriteProject(Path, R"(["ChronoPhysics", 7])");
			ExpectedError =
				std::format("\"Plugins\" in '{}' must hold the names of plugins and nothing else, not a number", File);
		}
		SUBCASE("A name with a space in it")
		{
			WriteProject(Path, R"(["Chrono Physics"])");
			ExpectedError =
				std::format("\"Plugins\" in '{}' holds \"Chrono Physics\", which no plugin can be called", File);
		}
		SUBCASE("An empty name")
		{
			WriteProject(Path, R"([""])");
			ExpectedError = std::format("\"Plugins\" in '{}' holds \"\", which no plugin can be called", File);
		}
		SUBCASE("The name of one of the engine's own libraries")
		{
			WriteProject(Path, R"(["WhiteWolfEngine"])");
			ExpectedError =
				std::format("\"Plugins\" in '{}' holds \"WhiteWolfEngine\", which no plugin can be called", File);
		}
		SUBCASE("A plugin named twice")
		{
			WriteProject(Path, R"(["ChronoPhysics", "TestPluginBase", "ChronoPhysics"])");
			ExpectedError = std::format("\"Plugins\" in '{}' holds the plugin ChronoPhysics twice", File);
		}
		std::string Error;

		CHECK_FALSE(FProject::Open(Path, Error).has_value());

		CHECK(Error == ExpectedError);
	}

	TEST_CASE("Save writes the name of a project and its plugins, in the order of their names, in version 2")
	{
		const FScopedTempDirectory Directory;
		std::string Error;
		std::optional<FProject> Project = FProject::Create(Directory.GetPath(), "My Game", Error);
		REQUIRE_MESSAGE(Project.has_value(), Error);
		Project->SetPlugins({"TestPluginDependent", "ChronoPhysics"});

		const bool bSaved = Project->Save(Error);

		REQUIRE_MESSAGE(bSaved, Error);
		CHECK(Project->GetPlugins() == std::vector<std::string>{"ChronoPhysics", "TestPluginDependent"});
		CHECK(ReadFile(Project->GetFile()) ==
			"{\n  \"Format\": \"WhiteWolfProject\",\n  \"Version\": 2,\n  \"Name\": \"My Game\",\n  \"Plugins\": "
			"[\"ChronoPhysics\", \"TestPluginDependent\"]\n}\n");
		const std::optional<FProject> Opened = FProject::Open(Project->GetFile(), Error);
		REQUIRE_MESSAGE(Opened.has_value(), Error);
		CHECK(Opened->GetName() == "My Game");
		CHECK(Opened->GetPlugins() == Project->GetPlugins());
	}

	TEST_CASE("Save writes a project of version 1 in version 2, with its name and none of the plugins it names")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path Path = Directory.GetPath() / "Renamed.wwproject";
		WriteFile(Path,
			R"({"Format": "WhiteWolfProject", "Plugins": ["TestPluginBase"], "Version": 1, "Name": "The Real Name",
				"Notes": "By hand"})");
		std::string Error;
		const std::optional<FProject> Project = FProject::Open(Path, Error);
		REQUIRE_MESSAGE(Project.has_value(), Error);

		const bool bSaved = Project->Save(Error);

		REQUIRE_MESSAGE(bSaved, Error);
		// Version 1 had no "Plugins": the project's plugins, none, are written in its place, once. What else the file
		// had that this build does not know is kept.
		CHECK(ReadFile(Path) ==
			"{\n  \"Format\": \"WhiteWolfProject\",\n  \"Version\": 2,\n  \"Name\": \"The Real Name\",\n  \"Plugins\": "
			"[],\n  \"Notes\": \"By hand\"\n}\n");
		const std::optional<FProject> Opened = FProject::Open(Path, Error);
		REQUIRE_MESSAGE(Opened.has_value(), Error);
		CHECK(Opened->GetPlugins().empty());
	}

	TEST_CASE("Save keeps the keys of a project file that this build does not know, after its own, in their order")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path Path = Directory.GetPath() / "Game.wwproject";
		WriteFile(Path,
			R"({"Startup": "Scenes/Menu.wwscene", "Format": "WhiteWolfProject", "Version": 2, "Name": "Game",
				"Plugins": ["TestPluginBase"], "Authors": ["Ann", "Bob"]})");
		std::string Error;
		std::optional<FProject> Project = FProject::Open(Path, Error);
		REQUIRE_MESSAGE(Project.has_value(), Error);
		Project->SetPlugins({"TestPluginDependent", "TestPluginBase"});

		const bool bSaved = Project->Save(Error);

		REQUIRE_MESSAGE(bSaved, Error);
		CHECK(ReadFile(Path) ==
			"{\n  \"Format\": \"WhiteWolfProject\",\n  \"Version\": 2,\n  \"Name\": \"Game\",\n  \"Plugins\": "
			"[\"TestPluginBase\", \"TestPluginDependent\"],\n  \"Startup\": \"Scenes/Menu.wwscene\",\n  \"Authors\": "
			"[\"Ann\", \"Bob\"]\n}\n");
	}

	TEST_CASE("SetPlugins changes the plugins of a project and not its file, which Save writes")
	{
		const FScopedTempDirectory Directory;
		std::string Error;
		std::optional<FProject> Project = FProject::Create(Directory.GetPath(), "Game", Error);
		REQUIRE_MESSAGE(Project.has_value(), Error);
		const std::string Created = ReadFile(Project->GetFile());

		Project->SetPlugins({"ChronoPhysics"});

		CHECK(Project->GetPlugins() == std::vector<std::string>{"ChronoPhysics"});
		CHECK(ReadFile(Project->GetFile()) == Created);

		Project->SetPlugins({});

		CHECK(Project->GetPlugins().empty());
	}

	TEST_CASE("SetPlugins takes a name that no plugin can have, or a plugin given twice, for a mistake of the code")
	{
		const FScopedLogCapture Capture;
		const FScopedTempDirectory Directory;
		std::string Error;
		std::optional<FProject> Project = FProject::Create(Directory.GetPath(), "Game", Error);
		REQUIRE_MESSAGE(Project.has_value(), Error);
		std::vector<std::string> Names;

		SUBCASE("A name that no plugin can have")
		{
			Names = {"ChronoPhysics", "Chrono Physics"};
		}
		SUBCASE("A plugin given twice")
		{
			Names = {"TestPluginBase", "ChronoPhysics", "TestPluginBase"};
		}

		CHECK_THROWS_AS(Project->SetPlugins(Names), FFatalErrorException);
		CHECK(Project->GetPlugins().empty());
	}

	TEST_CASE("Save fails with the reason where a folder stands in place of the project file, and leaves it")
	{
		const FScopedTempDirectory Directory;
		std::string Error;
		std::optional<FProject> Project = FProject::Create(Directory.GetPath(), "Game", Error);
		REQUIRE_MESSAGE(Project.has_value(), Error);
		// A file cannot take the place of a folder with something in it, on any system.
		std::filesystem::remove(Project->GetFile());
		WriteFile(Project->GetFile() / "Notes.txt", "Kept");
		Project->SetPlugins({"ChronoPhysics"});

		CHECK_FALSE(Project->Save(Error));

		CHECK(Error.starts_with(std::format("cannot replace '{}': ", FFileHelper::PathToUtf8(Project->GetFile()))));
		CHECK(ReadFile(Project->GetFile() / "Notes.txt") == "Kept");
		CHECK(ListTestDirectory(Directory.GetPath()) ==
			std::vector<std::string>{"Content", "Game.wwproject", "Game.wwproject/Notes.txt"});
	}
}
