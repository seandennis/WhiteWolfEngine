#include "Scripts/ScriptBuildDescription.h"

#include "Core/FileHelper.h"
#include "Json/JsonReader.h"
#include "Json/JsonValue.h"
#include "Platform/NativeLibrary.h"

#include <format>
#include <system_error>
#include <utility>

namespace
{
	constexpr std::string_view FormatName = "WhiteWolfGameModuleBuild";

	/** A member of the file whose value is a text, and where it is kept. */
	struct FTextMember
	{
		std::string_view Key;
		std::string FScriptBuildDescription::*Text;
	};

	/** A member of the file whose value is a path, and where it is kept. */
	struct FPathMember
	{
		std::string_view Key;
		std::filesystem::path FScriptBuildDescription::*Path;
	};

	constexpr FTextMember TextMembers[] = {
		{"Generator", &FScriptBuildDescription::Generator},
		{"GeneratorPlatform", &FScriptBuildDescription::GeneratorPlatform},
		{"GeneratorToolset", &FScriptBuildDescription::GeneratorToolset},
		{"GeneratorInstance", &FScriptBuildDescription::GeneratorInstance},
		{"CompilerId", &FScriptBuildDescription::CompilerId},
		{"Configuration", &FScriptBuildDescription::Configuration},
	};

	constexpr FPathMember PathMembers[] = {
		{"CMake", &FScriptBuildDescription::CMake},
		{"MakeProgram", &FScriptBuildDescription::MakeProgram},
		{"CxxCompiler", &FScriptBuildDescription::CxxCompiler},
		{"EngineSourceDirectory", &FScriptBuildDescription::EngineSourceDirectory},
	};

	/** Returns the text that a document has under a key, or null, with the reason in OutError, if it has none. */
	const std::string* FindText(const FJsonValue& Document, std::string_view Key, std::string& OutError)
	{
		const FJsonValue* const Value = Document.FindMember(Key);
		if (Value == nullptr || !Value->IsString())
		{
			OutError = std::format("\"{}\" must be a string", Key);
			return nullptr;
		}
		return &Value->GetString();
	}

	/** Reads the text of the file into Description, whose File is left as it is. */
	bool Parse(std::string_view Text, FScriptBuildDescription& Description, std::string& OutError)
	{
		FJsonValue Document;
		std::string ParseError;
		if (!FJsonReader::Parse(Text, Document, ParseError))
		{
			OutError = std::format("this is not valid JSON: {}", ParseError);
			return false;
		}
		const FJsonValue* const Format = Document.IsObject() ? Document.FindMember("Format") : nullptr;
		if (Format == nullptr || *Format != FJsonValue(FormatName))
		{
			OutError = std::format(
				"this does not say what a game module is built with: \"Format\" must be \"{}\"", FormatName);
			return false;
		}
		const FJsonValue* const Version = Document.FindMember("Version");
		if (Version == nullptr || !Version->IsInteger())
		{
			OutError = "\"Version\" must be a whole number";
			return false;
		}
		if (Version->GetInteger() != FScriptBuildDescription::FormatVersion)
		{
			OutError = std::format("this is of format version {}, and this editor reads version {}",
				Version->GetInteger(),
				FScriptBuildDescription::FormatVersion);
			return false;
		}

		for (const FTextMember& Member : TextMembers)
		{
			const std::string* const Value = FindText(Document, Member.Key, OutError);
			if (Value == nullptr)
			{
				return false;
			}
			Description.*Member.Text = *Value;
		}
		for (const FPathMember& Member : PathMembers)
		{
			const std::string* const Value = FindText(Document, Member.Key, OutError);
			if (Value == nullptr)
			{
				return false;
			}
			Description.*Member.Path = FFileHelper::PathFromUtf8(*Value);
		}
		return true;
	}
}

bool FScriptBuildDescription::UsesVisualStudio() const
{
	return Generator.starts_with("Visual Studio ");
}

bool FScriptBuildDescription::AreEngineSourcesThere(std::string& OutError) const
{
	std::error_code Error;
	if (!std::filesystem::is_directory(EngineSourceDirectory, Error))
	{
		OutError = std::format("the sources that the engine was built from are not there any more: '{}'",
			FFileHelper::PathToUtf8(EngineSourceDirectory));
		return false;
	}
	return true;
}

std::filesystem::path FScriptBuildDescription::GetEngineFile()
{
	return FNativeLibrary::GetEngineLibraryPath().parent_path() / FFileHelper::PathFromUtf8(FileName);
}

std::optional<FScriptBuildDescription> FScriptBuildDescription::LoadFromFile(
	const std::filesystem::path& Path, std::string& OutError)
{
	std::string FileText;
	if (!FFileHelper::LoadFileToString(Path, FileText, OutError))
	{
		return std::nullopt;
	}

	FScriptBuildDescription Description;
	std::string ParseError;
	if (!Parse(FileText, Description, ParseError))
	{
		OutError = std::format("{}: {}", FFileHelper::PathToUtf8(Path), ParseError);
		return std::nullopt;
	}
	Description.Text = std::move(FileText);
	std::error_code ErrorCode;
	Description.File = std::filesystem::absolute(Path, ErrorCode);
	if (ErrorCode)
	{
		OutError = std::format("{}: {}", FFileHelper::PathToUtf8(Path), FFileHelper::DescribeError(ErrorCode));
		return std::nullopt;
	}
	return Description;
}
