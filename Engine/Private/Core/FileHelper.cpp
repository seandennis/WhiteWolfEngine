#include "Core/FileHelper.h"

#include <cstddef>
#include <format>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <windows.h>

#include <limits>
#else
#include <algorithm>
#include <cctype>
#endif

namespace
{
	/**
	 * Returns the folders of a directory that are known not to be there, the deepest first: what creating the
	 * directory makes. One of which that cannot be told is not among them, so that nothing that may be someone else's
	 * is taken for one to remove, but the folders above it are looked at all the same: a name that no file system
	 * takes cannot be told about, and the folders above it can still be made.
	 */
	std::vector<std::filesystem::path> FindMissingFolders(const std::filesystem::path& Directory)
	{
		std::vector<std::filesystem::path> Missing;
		for (std::filesystem::path Folder = Directory; Folder.has_relative_path(); Folder = Folder.parent_path())
		{
			std::error_code Error;
			const std::filesystem::file_status Status = std::filesystem::symlink_status(Folder, Error);
			if (std::filesystem::exists(Status))
			{
				break;
			}
			if (Status.type() == std::filesystem::file_type::not_found)
			{
				Missing.push_back(Folder);
			}
		}
		return Missing;
	}

	/** Removes folders that a save made before it failed, the deepest first. One that is not empty is left. */
	void RemoveFolders(const std::vector<std::filesystem::path>& Folders)
	{
		for (const std::filesystem::path& Folder : Folders)
		{
			std::error_code Error;
			std::filesystem::remove(Folder, Error);
		}
	}
}

bool FFileHelper::LoadFileToString(const std::filesystem::path& Path, std::string& OutText, std::string& OutError)
{
	// Binary mode: the bytes of the file are returned as they are, whatever its line endings.
	std::ifstream Stream(Path, std::ios::in | std::ios::binary);
	if (!Stream.is_open())
	{
		OutError = std::format("cannot open '{}' for reading", PathToUtf8(Path));
		return false;
	}

	std::string Text((std::istreambuf_iterator<char>(Stream)), std::istreambuf_iterator<char>());
	if (Stream.bad())
	{
		OutError = std::format("cannot read '{}'", PathToUtf8(Path));
		return false;
	}

	OutText = std::move(Text);
	return true;
}

bool FFileHelper::SaveStringToFile(std::string_view Text, const std::filesystem::path& Path, std::string& OutError)
{
	// What the save makes for the file and then cannot use is taken away again: a failure leaves no folder behind.
	std::error_code Error;
	const std::filesystem::path Directory = Path.parent_path();
	const std::vector<std::filesystem::path> NewFolders = FindMissingFolders(Directory);
	if (!Directory.empty())
	{
		std::filesystem::create_directories(Directory, Error);
		if (Error)
		{
			RemoveFolders(NewFolders);
			OutError = std::format("cannot create the directory '{}': {}", PathToUtf8(Directory), DescribeError(Error));
			return false;
		}
	}

	std::filesystem::path TemporaryPath = Path;
	TemporaryPath += ".tmp";

	bool bWritten = false;
	{
		std::ofstream Stream(TemporaryPath, std::ios::out | std::ios::trunc | std::ios::binary);
		if (Stream.is_open())
		{
			Stream.write(Text.data(), static_cast<std::streamsize>(Text.size()));
			Stream.flush();
			bWritten = Stream.good();
		}
	}

	if (!bWritten)
	{
		std::filesystem::remove(TemporaryPath, Error);
		RemoveFolders(NewFolders);
		OutError = std::format("cannot write '{}'", PathToUtf8(Path));
		return false;
	}

	std::filesystem::rename(TemporaryPath, Path, Error);
	if (Error)
	{
		const std::string Reason = DescribeError(Error);
		std::filesystem::remove(TemporaryPath, Error);
		RemoveFolders(NewFolders);
		OutError = std::format("cannot replace '{}': {}", PathToUtf8(Path), Reason);
		return false;
	}

	return true;
}

std::string FFileHelper::PathToUtf8(const std::filesystem::path& Path)
{
	const std::u8string Text = Path.u8string();
	return std::string(Text.begin(), Text.end());
}

std::filesystem::path FFileHelper::PathFromUtf8(std::string_view Text)
{
	return std::filesystem::path(std::u8string(Text.begin(), Text.end()));
}

bool FFileHelper::IsSameNameIgnoringCase(std::string_view First, std::string_view Second)
{
#if defined(_WIN32)
	// The comparison that the system makes of the names of files, on the names as it keeps them: UTF-16.
	const std::wstring FirstWide = PathFromUtf8(First).native();
	const std::wstring SecondWide = PathFromUtf8(Second).native();
	constexpr std::size_t MaxLength = static_cast<std::size_t>(std::numeric_limits<int>::max());
	if (FirstWide.size() > MaxLength || SecondWide.size() > MaxLength)
	{
		return FirstWide == SecondWide;
	}
	return CompareStringOrdinal(FirstWide.c_str(),
			   static_cast<int>(FirstWide.size()),
			   SecondWide.c_str(),
			   static_cast<int>(SecondWide.size()),
			   TRUE) == CSTR_EQUAL;
#else
	return std::ranges::equal(First,
		Second,
		[](unsigned char FirstCharacter, unsigned char SecondCharacter)
		{ return std::tolower(FirstCharacter) == std::tolower(SecondCharacter); });
#endif
}

std::string FFileHelper::DescribeError(const std::error_code& Error)
{
	std::string Message = Error.message();
	const std::size_t End = Message.find_last_not_of(". \t\r\n");
	Message.erase(End == std::string::npos ? 0 : End + 1);
	return Message;
}
