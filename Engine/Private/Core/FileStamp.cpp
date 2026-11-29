#include "Core/FileStamp.h"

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
