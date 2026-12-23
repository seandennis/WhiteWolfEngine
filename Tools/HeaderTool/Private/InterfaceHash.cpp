#include "InterfaceHash.h"

#include "ToolFiles.h"

#include <cstddef>
#include <format>
#include <vector>

namespace
{
	constexpr std::string_view HeaderExtensions[] = {".h"};

	/** The prime of the 64-bit FNV-1a hash. */
	constexpr uint64 HashPrime = 0x100000001B3;
}

bool FInterfaceHash::Compute(std::span<const std::filesystem::path> Roots, std::string& OutHash, std::string& OutError)
{
	OutHash.clear();
	OutError.clear();

	FInterfaceHash Interface;
	for (std::size_t RootIndex = 0; RootIndex < Roots.size(); ++RootIndex)
	{
		const std::filesystem::path& Root = Roots[RootIndex];
		std::vector<std::filesystem::path> HeaderPaths;
		if (!FToolFiles::FindFiles(Root, HeaderExtensions, HeaderPaths, OutError))
		{
			return false;
		}

		for (const std::filesystem::path& HeaderPath : HeaderPaths)
		{
			std::string Source;
			if (!FToolFiles::ReadTextFile(HeaderPath, Source))
			{
				OutError = std::format("cannot read '{}'", FToolFiles::ToUtf8(HeaderPath));
				return false;
			}
			// A header is included by its path below its root, and of two such headers the one of the first root is
			// found: so both are part of what the code that includes it was compiled with.
			Interface.AddText(std::format("{}/{}", RootIndex, FToolFiles::ToUtf8(HeaderPath.lexically_relative(Root))));
			Interface.AddText(Source);
		}
	}

	OutHash = std::format("{:016x}", Interface.Hash);
	return true;
}

void FInterfaceHash::AddText(std::string_view Text)
{
	const uint64 Size = Text.size();
	for (int32 Shift = 0; Shift < 64; Shift += 8)
	{
		AddByte(static_cast<uint8>((Size >> Shift) & 0xFF));
	}
	for (const char Character : Text)
	{
		AddByte(static_cast<uint8>(Character));
	}
}

void FInterfaceHash::AddByte(uint8 Byte)
{
	Hash ^= Byte;
	Hash *= HashPrime;
}
