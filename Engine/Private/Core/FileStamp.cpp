#include "Core/FileStamp.h"

#include <chrono>
#include <cstdint>
#include <system_error>

FFileStamp FFileStamp::Read(const std::filesystem::path& File)
{
	std::error_code Error;
	const std::uintmax_t FileSize = std::filesystem::file_size(File, Error);
	if (Error)
	{
		return FFileStamp();
	}
	const std::filesystem::file_time_type LastWriteTime = std::filesystem::last_write_time(File, Error);
	if (Error)
	{
		return FFileStamp();
	}

	FFileStamp Stamp;
	Stamp.Size = static_cast<uint64>(FileSize);
	Stamp.WriteTime = LastWriteTime;
	return Stamp;
}

int64 FFileStamp::GetWriteTimeSeconds() const
{
#if defined(_WIN32)
	// The clock of file times began with the year 1601. std::chrono::clock_cast goes by the leap seconds of the
	// system's time zone database, which it loads for that and which the memory leak report then takes for a leak, and
	// which no file time has.
	constexpr std::chrono::seconds SecondsFrom1601To1970(11'644'473'600);
	return std::chrono::floor<std::chrono::seconds>(WriteTime.time_since_epoch() - SecondsFrom1601To1970).count();
#else
	return std::chrono::floor<std::chrono::seconds>(
		std::filesystem::file_time_type::clock::to_sys(WriteTime).time_since_epoch())
		.count();
#endif
}
