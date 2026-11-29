#include "Core/FileHelper.h"

#include "Core/Utf8.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <windows.h>

#include <limits>
#else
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

#if defined(_WIN32)
	/**
	 * Returns a name as Windows keeps it, as text of UTF-16. A wchar_t of Windows is one unit of UTF-16, and each is
	 * taken by its value.
	 */
	std::u16string ToUtf16(std::wstring_view Name)
	{
		return std::u16string(Name.begin(), Name.end());
	}
#endif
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
	// Under the name of a device, Windows would give what is written to the device, and say that it was written.
	std::string DeviceError;
	if (!IsFreeOfDeviceNames(Path, DeviceError))
	{
		OutError = std::format("cannot write '{}': {}", PathToUtf8(Path), DeviceError);
		return false;
	}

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

	// Not "<name>.tmp": a virus scanner may keep a copy of a file that a program changes or deletes under the name of
	// the file with ".tmp" (D-100), which where capitals are not told apart is that name, and which cannot be opened
	// for a moment, so that the save would fail.
	std::filesystem::path TemporaryPath = Path;
	TemporaryPath += TemporaryFileSuffix;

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

bool FFileHelper::HaveSameBytes(const std::filesystem::path& First, const std::filesystem::path& Second)
{
	// Files of different sizes differ, which is told without reading them. That also makes the parts below the same
	// length in both files, unless one changes while it is read.
	std::error_code FirstError;
	std::error_code SecondError;
	const std::uintmax_t Size = std::filesystem::file_size(First, FirstError);
	const std::uintmax_t SecondSize = std::filesystem::file_size(Second, SecondError);
	if (FirstError || SecondError || SecondSize != Size)
	{
		return false;
	}

	std::ifstream FirstStream(First, std::ios::in | std::ios::binary);
	std::ifstream SecondStream(Second, std::ios::in | std::ios::binary);
	if (!FirstStream.is_open() || !SecondStream.is_open())
	{
		return false;
	}
	constexpr std::uintmax_t PartSize = 64 * 1024;
	std::vector<char> FirstPart(PartSize);
	std::vector<char> SecondPart(PartSize);
	for (std::uintmax_t Left = Size; Left > 0;)
	{
		const std::streamsize Count = static_cast<std::streamsize>(std::min(Left, PartSize));
		FirstStream.read(FirstPart.data(), Count);
		SecondStream.read(SecondPart.data(), Count);
		const bool bHasReadBoth = FirstStream.gcount() == Count && SecondStream.gcount() == Count;
		if (!bHasReadBoth ||
			!std::equal(FirstPart.data(), FirstPart.data() + Count, SecondPart.data(), SecondPart.data() + Count))
		{
			return false;
		}
		Left -= static_cast<std::uintmax_t>(Count);
	}
	return true;
}

std::string FFileHelper::PathToUtf8(const std::filesystem::path& Path)
{
	// Windows keeps names in UTF-16, which can hold half of a surrogate pair without the other half; other systems keep
	// bytes, which need not be UTF-8.
#if defined(_WIN32)
	return FUtf8::FromUtf16Mended(ToUtf16(Path.native()));
#else
	return FUtf8::MakeValid(Path.native());
#endif
}

std::optional<std::string> FFileHelper::ConvertPathToUtf8(const std::filesystem::path& Path)
{
#if defined(_WIN32)
	return FUtf8::FromUtf16(ToUtf16(Path.generic_wstring()));
#else
	std::string Name = Path.generic_string();
	if (!FUtf8::IsValid(Name))
	{
		return std::nullopt;
	}
	return Name;
#endif
}

std::filesystem::path FFileHelper::PathFromUtf8(std::string_view Text)
{
	// The standard library refuses text that is not UTF-8 with an exception, which nothing in the engine catches, and
	// the system ends a name at U+0000, which would name another file, shorter.
	if (FUtf8::IsValid(Text) && Text.find('\0') == std::string_view::npos)
	{
		return std::filesystem::path(std::u8string(Text.begin(), Text.end()));
	}
	const std::string Valid = FUtf8::MakeValidName(Text);
	return std::filesystem::path(std::u8string(Valid.begin(), Valid.end()));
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

std::optional<std::string> FFileHelper::FindWindowsDeviceName(std::string_view Name)
{
	// What Windows looks at is the name up to its first period or colon, without the spaces that end that.
	std::string_view Stem = Name.substr(0, Name.find_first_of(".:"));
	while (Stem.ends_with(' '))
	{
		Stem.remove_suffix(1);
	}
	// The devices are written with the letters A to Z; the superscript digits have no capitals.
	std::string Capitals(Stem);
	for (char& Character : Capitals)
	{
		if (Character >= 'a' && Character <= 'z')
		{
			Character = static_cast<char>(Character - 'a' + 'A');
		}
	}

	constexpr std::string_view Devices[] = {"CON", "PRN", "AUX", "NUL", "CONIN$", "CONOUT$"};
	if (std::ranges::find(Devices, std::string_view(Capitals)) != std::end(Devices))
	{
		return Capitals;
	}

	// A serial or a parallel port: COM or LPT and one digit, which may be the superscript 1, 2 or 3 of Latin-1.
	constexpr std::string_view Ports[] = {"COM", "LPT"};
	constexpr std::string_view SuperscriptDigits[] = {"\xC2\xB9", "\xC2\xB2", "\xC2\xB3"};
	for (const std::string_view Port : Ports)
	{
		if (!Capitals.starts_with(Port))
		{
			continue;
		}
		const std::string_view Number = std::string_view(Capitals).substr(Port.size());
		const bool bIsDigit = Number.size() == 1 && Number.front() >= '0' && Number.front() <= '9';
		const bool bIsSuperscript = std::ranges::find(SuperscriptDigits, Number) != std::end(SuperscriptDigits);
		if (bIsDigit || bIsSuperscript)
		{
			return Capitals;
		}
	}
	return std::nullopt;
}

bool FFileHelper::IsFreeOfDeviceNames(const std::filesystem::path& Path, std::string& OutError)
{
	// From the path's own name up to the first folder that is there, above which everything is there.
	std::optional<std::string> Refused;
	bool bIsOwnName = true;
	for (std::filesystem::path Part = Path; Part.has_relative_path(); Part = Part.parent_path())
	{
		// A device is neither a file nor a folder, though Windows says that it is there.
		std::error_code Error;
		const bool bIsFolder = std::filesystem::is_directory(Part, Error);
		const bool bIsThere = bIsFolder || (bIsOwnName && std::filesystem::is_regular_file(Part, Error));
		if (bIsThere)
		{
			break;
		}
		const std::string Name = PathToUtf8(Part.filename());
		if (const std::optional<std::string> Device = FindWindowsDeviceName(Name))
		{
			Refused = std::format(
				"the name \"{}\" is the device {} to Windows, which keeps no file or folder under it", Name, *Device);
		}
		bIsOwnName = false;
	}
	if (Refused.has_value())
	{
		OutError = std::move(*Refused);
		return false;
	}
	return true;
}

std::string FFileHelper::DescribeError(const std::error_code& Error)
{
	std::string Message = Error.message();
	const std::size_t End = Message.find_last_not_of(". \t\r\n");
	Message.erase(End == std::string::npos ? 0 : End + 1);
	return Message;
}
