#pragma once

#include <filesystem>
#include <system_error>

/**
 * Makes a directory the working directory of the process, and makes the one before it the working directory again
 * when destroyed. For a test of what a relative path is taken to be.
 */
class FScopedWorkingDirectory
{
public:
	explicit FScopedWorkingDirectory(const std::filesystem::path& Directory)
		: Previous(std::filesystem::current_path())
	{
		std::filesystem::current_path(Directory);
	}

	~FScopedWorkingDirectory()
	{
		// Cleaning up must not throw from a destructor.
		std::error_code IgnoredError;
		std::filesystem::current_path(Previous, IgnoredError);
	}

	FScopedWorkingDirectory(const FScopedWorkingDirectory&) = delete;
	FScopedWorkingDirectory& operator=(const FScopedWorkingDirectory&) = delete;

private:
	std::filesystem::path Previous;
};
