#include "Scripting/GameModuleStamp.h"

#include "Core/FileHelper.h"
#include "Json/JsonReader.h"
#include "Json/JsonValue.h"
#include "Json/JsonWriter.h"

#include <format>
#include <utility>

namespace
{
	constexpr std::string_view FormatName = "WhiteWolfGameModule";

	/** A member of the stamp whose value is a text, and where it is kept. */
	struct FTextMember
	{
		std::string_view Key;
		std::string FGameModuleStamp::*Text;
	};

	/** The members whose values are texts, in the order in which they are written. */
	constexpr FTextMember TextMembers[] = {
		{"CompilerId", &FGameModuleStamp::CompilerId},
		{"CompilerVersion", &FGameModuleStamp::CompilerVersion},
		{"Configuration", &FGameModuleStamp::Configuration},
		{"Sanitizers", &FGameModuleStamp::Sanitizers},
		{"EngineInterface", &FGameModuleStamp::EngineInterface},
		{"SourceDirectory", &FGameModuleStamp::SourceDirectory},
	};
}

std::optional<FGameModuleStamp> FGameModuleStamp::Parse(std::string_view Text, std::string& OutError)
{
	FJsonValue Json;
	std::string ParseError;
	if (!FJsonReader::Parse(Text, Json, ParseError))
	{
		OutError = std::format("the stamp of a game module is not valid JSON: {}", ParseError);
		return std::nullopt;
	}
	const FJsonValue* const FormatValue = Json.IsObject() ? Json.FindMember("Format") : nullptr;
	if (FormatValue == nullptr || !FormatValue->IsString() || FormatValue->GetString() != FormatName)
	{
		OutError = std::format("this is not the stamp of a game module: \"Format\" must be \"{}\"", FormatName);
		return std::nullopt;
	}
	const FJsonValue* const VersionValue = Json.FindMember("Version");
	if (VersionValue == nullptr || !VersionValue->IsInteger())
	{
		OutError = "\"Version\" must be a whole number";
		return std::nullopt;
	}
	if (VersionValue->GetInteger() != FormatVersion)
	{
		OutError = std::format("the stamp of the game module is of format version {}, and this build reads version {}",
			VersionValue->GetInteger(),
			FormatVersion);
		return std::nullopt;
	}

	FGameModuleStamp Stamp;
	for (const FTextMember& Member : TextMembers)
	{
		const FJsonValue* const Value = Json.FindMember(Member.Key);
		if (Value == nullptr || !Value->IsString())
		{
			OutError = std::format("\"{}\" must be a string", Member.Key);
			return std::nullopt;
		}
		Stamp.*Member.Text = Value->GetString();
	}

	const FJsonValue* const LibraryValue = Json.FindMember("Library");
	const bool bHasLibrary = LibraryValue != nullptr && LibraryValue->IsObject();
	const FJsonValue* const SizeValue = bHasLibrary ? LibraryValue->FindMember("Size") : nullptr;
	const FJsonValue* const WriteTimeValue = bHasLibrary ? LibraryValue->FindMember("WriteTimeSeconds") : nullptr;
	const bool bHasSize = SizeValue != nullptr && SizeValue->IsInteger() && SizeValue->GetInteger() >= 0;
	const bool bHasWriteTime = WriteTimeValue != nullptr && WriteTimeValue->IsInteger();
	if (!bHasSize || !bHasWriteTime)
	{
		OutError = "\"Library\" must have a \"Size\" and a \"WriteTimeSeconds\", which are whole numbers";
		return std::nullopt;
	}
	Stamp.LibrarySize = static_cast<uint64>(SizeValue->GetInteger());
	Stamp.LibraryWriteTimeSeconds = WriteTimeValue->GetInteger();

	const FJsonValue* const ClassesValue = Json.FindMember("Classes");
	if (ClassesValue == nullptr || !ClassesValue->IsArray())
	{
		OutError = "\"Classes\" must be an array";
		return std::nullopt;
	}
	for (const FJsonValue& Element : ClassesValue->GetElements())
	{
		if (!Element.IsString())
		{
			OutError = std::format("each of \"Classes\" must be a string, not {}", Element.GetTypeDescription());
			return std::nullopt;
		}
		Stamp.Classes.push_back(Element.GetString());
	}
	return Stamp;
}

std::optional<FGameModuleStamp> FGameModuleStamp::LoadFromFile(const std::filesystem::path& Path, std::string& OutError)
{
	std::string Text;
	if (!FFileHelper::LoadFileToString(Path, Text, OutError))
	{
		return std::nullopt;
	}
	std::string ParseError;
	std::optional<FGameModuleStamp> Stamp = Parse(Text, ParseError);
	if (!Stamp.has_value())
	{
		OutError = std::format("{}: {}", FFileHelper::PathToUtf8(Path), ParseError);
	}
	return Stamp;
}

std::string FGameModuleStamp::ToText() const
{
	FJsonValue Json = FJsonValue::MakeObject();
	Json.SetMember("Format", FormatName);
	Json.SetMember("Version", FormatVersion);
	for (const FTextMember& Member : TextMembers)
	{
		Json.SetMember(std::string(Member.Key), this->*Member.Text);
	}
	FJsonValue Library = FJsonValue::MakeObject();
	Library.SetMember("Size", LibrarySize);
	Library.SetMember("WriteTimeSeconds", LibraryWriteTimeSeconds);
	Json.SetMember("Library", std::move(Library));
	FJsonValue ClassNames = FJsonValue::MakeArray();
	for (const std::string& ClassName : Classes)
	{
		ClassNames.AddElement(ClassName);
	}
	Json.SetMember("Classes", std::move(ClassNames));
	return FJsonWriter::Write(Json) + "\n";
}
