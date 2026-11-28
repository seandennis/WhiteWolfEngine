#include "Commands/CommandPicture.h"

#include "Commands/CommandArguments.h"
#include "Core/FileHelper.h"
#include "Editor.h"
#include "Rendering/Image.h"
#include "Rendering/ImageFile.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <format>
#include <utility>
#include <vector>

namespace
{
	/** Returns true if the name of a file ends in ".png", in capitals or not. */
	bool IsPngFile(const std::filesystem::path& File)
	{
		const std::string Extension = FFileHelper::PathToUtf8(File.extension());
		constexpr std::string_view PngExtension = ".png";
		return std::ranges::equal(Extension,
			PngExtension,
			[](char Letter, char PngLetter)
			{ return std::tolower(static_cast<unsigned char>(Letter)) == static_cast<unsigned char>(PngLetter); });
	}
}

bool FCommandPicture::ReadPath(
	const FCommandArguments& Arguments, std::filesystem::path& OutFile, std::string& OutError)
{
	if (!Arguments.Has("Path"))
	{
		OutFile.clear();
		return true;
	}

	const std::filesystem::path File = FFileHelper::PathFromUtf8(Arguments.GetString("Path"));
	// A picture is no asset: written into the content directory, a PNG file would become a texture of the project.
	if (!File.is_absolute())
	{
		OutError =
			"Path must be a whole path, such as C:/Pictures/Level1.png: a picture is no file of the project, and "
			"a relative path would be taken as one.";
		return false;
	}
	if (!IsPngFile(File))
	{
		OutError = "Path must name a PNG file, whose name ends in \".png\".";
		return false;
	}
	OutFile = File;
	return true;
}

FCommandResult FCommandPicture::Finish(
	FEditor& Editor, const FImage& Picture, const std::filesystem::path& File, FJsonValue Value)
{
	std::string Error;
	if (!File.empty())
	{
		if (!FImageFile::SavePng(Picture, File, Error))
		{
			return FCommandResult::Failure(std::format("The picture was drawn and could not be written: {}.", Error));
		}
		// A whole path may be one into the project's content, where a PNG file is a picture of the project.
		Editor.NoteContentChange();
		Value.SetMember("Path", FFileHelper::PathToUtf8(File));
		return FCommandResult::Success(std::move(Value));
	}

	std::vector<std::byte> PngFile;
	if (!FImageFile::SavePngToMemory(Picture, PngFile, Error))
	{
		return FCommandResult::Failure(std::format("The picture was drawn and could not be encoded: {}.", Error));
	}
	return FCommandResult::SuccessWithPicture(std::move(Value), std::move(PngFile));
}
