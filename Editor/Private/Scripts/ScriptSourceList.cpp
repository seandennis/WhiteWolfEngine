#include "Scripts/ScriptSourceList.h"

#include "Core/FileHelper.h"
#include "Core/FileStamp.h"
#include "Json/JsonReader.h"
#include "Json/JsonValue.h"
#include "Json/JsonWriter.h"
#include "Project/Project.h"
#include "Scripting/GameModuleStamp.h"
#include "Scripts/ScriptFiles.h"

#include <algorithm>
#include <format>
#include <system_error>
#include <utility>

namespace
{
	constexpr std::string_view FormatName = "WhiteWolfScriptSources";

	/** The size and the time of a file as the list has them. */
	struct FSizeAndTime
	{
		int64 Size = 0;
		int64 WriteTimeSeconds = 0;

		bool operator==(const FSizeAndTime& Other) const = default;
	};

	void AddSizeAndTime(FJsonValue& Value, const FSizeAndTime& SizeAndTime)
	{
		Value.SetMember("Size", SizeAndTime.Size);
		Value.SetMember("WriteTimeSeconds", SizeAndTime.WriteTimeSeconds);
	}

	std::optional<FSizeAndTime> ReadSizeAndTime(const FJsonValue& Value)
	{
		const FJsonValue* const Size = Value.IsObject() ? Value.FindMember("Size") : nullptr;
		const FJsonValue* const WriteTime = Value.IsObject() ? Value.FindMember("WriteTimeSeconds") : nullptr;
		if (Size == nullptr || !Size->IsInteger() || WriteTime == nullptr || !WriteTime->IsInteger())
		{
			return std::nullopt;
		}
		return FSizeAndTime{Size->GetInteger(), WriteTime->GetInteger()};
	}

	/** Returns the library that the stamp of a module names, or nothing where there is no stamp that can be read. */
	std::optional<FSizeAndTime> FindLibrary(const std::filesystem::path& BuiltDirectory)
	{
		// What is wrong with the stamp is said by whoever loads the module.
		std::string IgnoredError;
		const std::optional<FGameModuleStamp> Stamp = FGameModuleStamp::LoadFromFile(
			BuiltDirectory / FFileHelper::PathFromUtf8(FGameModuleStamp::FileName), IgnoredError);
		if (!Stamp.has_value())
		{
			return std::nullopt;
		}
		return FSizeAndTime{static_cast<int64>(Stamp->LibrarySize), Stamp->LibraryWriteTimeSeconds};
	}

	/** A list of sources as its file has it, with the library that it is the list of. */
	struct FSavedList
	{
		FSizeAndTime Library;
		FScriptSourceList Sources;
	};

	std::optional<FSavedList> Parse(std::string_view Text, std::string& OutError)
	{
		FJsonValue Json;
		std::string ParseError;
		if (!FJsonReader::Parse(Text, Json, ParseError))
		{
			OutError = std::format("the list of the sources is not valid JSON: {}", ParseError);
			return std::nullopt;
		}
		const FJsonValue* const Format = Json.IsObject() ? Json.FindMember("Format") : nullptr;
		if (Format == nullptr || !Format->IsString() || Format->GetString() != FormatName)
		{
			OutError =
				std::format("this is not a list of the sources of scripts: \"Format\" must be \"{}\"", FormatName);
			return std::nullopt;
		}
		const FJsonValue* const Version = Json.FindMember("Version");
		if (Version == nullptr || !Version->IsInteger() || Version->GetInteger() != FScriptSourceList::FormatVersion)
		{
			OutError = std::format(
				"\"Version\" must be {}, the version that this build reads", FScriptSourceList::FormatVersion);
			return std::nullopt;
		}
		const FJsonValue* const LibraryValue = Json.FindMember("Library");
		const std::optional<FSizeAndTime> Library =
			LibraryValue != nullptr ? ReadSizeAndTime(*LibraryValue) : std::nullopt;
		const FJsonValue* const FilesValue = Json.FindMember("Files");
		if (!Library.has_value() || FilesValue == nullptr || !FilesValue->IsArray())
		{
			OutError = "\"Library\" must have a \"Size\" and a \"WriteTimeSeconds\", which are whole numbers, and "
					   "\"Files\" must be an array";
			return std::nullopt;
		}

		FSavedList List;
		List.Library = *Library;
		for (const FJsonValue& Element : FilesValue->GetElements())
		{
			const FJsonValue* const File = Element.IsObject() ? Element.FindMember("File") : nullptr;
			const std::optional<FSizeAndTime> SizeAndTime = ReadSizeAndTime(Element);
			if (File == nullptr || !File->IsString() || !SizeAndTime.has_value())
			{
				OutError = "each of \"Files\" must have a \"File\", which is a string, and a \"Size\" and a "
						   "\"WriteTimeSeconds\", which are whole numbers";
				return std::nullopt;
			}
			List.Sources.Files.push_back({File->GetString(), SizeAndTime->Size, SizeAndTime->WriteTimeSeconds});
		}
		return List;
	}
}

FScriptSourceList FScriptSourceList::FindCurrent(const FProject& Project)
{
	FScriptSourceList List;
	for (const std::filesystem::path& Path : FScriptFiles::Find(Project))
	{
		if (std::optional<std::string> File = FFileHelper::ConvertPathToUtf8(Path))
		{
			const FFileStamp Stamp = FFileStamp::Read(Project.GetDirectory() / Path);
			List.Files.push_back({std::move(*File), static_cast<int64>(Stamp.Size), Stamp.GetWriteTimeSeconds()});
		}
	}
	std::ranges::sort(List.Files, {}, &FSource::File);
	return List;
}

bool FScriptSourceList::SaveTo(const std::filesystem::path& BuiltDirectory, std::string& OutError) const
{
	const std::optional<FSizeAndTime> Library = FindLibrary(BuiltDirectory);
	if (!Library.has_value())
	{
		return true;
	}
	FJsonValue LibraryValue = FJsonValue::MakeObject();
	AddSizeAndTime(LibraryValue, *Library);
	FJsonValue FileList = FJsonValue::MakeArray();
	for (const FSource& Source : Files)
	{
		FJsonValue Item = FJsonValue::MakeObject();
		Item.SetMember("File", Source.File);
		AddSizeAndTime(Item, {Source.Size, Source.WriteTimeSeconds});
		FileList.AddElement(std::move(Item));
	}
	FJsonValue Json = FJsonValue::MakeObject();
	Json.SetMember("Format", FormatName);
	Json.SetMember("Version", FormatVersion);
	Json.SetMember("Library", std::move(LibraryValue));
	Json.SetMember("Files", std::move(FileList));
	return FFileHelper::SaveStringToFile(
		FJsonWriter::Write(Json) + "\n", BuiltDirectory / FFileHelper::PathFromUtf8(FileName), OutError);
}

std::optional<FScriptSourceList> FScriptSourceList::LoadFrom(
	const std::filesystem::path& BuiltDirectory, std::string& OutError)
{
	OutError.clear();
	const std::filesystem::path Path = BuiltDirectory / FFileHelper::PathFromUtf8(FileName);
	const std::optional<FSizeAndTime> Library = FindLibrary(BuiltDirectory);
	std::error_code ErrorCode;
	if (!Library.has_value() || !std::filesystem::is_regular_file(Path, ErrorCode))
	{
		return std::nullopt;
	}
	std::string Text;
	if (!FFileHelper::LoadFileToString(Path, Text, OutError))
	{
		return std::nullopt;
	}
	std::string ParseError;
	std::optional<FSavedList> List = Parse(Text, ParseError);
	if (!List.has_value())
	{
		OutError = std::format("{}: {}", FFileHelper::PathToUtf8(Path), ParseError);
		return std::nullopt;
	}
	// The list of a build before, whose place that of the last could not take.
	if (List->Library != *Library)
	{
		return std::nullopt;
	}
	return std::move(List->Sources);
}
