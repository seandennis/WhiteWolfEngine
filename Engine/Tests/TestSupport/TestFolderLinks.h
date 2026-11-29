#pragma once

#include "Core/CoreTypes.h"

#include <filesystem>
#include <system_error>

#if defined(_WIN32)
#include <windows.h>

#include <winioctl.h>

#include <cstddef>
#include <cstring>
#include <string>
#include <vector>
#endif

/**
 * Makes a link to a folder, at Link and leading to Target, of a kind that a test can make on any machine: a junction
 * on Windows, which every user may make where a symbolic link needs a privilege that most users do not have, and a
 * symbolic link elsewhere. A junction is no symbolic link to the standard library: its type is a file type of its own.
 *
 * @return False if no link could be made, as where the file system has no links; nothing is left at Link then.
 */
inline bool MakeTestFolderLink(const std::filesystem::path& Link, const std::filesystem::path& Target)
{
	std::error_code Error;
#if defined(_WIN32)
	// A junction is an empty folder that the file system is told to lead elsewhere: to an absolute path, written
	// with "\??\" before it as the system keeps it, and as it is shown.
	const std::filesystem::path Absolute = std::filesystem::absolute(Target, Error);
	if (Error || !std::filesystem::create_directory(Link, Error))
	{
		return false;
	}
	const std::wstring SubstituteName = L"\\??\\" + Absolute.wstring();
	const std::wstring PrintName = Absolute.wstring();

	// The start of the reparse data of a junction, which only the headers of the driver kit declare. The two names
	// follow it, each with a null character after it.
	struct FMountPointHeader
	{
		DWORD ReparseTag;
		WORD ReparseDataLength;
		WORD Reserved;
		WORD SubstituteNameOffset;
		WORD SubstituteNameLength;
		WORD PrintNameOffset;
		WORD PrintNameLength;
	};
	const std::size_t SubstituteBytes = SubstituteName.size() * sizeof(wchar_t);
	const std::size_t PrintBytes = PrintName.size() * sizeof(wchar_t);
	const std::size_t NameBytes = SubstituteBytes + sizeof(wchar_t) + PrintBytes + sizeof(wchar_t);
	FMountPointHeader Header{};
	Header.ReparseTag = IO_REPARSE_TAG_MOUNT_POINT;
	// What follows the tag, the length and the reserved word: the four words of the names' places, and the names.
	Header.ReparseDataLength = static_cast<WORD>(4 * sizeof(WORD) + NameBytes);
	Header.SubstituteNameOffset = 0;
	Header.SubstituteNameLength = static_cast<WORD>(SubstituteBytes);
	Header.PrintNameOffset = static_cast<WORD>(SubstituteBytes + sizeof(wchar_t));
	Header.PrintNameLength = static_cast<WORD>(PrintBytes);
	std::vector<std::byte> Data(sizeof(FMountPointHeader) + NameBytes);
	std::memcpy(Data.data(), &Header, sizeof(Header));
	std::memcpy(Data.data() + sizeof(Header), SubstituteName.c_str(), SubstituteBytes + sizeof(wchar_t));
	std::memcpy(Data.data() + sizeof(Header) + Header.PrintNameOffset, PrintName.c_str(), PrintBytes + sizeof(wchar_t));

	bool bIsMade = false;
	const HANDLE Handle = CreateFileW(Link.c_str(),
		GENERIC_WRITE,
		0,
		nullptr,
		OPEN_EXISTING,
		FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
		nullptr);
	if (Handle != INVALID_HANDLE_VALUE)
	{
		DWORD Returned = 0;
		bIsMade = DeviceIoControl(Handle,
					  FSCTL_SET_REPARSE_POINT,
					  Data.data(),
					  static_cast<DWORD>(Data.size()),
					  nullptr,
					  0,
					  &Returned,
					  nullptr) != FALSE;
		CloseHandle(Handle);
	}
	if (!bIsMade)
	{
		std::filesystem::remove(Link, Error);
	}
	return bIsMade;
#else
	std::filesystem::create_directory_symlink(Target, Link, Error);
	return !Error;
#endif
}
