#include "Core/FileStamp.h"

#include "Core/FileHelper.h"
#include "TestSupport/ScopedTempDirectory.h"

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <string>

TEST_SUITE("FFileStamp")
{
	TEST_CASE("The stamp of a file is its size and the time it was last written")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path File = Directory.GetPath() / "Text.txt";
		std::string Error;
		REQUIRE(FFileHelper::SaveStringToFile("twelve bytes", File, Error));

		const FFileStamp Stamp = FFileStamp::Read(File);

		CHECK(Stamp.Size == 12);
		CHECK(Stamp.WriteTime == std::filesystem::last_write_time(File));
		// Reading it again changes nothing.
		CHECK(Stamp == FFileStamp::Read(File));
	}

	TEST_CASE("A file that is written anew has another stamp, by its size or by its time alone")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path File = Directory.GetPath() / "Text.txt";
		std::string Error;
		REQUIRE(FFileHelper::SaveStringToFile("first", File, Error));
		const FFileStamp First = FFileStamp::Read(File);

		// Longer, and put back to the time of the first: only the size tells them apart.
		REQUIRE(FFileHelper::SaveStringToFile("second, and longer", File, Error));
		std::filesystem::last_write_time(File, First.WriteTime);
		const FFileStamp Longer = FFileStamp::Read(File);
		CHECK(Longer.Size == 18);
		CHECK(Longer.WriteTime == First.WriteTime);
		CHECK(Longer != First);

		// As long as the first, and later: only the time tells them apart.
		REQUIRE(FFileHelper::SaveStringToFile("third", File, Error));
		std::filesystem::last_write_time(File, First.WriteTime + std::chrono::seconds(2));
		const FFileStamp Later = FFileStamp::Read(File);
		CHECK(Later.Size == First.Size);
		CHECK(Later != First);
	}

	TEST_CASE("A file that is not there has the empty stamp, which is that of a stamp made of nothing")
	{
		const FScopedTempDirectory Directory;

		const FFileStamp Stamp = FFileStamp::Read(Directory.GetPath() / "Missing.txt");

		CHECK(Stamp == FFileStamp());
		CHECK(Stamp.Size == 0);
		CHECK(Stamp.WriteTime == std::filesystem::file_time_type());
	}

	TEST_CASE("GetWriteTimeSeconds is the time since 1970 in whole seconds, the last that had begun")
	{
#if defined(_WIN32)
		// A billion seconds after the beginning of 1970, in the steps of 100 nanoseconds since 1601 of Windows.
		const std::filesystem::file_time_type Billion{
			std::filesystem::file_time_type::duration(126'444'736'000'000'000)};
#else
		const std::filesystem::file_time_type Billion = std::filesystem::file_time_type::clock::from_sys(
			std::chrono::sys_seconds(std::chrono::seconds(1'000'000'000)));
#endif
		FFileStamp Stamp;

		Stamp.WriteTime = Billion;
		CHECK(Stamp.GetWriteTimeSeconds() == 1'000'000'000);
		Stamp.WriteTime = Billion + std::chrono::milliseconds(999);
		CHECK(Stamp.GetWriteTimeSeconds() == 1'000'000'000);
		Stamp.WriteTime = Billion - std::chrono::milliseconds(1);
		CHECK(Stamp.GetWriteTimeSeconds() == 999'999'999);
		// Before 1970 too, a second that has begun and not the one that is nearer to zero.
		Stamp.WriteTime = Billion - std::chrono::seconds(1'000'000'000) - std::chrono::milliseconds(1);
		CHECK(Stamp.GetWriteTimeSeconds() == -1);
	}
}
