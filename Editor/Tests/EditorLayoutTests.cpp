#include "Assets/TestAssets.h"
#include "Core/FileHelper.h"
#include "Editor.h"
#include "Settings/EditorSettings.h"
#include "Settings/TestEditorSettings.h"
#include "TestEditorObjects.h"
#include "TestSupport/ScopedLogCapture.h"
#include "TestSupport/ScopedTempDirectory.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <ostream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace
{
	/** Layouts as a user interface gives them: an editor takes one as text, and does not look into it. */
	constexpr std::string_view FirstLayout = "WhiteWolfEditorLayout 1 0000000000000001\n[Window][Viewport]\nPos=0,48\n";
	constexpr std::string_view SecondLayout =
		"WhiteWolfEditorLayout 1 0000000000000002\n[Window][Viewport]\nPos=8,48\n";
	constexpr std::string_view ThirdLayout =
		"WhiteWolfEditorLayout 1 0000000000000003\n[Window][Viewport]\nPos=16,48\n";
}

TEST_SUITE("FEditor layout")
{
	TEST_CASE("A new editor remembers no layout of its user interface")
	{
		const FScopedEditorTest EditorTest;
		const FEditor Editor;

		CHECK(Editor.GetSettings().GetUiLayout().empty());
	}

	TEST_CASE("A layout that the editor is given is the one that it remembers")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;

		Editor.SetUiLayout(std::string(FirstLayout));
		CHECK(Editor.GetSettings().GetUiLayout() == FirstLayout);

		Editor.SetUiLayout(std::string(SecondLayout));
		CHECK(Editor.GetSettings().GetUiLayout() == SecondLayout);

		// A text of nothing is no layout: the editor forgets the one that it had.
		Editor.SetUiLayout(std::string());
		CHECK(Editor.GetSettings().GetUiLayout().empty());
	}

	TEST_CASE(
		"An editor that is given no file remembers a layout, and leaves the settings of whoever is logged in alone")
	{
		const FScopedEditorTest EditorTest;
		const std::filesystem::path UserFile = FEditorSettings::GetUserFile();
		// Whether the file is there and when it was last written: neither may change. A file that is not there
		// has no time, which the error code says and the comparison below takes as it is.
		std::error_code ErrorBefore;
		const bool bExistedBefore = !UserFile.empty() && std::filesystem::exists(UserFile, ErrorBefore);
		const std::filesystem::file_time_type TimeBefore = std::filesystem::last_write_time(UserFile, ErrorBefore);

		{
			FEditor Editor;
			Editor.SetUiLayout(std::string(FirstLayout));
			CHECK(Editor.GetSettings().GetUiLayout() == FirstLayout);
		}

		std::error_code ErrorAfter;
		const bool bExistsAfter = !UserFile.empty() && std::filesystem::exists(UserFile, ErrorAfter);
		const std::filesystem::file_time_type TimeAfter = std::filesystem::last_write_time(UserFile, ErrorAfter);
		CHECK(bExistsAfter == bExistedBefore);
		CHECK(TimeAfter == TimeBefore);
	}

	TEST_CASE("An editor that is given a file writes a layout there at once")
	{
		const FScopedEditorTest EditorTest;
		const FScopedLogCapture Capture;
		const FScopedTempDirectory Directory;
		// The directory of the file is made with it.
		const std::filesystem::path File = Directory.GetPath() / "Settings" / "Editor.json";
		FEditor Editor;
		Editor.SetSettingsFile(File);
		REQUIRE_FALSE(std::filesystem::exists(File));

		Editor.SetUiLayout(std::string(FirstLayout));

		REQUIRE(std::filesystem::is_regular_file(File));
		CHECK(LoadTestSettings(File).GetUiLayout() == FirstLayout);

		Editor.SetUiLayout(std::string(SecondLayout));

		CHECK(LoadTestSettings(File).GetUiLayout() == SecondLayout);
		CHECK(LoadTestSettings(File) == Editor.GetSettings());

		// A layout that the editor forgets is gone from the file too.
		Editor.SetUiLayout(std::string());

		CHECK(LoadTestSettings(File).GetUiLayout().empty());
		CHECK(CountLoggedProblems(Capture) == 0);
	}

	TEST_CASE("An editor reads the layout that an earlier one remembered")
	{
		const FScopedEditorTest EditorTest;
		const FScopedTempDirectory Directory;
		const std::filesystem::path File = Directory.GetPath() / "Editor.json";
		{
			FEditor Earlier;
			Earlier.SetSettingsFile(File);
			Earlier.SetUiLayout(std::string(FirstLayout));
		}
		FEditor Editor;
		REQUIRE(Editor.GetSettings().GetUiLayout().empty());

		Editor.SetSettingsFile(File);

		CHECK(Editor.GetSettings().GetUiLayout() == FirstLayout);
	}

	TEST_CASE("A layout that is the one remembered already writes nothing")
	{
		const FScopedEditorTest EditorTest;
		const FScopedLogCapture Capture;
		const FScopedTempDirectory Directory;
		const std::filesystem::path File = Directory.GetPath() / "Editor.json";
		FEditor Editor;
		Editor.SetSettingsFile(File);

		// No layout, for an editor that remembers none.
		Editor.SetUiLayout(std::string());

		CHECK_FALSE(std::filesystem::exists(File));

		Editor.SetUiLayout(std::string(FirstLayout));
		REQUIRE(std::filesystem::is_regular_file(File));
		// Without the file, a second writing would be seen.
		REQUIRE(std::filesystem::remove(File));

		Editor.SetUiLayout(std::string(FirstLayout));

		CHECK_FALSE(std::filesystem::exists(File));
		CHECK(Editor.GetSettings().GetUiLayout() == FirstLayout);

		// Another layout is written.
		Editor.SetUiLayout(std::string(SecondLayout));

		CHECK(LoadTestSettings(File).GetUiLayout() == SecondLayout);
		CHECK(CountLoggedProblems(Capture) == 0);
	}

	TEST_CASE("What another editor wrote to the file in the meantime is kept, but for its layout")
	{
		const FScopedEditorTest EditorTest;
		const FScopedTempDirectory Directory;
		const std::filesystem::path File = Directory.GetPath() / "Editor.json";
		FEditor Editor;
		Editor.SetSettingsFile(File);
		Editor.SetUiLayout(std::string(FirstLayout));

		// Another editor, run by the same person, opens a project and is laid out in its own way.
		const std::filesystem::path Chess = Directory.GetPath() / "Chess" / "Chess.wwproject";
		FEditorSettings Others = LoadTestSettings(File);
		Others.AddRecentProject(Chess);
		Others.SetUiLayout(std::string(ThirdLayout));
		std::string Error;
		REQUIRE(Others.Save(File, Error));

		SUBCASE("A layout that this editor remembers already leaves the file to the other")
		{
			Editor.SetUiLayout(std::string(FirstLayout));

			CHECK(LoadTestSettings(File) == Others);
		}
		SUBCASE("Another layout is written in the place of the other editor's: the one that is remembered last stays")
		{
			Editor.SetUiLayout(std::string(SecondLayout));

			CHECK(Editor.GetSettings().GetRecentProjects() == std::vector<std::filesystem::path>{Chess});
			const FEditorSettings Written = LoadTestSettings(File);
			CHECK(Written.GetRecentProjects() == std::vector<std::filesystem::path>{Chess});
			CHECK(Written.GetUiLayout() == SecondLayout);
		}
	}

	TEST_CASE("A settings file that cannot be read is reported, and replaced when a layout is remembered")
	{
		const FScopedEditorTest EditorTest;
		const FScopedLogCapture Capture;
		const FScopedTempDirectory Directory;
		const std::filesystem::path File = Directory.GetPath() / "Editor.json";
		std::string Error;
		REQUIRE(FFileHelper::SaveStringToFile("{ not settings", File, Error));
		FEditor Editor;
		Editor.SetSettingsFile(File);
		REQUIRE(CountWarnings(Capture, "The editor's settings were not read: ") == 1);

		// What is in the file is told again before it is replaced.
		Editor.SetUiLayout(std::string(FirstLayout));

		CHECK(LoadTestSettings(File).GetUiLayout() == FirstLayout);
		CHECK(CountWarnings(Capture, "The editor's settings were not read: ") == 2);
		CHECK(CountLoggedProblems(Capture) == 2);
	}

	TEST_CASE("A settings file that cannot be written is reported for a layout, which the editor remembers still")
	{
		const FScopedEditorTest EditorTest;
		const FScopedLogCapture Capture;
		const FScopedTempDirectory Directory;
		std::string Error;
		// Below a file there is no room for another.
		REQUIRE(FFileHelper::SaveStringToFile("A file, not a directory", Directory.GetPath() / "Blocked", Error));
		FEditor Editor;
		Editor.SetSettingsFile(Directory.GetPath() / "Blocked" / "Editor.json");
		REQUIRE(CountLoggedProblems(Capture) == 0);

		Editor.SetUiLayout(std::string(FirstLayout));

		CHECK(CountWarnings(Capture, "The editor's settings were not written: ") == 1);
		CHECK(CountLoggedProblems(Capture) == 1);
		CHECK(Editor.GetSettings().GetUiLayout() == FirstLayout);

		// A layout that could not be written is tried again when it is given again, as it is when the user interface is
		// destroyed, and reported again while the file cannot be written.
		Editor.SetUiLayout(std::string(FirstLayout));

		CHECK(CountWarnings(Capture, "The editor's settings were not written: ") == 2);
		CHECK(CountLoggedProblems(Capture) == 2);
		CHECK(Editor.GetSettings().GetUiLayout() == FirstLayout);

		Editor.SetUiLayout(std::string(SecondLayout));

		CHECK(CountLoggedProblems(Capture) == 3);
		CHECK(Editor.GetSettings().GetUiLayout() == SecondLayout);
	}

	TEST_CASE("A layout that could not be written is written when it is given again, and then no more")
	{
		const FScopedEditorTest EditorTest;
		const FScopedLogCapture Capture;
		const FScopedTempDirectory Directory;
		const std::filesystem::path Blocked = Directory.GetPath() / "Settings";
		const std::filesystem::path File = Blocked / "Editor.json";
		std::string Error;
		// Below a file there is no room for another.
		REQUIRE(FFileHelper::SaveStringToFile("A file, not a directory", Blocked, Error));
		FEditor Editor;
		Editor.SetSettingsFile(File);
		Editor.SetUiLayout(std::string(FirstLayout));
		REQUIRE(CountLoggedProblems(Capture) == 1);
		// What kept the file from being written is gone.
		REQUIRE(std::filesystem::remove(Blocked));

		Editor.SetUiLayout(std::string(FirstLayout));

		REQUIRE(std::filesystem::is_regular_file(File));
		CHECK(LoadTestSettings(File).GetUiLayout() == FirstLayout);
		CHECK(CountLoggedProblems(Capture) == 1);

		// It is in the file now. Without the file, another writing would be seen.
		REQUIRE(std::filesystem::remove(File));

		Editor.SetUiLayout(std::string(FirstLayout));

		CHECK_FALSE(std::filesystem::exists(File));
	}

	TEST_CASE("A layout that could not be written is not written again once the file was read and holds it")
	{
		const FScopedEditorTest EditorTest;
		const FScopedLogCapture Capture;
		const FScopedTempDirectory Directory;
		const std::filesystem::path Blocked = Directory.GetPath() / "Settings";
		const std::filesystem::path File = Blocked / "Editor.json";
		std::string Error;
		// Below a file there is no room for another.
		REQUIRE(FFileHelper::SaveStringToFile("A file, not a directory", Blocked, Error));
		FEditor Editor;
		Editor.SetSettingsFile(File);
		Editor.SetUiLayout(std::string(FirstLayout));
		REQUIRE(CountLoggedProblems(Capture) == 1);
		// What kept the file from being written is gone, and another editor has written its settings there since.
		REQUIRE(std::filesystem::remove(Blocked));
		FEditorSettings Others;
		Others.SetUiLayout(std::string(SecondLayout));
		REQUIRE(Others.Save(File, Error));

		// The editor reads the file, as it does whenever it is given one: what it remembers is what the file holds.
		Editor.SetSettingsFile(File);
		REQUIRE(Editor.GetSettings().GetUiLayout() == SecondLayout);
		// Without the file, a writing would be seen.
		REQUIRE(std::filesystem::remove(File));

		Editor.SetUiLayout(std::string(SecondLayout));

		CHECK_FALSE(std::filesystem::exists(File));
		CHECK(CountLoggedProblems(Capture) == 1);
	}

	TEST_CASE("A layout that was remembered before the editor was given a file is written there once it is another")
	{
		const FScopedEditorTest EditorTest;
		const FScopedLogCapture Capture;
		const FScopedTempDirectory Directory;
		const std::filesystem::path File = Directory.GetPath() / "Editor.json";
		FEditor Editor;
		Editor.SetUiLayout(std::string(FirstLayout));

		// The file is not there yet: nothing is read, and nothing is written before the settings change.
		Editor.SetSettingsFile(File);

		CHECK(Editor.GetSettings().GetUiLayout() == FirstLayout);
		CHECK_FALSE(std::filesystem::exists(File));

		// The layout that is remembered already is no change.
		Editor.SetUiLayout(std::string(FirstLayout));

		CHECK_FALSE(std::filesystem::exists(File));

		Editor.SetUiLayout(std::string(SecondLayout));

		CHECK(LoadTestSettings(File).GetUiLayout() == SecondLayout);
		CHECK(CountLoggedProblems(Capture) == 0);
	}

	TEST_CASE("An editor whose settings file is taken away writes its layout there no longer")
	{
		const FScopedEditorTest EditorTest;
		const FScopedTempDirectory Directory;
		const std::filesystem::path File = Directory.GetPath() / "Editor.json";
		FEditor Editor;
		Editor.SetSettingsFile(File);
		Editor.SetUiLayout(std::string(FirstLayout));

		Editor.SetSettingsFile(std::filesystem::path());
		Editor.SetUiLayout(std::string(SecondLayout));

		// The editor goes on remembering; the file stays as it was.
		CHECK(Editor.GetSettings().GetUiLayout() == SecondLayout);
		CHECK(LoadTestSettings(File).GetUiLayout() == FirstLayout);
	}
}
