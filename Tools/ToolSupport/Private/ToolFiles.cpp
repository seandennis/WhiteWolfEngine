#include "ToolFiles.h"

#include <algorithm>
#include <cstddef>
#include <format>
#include <fstream>
#include <iterator>
#include <system_error>

namespace
{
#if defined(_WIN32)
	/** Appends a character to text, as the one to four bytes of UTF-8 that encode it. */
	void AppendUtf8(std::string& Text, char32_t Character)
	{
		const auto Append = [&Text](char32_t Byte)
		{
			Text.push_back(static_cast<char>(Byte));
		};
		if (Character < 0x80)
		{
			Append(Character);
		}
		else if (Character < 0x800)
		{
			Append(0xC0 | (Character >> 6));
			Append(0x80 | (Character & 0x3F));
		}
		else if (Character < 0x10000)
		{
			Append(0xE0 | (Character >> 12));
			Append(0x80 | ((Character >> 6) & 0x3F));
			Append(0x80 | (Character & 0x3F));
		}
		else
		{
			Append(0xF0 | (Character >> 18));
			Append(0x80 | ((Character >> 12) & 0x3F));
			Append(0x80 | ((Character >> 6) & 0x3F));
			Append(0x80 | (Character & 0x3F));
		}
	}

	/**
	 * Returns a name as Windows keeps it, in UTF-16, as UTF-8 text. Windows lets a name hold half of a surrogate pair
	 * without the other half, which no text can hold: such a half becomes U+FFFD, and bOutIsText says whether there
	 * was one. The standard library's own conversion throws for one.
	 */
	std::string ConvertToUtf8(std::wstring_view Name, bool& bOutIsText)
	{
		constexpr char32_t FirstHigh = 0xD800;
		constexpr char32_t FirstLow = 0xDC00;
		constexpr char32_t LastLow = 0xDFFF;
		constexpr char32_t ReplacementCharacter = 0xFFFD;
		bOutIsText = true;
		std::string Text;
		for (std::size_t Index = 0; Index < Name.size(); ++Index)
		{
			const char32_t Unit = static_cast<char16_t>(Name[Index]);
			if (Unit < FirstHigh || Unit > LastLow)
			{
				AppendUtf8(Text, Unit);
				continue;
			}
			const char32_t Next = Index + 1 < Name.size() ? static_cast<char16_t>(Name[Index + 1]) : U'\0';
			if (Unit < FirstLow && Next >= FirstLow && Next <= LastLow)
			{
				AppendUtf8(Text, 0x10000 + ((Unit - FirstHigh) << 10) + (Next - FirstLow));
				++Index;
				continue;
			}
			AppendUtf8(Text, ReplacementCharacter);
			bOutIsText = false;
		}
		return Text;
	}

	/** Returns true if FToolFiles::ToUtf8 writes a path exactly: unless a name in it is one that no text can hold. */
	bool IsWrittenExactly(const std::filesystem::path& Path)
	{
		bool bIsText = true;
		ConvertToUtf8(Path.native(), bIsText);
		return bIsText;
	}
#else
	/** Returns true if FToolFiles::ToUtf8 writes a path exactly, which it always does: it writes the bytes of names. */
	bool IsWrittenExactly(const std::filesystem::path& /*Path*/)
	{
		return true;
	}
#endif
}

std::string FToolFiles::ToUtf8(const std::filesystem::path& Path)
{
#if defined(_WIN32)
	bool bIsText = true;
	return ConvertToUtf8(Path.generic_wstring(), bIsText);
#else
	return Path.generic_string();
#endif
}

bool FToolFiles::FindFiles(const std::filesystem::path& Root,
	std::span<const std::string_view> Extensions,
	std::vector<std::filesystem::path>& OutFiles,
	std::string& OutError)
{
	OutFiles.clear();
	OutError.clear();

	std::error_code Error;
	std::filesystem::recursive_directory_iterator Iterator(Root, Error);
	const std::filesystem::recursive_directory_iterator End;
	while (!Error && Iterator != End)
	{
		const std::filesystem::directory_entry& Entry = *Iterator;
		const std::string Extension = ToUtf8(Entry.path().extension());
		const bool bHasWantedExtension = std::ranges::find(Extensions, Extension) != Extensions.end();
		std::error_code EntryError;
		if (bHasWantedExtension && Entry.is_regular_file(EntryError))
		{
			// The tools name what they find in what they write, which a name that is no text would not name.
			if (!IsWrittenExactly(Entry.path()))
			{
				OutFiles.clear();
				OutError = std::format("the name of '{}' is not text", ToUtf8(Entry.path()));
				return false;
			}
			OutFiles.push_back(Entry.path());
		}

		Iterator.increment(Error);
	}

	if (Error)
	{
		OutFiles.clear();
		OutError = std::format("cannot read the directory '{}': {}", ToUtf8(Root), Error.message());
		return false;
	}

	// Every name is text, so that two files are never one text.
	std::ranges::sort(OutFiles,
		[](const std::filesystem::path& Left, const std::filesystem::path& Right)
		{ return ToUtf8(Left) < ToUtf8(Right); });
	return true;
}

bool FToolFiles::ReadTextFile(const std::filesystem::path& Path, std::string& OutText)
{
	OutText.clear();

	std::ifstream Stream(Path, std::ios::binary);
	if (!Stream)
	{
		return false;
	}

	OutText.assign(std::istreambuf_iterator<char>(Stream), std::istreambuf_iterator<char>());
	return !Stream.bad();
}

bool FToolFiles::WriteTextFileIfChanged(const std::filesystem::path& Path, std::string_view Text)
{
	std::string ExistingText;
	if (ReadTextFile(Path, ExistingText) && ExistingText == Text)
	{
		return true;
	}

	std::error_code Error;
	std::filesystem::create_directories(Path.parent_path(), Error);
	if (Error)
	{
		return false;
	}

	std::ofstream Stream(Path, std::ios::binary | std::ios::trunc);
	Stream.write(Text.data(), static_cast<std::streamsize>(Text.size()));
	Stream.flush();
	return Stream.good();
}
