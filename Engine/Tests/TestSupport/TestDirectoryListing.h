#pragma once

#include "CoreMinimal.h"

#include "Core/FileHelper.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

/**
 * Returns every file and folder below a directory, by its path below it with forward slashes, in the order of the
 * paths: for a test that checks what a directory holds.
 *
 * Another program may put a file into a folder whose files a test changes, and take it away a moment later, as a
 * virus scanner does that keeps a copy of each file that a program changes or deletes (D-100). Until it has let go of
 * the file, its name is in the folder, though the file can no longer be opened. While the listing has a file that
 * cannot be opened, it is made again a moment later, for up to a second, and what is there then is listed: a file
 * that the engine leaves behind still fails the test.
 */
inline std::vector<std::string> ListTestDirectory(const std::filesystem::path& Directory)
{
	// A time, not a number of pauses: a pause of the system lasts longer than it is asked for, on Windows a tick of the
	// system's timer at least.
	const std::chrono::steady_clock::time_point Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(1);
	constexpr std::chrono::milliseconds Pause(5);
	std::vector<std::string> Entries;
	while (true)
	{
		Entries.clear();
		bool bHasFileThatCannotBeOpened = false;
		for (const std::filesystem::directory_entry& Entry : std::filesystem::recursive_directory_iterator(Directory))
		{
			const std::optional<std::string> Relative =
				FFileHelper::ConvertPathToUtf8(Entry.path().lexically_relative(Directory));
			REQUIRE(Relative.has_value());
			Entries.push_back(*Relative);
			std::error_code ErrorCode;
			const bool bIsFile = Entry.is_regular_file(ErrorCode);
			const bool bCannotBeOpened = bIsFile && !std::ifstream(Entry.path(), std::ios::binary).is_open();
			bHasFileThatCannotBeOpened = bHasFileThatCannotBeOpened || bCannotBeOpened;
		}
		if (!bHasFileThatCannotBeOpened || std::chrono::steady_clock::now() >= Deadline)
		{
			break;
		}
		std::this_thread::sleep_for(Pause);
	}
	std::ranges::sort(Entries);
	return Entries;
}
