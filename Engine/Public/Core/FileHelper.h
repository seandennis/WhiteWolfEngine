#pragma once

#include "Core/CoreTypes.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

/** Reads, writes and compares whole files, and names them. */
class FFileHelper
{
public:
	/**
	 * Reads a file into a string, byte for byte.
	 *
	 * @param OutText Receives the content. Unchanged on failure.
	 * @param OutError Receives the reason on failure, including the path.
	 * @return True if the file was read.
	 */
	ENGINE_API static bool LoadFileToString(
		const std::filesystem::path& Path, std::string& OutText, std::string& OutError);

	/** What the name of the temporary file through which SaveStringToFile writes a file ends in, after the file's. */
	static constexpr std::string_view TemporaryFileSuffix = ".saving";

	/**
	 * Writes a string to a file, byte for byte, creating the file's directory if needed.
	 *
	 * The text is written to a temporary file beside the target, named as the target with TemporaryFileSuffix, which
	 * then replaces the target in one step. A failure, or a crash part-way through, therefore leaves an existing file
	 * as it was instead of half-written. A
	 * failure also takes away the folders that the call made for the file. Nothing is written, and no folder made,
	 * where the file or a folder that would be made has a name that Windows takes for a device
	 * (IsFreeOfDeviceNames), on every system.
	 *
	 * @param OutError Receives the reason on failure, including the path.
	 * @return True if the file now holds Text.
	 */
	ENGINE_API static bool SaveStringToFile(
		std::string_view Text, const std::filesystem::path& Path, std::string& OutError);

	/**
	 * Returns true if two files hold the same bytes. They are read a part at a time, so that large files are not held
	 * in memory whole, and files of different sizes are not read at all. A file that cannot be read, or is no file,
	 * is taken to differ from every other.
	 */
	ENGINE_API static bool HaveSameBytes(const std::filesystem::path& First, const std::filesystem::path& Second);

	/**
	 * Returns a path as UTF-8 text, for messages and for saving in files. It never fails: what a path can hold and
	 * text cannot, half of a surrogate pair in a name on Windows or bytes that are not UTF-8 elsewhere, becomes the
	 * replacement character, U+FFFD, and the text then names another path. A name that is read to be used again is
	 * converted with ConvertPathToUtf8.
	 */
	ENGINE_API static std::string PathToUtf8(const std::filesystem::path& Path);

	/**
	 * Returns a path as UTF-8 text exactly, with forward slashes between its parts as an asset path has them, or
	 * nothing if the path holds what text cannot: half of a surrogate pair in a name on Windows, or bytes that are
	 * not UTF-8 elsewhere. For a name that is read from the file system to name the same file again.
	 */
	ENGINE_API static std::optional<std::string> ConvertPathToUtf8(const std::filesystem::path& Path);

	/**
	 * Returns the path that UTF-8 text names: the opposite of PathToUtf8. It never fails: bytes of text that are not
	 * UTF-8, and U+0000, at which the system would end the name, become the replacement character, U+FFFD
	 * (FUtf8::MakeValidName), and the path then names another file, which may be there. So text that comes in from
	 * outside is checked where it comes in, before a path is made of it (D-099).
	 */
	ENGINE_API static std::filesystem::path PathFromUtf8(std::string_view Text);

	/**
	 * Returns true if two names of files, or two paths written alike, are the same where capitals are not told
	 * apart: equal but for the case of their letters, as Windows compares the names of files. On Windows this is the
	 * system's own comparison, for every letter that has a capital; elsewhere it is the letters A to Z.
	 *
	 * @param First UTF-8 text.
	 * @param Second UTF-8 text.
	 */
	ENGINE_API static bool IsSameNameIgnoringCase(std::string_view First, std::string_view Second);

	/**
	 * Returns the device that Windows takes the name of a file or folder for, in whatever folder it is, or nothing if
	 * it takes the name for none. The devices are CON, PRN, AUX, NUL, CONIN$, CONOUT$, COM0 to COM9 and LPT0 to LPT9,
	 * the digits 1, 2 and 3 also written as superscripts; a name is one of them in any capitals, alone, with spaces
	 * after it, or followed by a period or a colon and anything, as "aux.png" is AUX. These are the names that
	 * Microsoft tells programs to give no file, because Windows takes them, or has taken them, for devices: Windows
	 * 11 opens the device under NUL, Windows 10 under the others as well. The answer is the same on every system.
	 *
	 * @param Name One name of a path, without the folders above it: UTF-8 text.
	 * @return The device as Windows writes it, in capitals.
	 */
	ENGINE_API static std::optional<std::string> FindWindowsDeviceName(std::string_view Name);

	/**
	 * Returns true if making a path would make no file or folder under a name that Windows takes for a device
	 * (FindWindowsDeviceName): neither the path's own name, unless a file or a folder is there under it, nor the name
	 * of a folder above it that is not there as a folder. What is there already was named by whoever made it, and is
	 * not judged.
	 * Windows says of a device that it is there, and a file written under its name goes to it. The answer is the same
	 * on every system.
	 *
	 * @param OutError Receives the reason if the answer is false, as words to put into a sentence: the outermost of
	 * the names that would be made under a device's name, and the device.
	 */
	ENGINE_API static bool IsFreeOfDeviceNames(const std::filesystem::path& Path, std::string& OutError);

	/**
	 * Returns what the operating system says about an error of the file system, as words to put into a sentence:
	 * without the full stop, the spaces and the line break that some systems end theirs with.
	 */
	ENGINE_API static std::string DescribeError(const std::error_code& Error);
};
