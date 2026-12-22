#include "Assets/ContentIndex.h"

#include "Assets/ContentKind.h"
#include "Core/FileHelper.h"
#include "Logging/LogMessage.h"
#include "Logging/LogVerbosity.h"
#include "TestSupport/ScopedLogCapture.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "TestSupport/TestFolderLinks.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace
{
	/** Writes a file with the given text, and the folders above it. What a file holds the index never reads. */
	void WriteFile(const std::filesystem::path& Path, std::string_view Text = "")
	{
		std::filesystem::create_directories(Path.parent_path());
		std::ofstream Stream(Path, std::ios::out | std::ios::binary | std::ios::trunc);
		REQUIRE(Stream.is_open());
		Stream.write(Text.data(), static_cast<std::streamsize>(Text.size()));
	}

	/** Returns the paths of the files of an index, in its order. */
	std::vector<std::string> GetPaths(const FContentIndex& Index)
	{
		std::vector<std::string> Paths;
		for (const FContentIndex::FFile& File : Index.GetFiles())
		{
			Paths.push_back(File.Path);
		}
		return Paths;
	}

	/** Returns the kind of the file of an index with the given path; the test fails if it has none. */
	EContentKind GetKind(const FContentIndex& Index, std::string_view Path)
	{
		const std::vector<FContentIndex::FFile>& Files = Index.GetFiles();
		const auto Found = std::ranges::find(Files, Path, &FContentIndex::FFile::Path);
		INFO("File: ", std::string(Path));
		REQUIRE(Found != Files.end());
		return Found->Kind;
	}
}

TEST_SUITE("FContentIndex")
{
	TEST_CASE("FindKindOfFile knows a file by the end of its name, as the asset manager and the scenes do")
	{
		CHECK(FContentIndex::FindKindOfFile("Models/Crate.glb") == EContentKind::Model);
		CHECK(FContentIndex::FindKindOfFile("Crate.gltf") == EContentKind::Model);
		CHECK(FContentIndex::FindKindOfFile("Crate.GLB") == EContentKind::Model);
		CHECK(FContentIndex::FindKindOfFile("Wood.png") == EContentKind::Picture);
		CHECK(FContentIndex::FindKindOfFile("Wood.PNG") == EContentKind::Picture);
		CHECK(FContentIndex::FindKindOfFile("Wood.jpg") == EContentKind::Picture);
		CHECK(FContentIndex::FindKindOfFile("Wood.jpeg") == EContentKind::Picture);
		CHECK(FContentIndex::FindKindOfFile("Sky.hdr") == EContentKind::Environment);
		CHECK(FContentIndex::FindKindOfFile("Brick.wwmaterial") == EContentKind::Material);
		CHECK(FContentIndex::FindKindOfFile("Brick.WWMATERIAL") == EContentKind::Material);
		CHECK(FContentIndex::FindKindOfFile("Sounds/Click.wav") == EContentKind::Sound);
		CHECK(FContentIndex::FindKindOfFile("Click.WAV") == EContentKind::Sound);
		CHECK(FContentIndex::FindKindOfFile("Theme.flac") == EContentKind::Sound);
		CHECK(FContentIndex::FindKindOfFile("Theme.Flac") == EContentKind::Sound);
		CHECK(FContentIndex::FindKindOfFile("Prefabs/Crate.wwprefab") == EContentKind::Prefab);
		CHECK(FContentIndex::FindKindOfFile("Crate.WwPrefab") == EContentKind::Prefab);
		CHECK(FContentIndex::FindKindOfFile("Levels/One.wwscene") == EContentKind::Scene);

		// A scene file ends in exactly ".wwscene", as Scene.Open has always taken it.
		CHECK_FALSE(FContentIndex::FindKindOfFile("One.WWSCENE").has_value());
		CHECK_FALSE(FContentIndex::FindKindOfFile("Theme.mp3").has_value());
		CHECK_FALSE(FContentIndex::FindKindOfFile("Theme.ogg").has_value());
		CHECK_FALSE(FContentIndex::FindKindOfFile("Square.bin").has_value());
		CHECK_FALSE(FContentIndex::FindKindOfFile("Notes.txt").has_value());
		CHECK_FALSE(FContentIndex::FindKindOfFile("Wood").has_value());
		CHECK_FALSE(FContentIndex::FindKindOfFile(".wwscene").has_value());
		CHECK_FALSE(FContentIndex::FindKindOfFile("").has_value());
	}

	TEST_CASE("Read lists the folders, empty ones too, and the asset and scene files, in the order of their bytes")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path Content = Directory.GetPath();
		std::filesystem::create_directories(Content / "Empty");
		std::filesystem::create_directories(Content / "data");
		std::filesystem::create_directories(Content / "Models" / "Props");
		std::filesystem::create_directories(Content / "Models2");
		WriteFile(Content / "Models" / "Props" / "Barrel.gltf");
		WriteFile(Content / "Models" / "Crate.glb");
		// Capitals come before small letters in the order of the bytes, which is not the order of every file system.
		WriteFile(Content / "Models2" / "a.png");
		WriteFile(Content / "Models2" / "B.png");
		WriteFile(Content / "Brick.wwmaterial");
		WriteFile(Content / "Sky.hdr");
		WriteFile(Content / "Level.wwscene");
		WriteFile(Content / "Click.wav");
		WriteFile(Content / "Crate.wwprefab");
		// What is neither an asset nor a scene is left out, as the data a model keeps beside it.
		WriteFile(Content / "Models" / "Crate.bin");
		WriteFile(Content / "Notes.txt");
		WriteFile(Content / "Theme.mp3");

		const FContentIndex Index = FContentIndex::Read(Content);

		CHECK(Index.GetReadError().empty());
		// "Models" before "Models/Props" before "Models2": the order of the bytes, '/' before '2'.
		CHECK(Index.GetFolders() == std::vector<std::string>{"Empty", "Models", "Models/Props", "Models2", "data"});
		CHECK(GetPaths(Index) ==
			std::vector<std::string>{"Brick.wwmaterial",
				"Click.wav",
				"Crate.wwprefab",
				"Level.wwscene",
				"Models/Crate.glb",
				"Models/Props/Barrel.gltf",
				"Models2/B.png",
				"Models2/a.png",
				"Sky.hdr"});
		CHECK(GetKind(Index, "Brick.wwmaterial") == EContentKind::Material);
		CHECK(GetKind(Index, "Click.wav") == EContentKind::Sound);
		CHECK(GetKind(Index, "Crate.wwprefab") == EContentKind::Prefab);
		CHECK(GetKind(Index, "Level.wwscene") == EContentKind::Scene);
		CHECK(GetKind(Index, "Models/Crate.glb") == EContentKind::Model);
		CHECK(GetKind(Index, "Models2/a.png") == EContentKind::Picture);
		CHECK(GetKind(Index, "Sky.hdr") == EContentKind::Environment);
		CHECK(Index.GetAssetFiles() ==
			std::vector<std::string>{"Brick.wwmaterial",
				"Click.wav",
				"Crate.wwprefab",
				"Models/Crate.glb",
				"Models/Props/Barrel.gltf",
				"Models2/B.png",
				"Models2/a.png",
				"Sky.hdr"});
		CHECK(Index.GetSceneFiles() == std::vector<std::string>{"Level.wwscene"});
	}

	TEST_CASE("In a folder with a # in its name, a picture is no asset file, and a scene is still a scene")
	{
		const FScopedTempDirectory Directory;
		WriteFile(Directory.GetPath() / "A#B" / "Wood.png");
		WriteFile(Directory.GetPath() / "A#B" / "Level.wwscene");

		const FContentIndex Index = FContentIndex::Read(Directory.GetPath());

		// The "#" would begin the key of an asset path, so nothing in the folder can be named by one.
		CHECK(Index.GetFolders() == std::vector<std::string>{"A#B"});
		CHECK(GetPaths(Index) == std::vector<std::string>{"A#B/Level.wwscene"});
	}

	TEST_CASE("Read says how large a file is and when it was last written")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path Path = Directory.GetPath() / "Wood.png";
		WriteFile(Path, "12345");
		const std::filesystem::file_time_type WriteTime =
			std::filesystem::last_write_time(Path) - std::chrono::hours(1);
		std::filesystem::last_write_time(Path, WriteTime);

		const FContentIndex Index = FContentIndex::Read(Directory.GetPath());

		REQUIRE(Index.GetFiles().size() == 1);
		CHECK(Index.GetFiles()[0].Size == 5);
		CHECK(Index.GetFiles()[0].WriteTime == WriteTime);
	}

	TEST_CASE("A directory that is not there gives an index with nothing in it, and the reason")
	{
		const FScopedTempDirectory Directory;

		const FContentIndex Index = FContentIndex::Read(Directory.GetPath() / "Missing");

		CHECK(Index.GetFolders().empty());
		CHECK(Index.GetFiles().empty());
		CHECK_FALSE(Index.GetReadError().empty());
	}

	TEST_CASE("A link to a folder is neither listed nor followed, wherever it leads")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path Content = Directory.GetPath() / "Content";
		WriteFile(Content / "Textures" / "Wood.png");
		WriteFile(Directory.GetPath() / "Elsewhere" / "Stone.png");
		// Junctions on Windows, which the standard library does not take for symbolic links.
		REQUIRE(MakeTestFolderLink(Content / "Linked", Directory.GetPath() / "Elsewhere"));
		REQUIRE(MakeTestFolderLink(Content / "Mirror", Content / "Textures"));

		const FContentIndex Index = FContentIndex::Read(Content);

		CHECK(Index.GetReadError().empty());
		CHECK(Index.GetFolders() == std::vector<std::string>{"Textures"});
		CHECK(GetPaths(Index) == std::vector<std::string>{"Textures/Wood.png"});
	}

	TEST_CASE("A link to a file is not listed, wherever it leads: a file of the content is listed once, where it is")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path Content = Directory.GetPath() / "Content";
		WriteFile(Content / "Textures" / "Wood.png");
		WriteFile(Directory.GetPath() / "Elsewhere" / "Stone.png");
		WriteFile(Content / "Levels" / "Cave.wwscene");
		WriteFile(Directory.GetPath() / "Elsewhere" / "Hall.wwscene");
		std::error_code ErrorCode;
		// Links to pictures and to scenes, each into the content and out of it.
		const std::vector<std::pair<std::filesystem::path, std::filesystem::path>> Links = {
			{Content / "Textures" / "Wood.png", Content / "Alias.png"},
			{Directory.GetPath() / "Elsewhere" / "Stone.png", Content / "Stone.png"},
			{Content / "Levels" / "Cave.wwscene", Content / "Cave.wwscene"},
			{Directory.GetPath() / "Elsewhere" / "Hall.wwscene", Content / "Hall.wwscene"},
		};
		for (const std::pair<std::filesystem::path, std::filesystem::path>& Link : Links)
		{
			if (!ErrorCode)
			{
				std::filesystem::create_symlink(Link.first, Link.second, ErrorCode);
			}
		}
		if (ErrorCode)
		{
			// Windows lets only some users make links to files.
			MESSAGE("No link to a file could be made here, so there is nothing to test: ", ErrorCode.message());
			return;
		}

		const FContentIndex Index = FContentIndex::Read(Content);

		CHECK(GetPaths(Index) == std::vector<std::string>{"Levels/Cave.wwscene", "Textures/Wood.png"});
		CHECK(Index.GetSceneFiles() == std::vector<std::string>{"Levels/Cave.wwscene"});
	}

	TEST_CASE("A name that no text can hold is left out, with what is in it, and a warning says where it is")
	{
		const FScopedLogCapture Capture;
		const FScopedTempDirectory Directory;
		const std::filesystem::path Content = Directory.GetPath();
#if defined(_WIN32)
		// A name on Windows can hold half of a surrogate pair of UTF-16 without the other.
		const std::filesystem::path Name(std::wstring{L'B', static_cast<wchar_t>(0xD800)});
#else
		// A name elsewhere can hold bytes that are not UTF-8.
		const std::filesystem::path Name(std::string("B\xFF"));
#endif
		std::filesystem::path FileName = Name;
		FileName += ".png";
		WriteFile(Content / "Wood.png");
		WriteFile(Content / Name / "Stone.png");
		WriteFile(Content / "Textures" / FileName);
		// A file that is no asset is left out without a word, as every such file is.
		std::filesystem::path NotesName = Name;
		NotesName += ".txt";
		WriteFile(Content / "Textures" / NotesName);

		const FContentIndex Index = FContentIndex::Read(Content);

		CHECK(Index.GetReadError().empty());
		CHECK(Index.GetFolders() == std::vector<std::string>{"Textures"});
		CHECK(GetPaths(Index) == std::vector<std::string>{"Wood.png"});
		int32 WarningCount = 0;
		for (const FLogMessage& Message : Capture.GetMessages())
		{
			if (Message.Verbosity == ELogVerbosity::Warning)
			{
				++WarningCount;
				INFO("Warning: ", Message.Text);
				CHECK(Message.Text.find("B\xEF\xBF\xBD") != std::string::npos);
				CHECK(Message.Text.ends_with("of the content is left out: its name is no text. Give it another name."));
			}
		}
		// One for the folder, which the walk did not go into, and one for the picture.
		CHECK(WarningCount == 2);
	}
}
