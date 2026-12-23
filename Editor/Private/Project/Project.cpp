#include "Project/Project.h"

#include "Core/FileHelper.h"
#include "Json/JsonReader.h"
#include "Json/JsonValue.h"
#include "Json/JsonWriter.h"
#include "Platform/UserDirectories.h"
#include "Plugins/PluginDescriptor.h"

#include <algorithm>
#include <array>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace
{
	constexpr std::string_view FormatName = "WhiteWolfProject";

	/** The first format version whose files list the plugins that a project enables. */
	constexpr int64 FirstVersionWithPlugins = 2;

	/**
	 * The keys of a project file that this build knows and writes from what the project holds. "Plugins" is among them
	 * also for a file of version 1, which had no plugins, so that what such a file has under it is not written in the
	 * place of the project's plugins.
	 */
	constexpr std::array<std::string_view, 4> KnownKeys = {"Format", "Version", "Name", "Plugins"};

	/** The directory, in a person's documents, that the editor suggests to keep projects in. */
	constexpr const char* DefaultLocationName = "White Wolf Projects";

	/**
	 * Returns the text of a project file in the format version that this build writes, with the keys that this build
	 * knows first and then those that it does not know, which none of them may be.
	 */
	std::string WriteProjectText(
		const std::string& Name, const std::vector<std::string>& Plugins, const FJsonValue::FObject& UnknownMembers)
	{
		FJsonValue PluginNames = FJsonValue::MakeArray();
		for (const std::string& Plugin : Plugins)
		{
			PluginNames.AddElement(Plugin);
		}

		FJsonValue Document = FJsonValue::MakeObject();
		Document.SetMember("Format", FormatName);
		Document.SetMember("Version", FProject::FormatVersion);
		Document.SetMember("Name", Name);
		Document.SetMember("Plugins", std::move(PluginNames));
		for (const FJsonValue::FMember& Member : UnknownMembers)
		{
			Document.SetMember(Member.first, Member.second);
		}
		return FJsonWriter::Write(Document) + "\n";
	}

	/**
	 * Reads the plugins that a project file enables, from a file of a version that lists them.
	 *
	 * @param Document The file's JSON object.
	 * @param FileText The file's path, which the sentence that says what is wrong names.
	 * @param OutPlugins Receives the names of the plugins, in the order of their names, if they can be read.
	 * @param OutError Set to what is wrong if the file has no "Plugins", or it is not a list of names that plugins can
	 *		  have, each once.
	 * @return True if the plugins were read.
	 */
	bool ReadPlugins(const FJsonValue& Document,
		std::string_view FileText,
		std::vector<std::string>& OutPlugins,
		std::string& OutError)
	{
		const FJsonValue* const PluginsValue = Document.FindMember("Plugins");
		if (PluginsValue == nullptr)
		{
			OutError = std::format("'{}' does not say which plugins the project enables", FileText);
			return false;
		}
		if (!PluginsValue->IsArray())
		{
			OutError = std::format("\"Plugins\" in '{}' must be an array of the names of plugins, not {}",
				FileText,
				PluginsValue->GetTypeDescription());
			return false;
		}

		std::vector<std::string> Plugins;
		for (const FJsonValue& Element : PluginsValue->GetElements())
		{
			if (!Element.IsString())
			{
				OutError = std::format("\"Plugins\" in '{}' must hold the names of plugins and nothing else, not {}",
					FileText,
					Element.GetTypeDescription());
				return false;
			}
			const std::string& Plugin = Element.GetString();
			if (!FPluginDescriptor::IsValidName(Plugin))
			{
				OutError =
					std::format("\"Plugins\" in '{}' holds \"{}\", which no plugin can be called", FileText, Plugin);
				return false;
			}
			if (std::ranges::find(Plugins, Plugin) != Plugins.end())
			{
				OutError = std::format("\"Plugins\" in '{}' holds the plugin {} twice", FileText, Plugin);
				return false;
			}
			Plugins.push_back(Plugin);
		}

		std::ranges::sort(Plugins);
		OutPlugins = std::move(Plugins);
		return true;
	}

	/** Returns true if a project may be called this: what is allowed in a file name everywhere, and not blank. */
	bool IsValidName(std::string_view Name)
	{
		const auto IsAllowed = [](char Character)
		{
			const bool bIsLetter = (Character >= 'a' && Character <= 'z') || (Character >= 'A' && Character <= 'Z');
			const bool bIsDigit = Character >= '0' && Character <= '9';
			return bIsLetter || bIsDigit || Character == ' ' || Character == '-' || Character == '_';
		};
		const bool bHasVisibleCharacter = std::ranges::any_of(Name, [](char Character) { return Character != ' '; });
		return bHasVisibleCharacter && std::ranges::all_of(Name, IsAllowed);
	}

	/** Returns the project files in a directory, sorted. */
	std::vector<std::filesystem::path> FindProjectFiles(const std::filesystem::path& Directory)
	{
		std::vector<std::filesystem::path> Files;
		std::error_code ErrorCode;
		for (std::filesystem::directory_iterator Entry(Directory, ErrorCode);
			 !ErrorCode && Entry != std::filesystem::directory_iterator();
			 Entry.increment(ErrorCode))
		{
			if (Entry->is_regular_file(ErrorCode) && Entry->path().extension() == FProject::FileExtension)
			{
				Files.push_back(Entry->path());
			}
		}
		std::ranges::sort(Files);
		return Files;
	}
}

std::filesystem::path FProject::GetDefaultLocation()
{
	const std::filesystem::path Documents = FUserDirectories::GetDocumentsDirectory();
	return Documents.empty() ? std::filesystem::path() : Documents / DefaultLocationName;
}

std::optional<FProject> FProject::Create(
	const std::filesystem::path& Directory, const std::string& InName, std::string& OutError)
{
	if (!IsValidName(InName))
	{
		OutError = std::format("\"{}\" cannot be the name of a project: a name is made of letters, digits, spaces, "
							   "\"-\" and \"_\", and is not blank",
			InName);
		return std::nullopt;
	}
	// The project's file has its name, and Windows keeps no file under the name of a device (D-098).
	if (const std::optional<std::string> Device = FFileHelper::FindWindowsDeviceName(InName))
	{
		OutError = std::format(
			"\"{}\" cannot be the name of a project: it is the device {} to Windows, which keeps no file under it",
			InName,
			*Device);
		return std::nullopt;
	}
	if (Directory.empty())
	{
		OutError = "a project needs a directory";
		return std::nullopt;
	}

	const std::string DirectoryText = FFileHelper::PathToUtf8(Directory);
	std::error_code ErrorCode;
	if (std::filesystem::exists(Directory, ErrorCode) && !std::filesystem::is_directory(Directory, ErrorCode))
	{
		OutError = std::format("'{}' is a file, not a directory", DirectoryText);
		return std::nullopt;
	}
	if (!FindProjectFiles(Directory).empty())
	{
		OutError = std::format("the directory '{}' holds a project already", DirectoryText);
		return std::nullopt;
	}

	// A new project enables no plugin: its file says what the project needs, and nothing more (D-118).
	FProject Project;
	Project.Name = InName;
	Project.File = Directory / FFileHelper::PathFromUtf8(InName + std::string(FileExtension));

	// Writing the file creates the directory if it is not there.
	if (!Project.Save(OutError))
	{
		return std::nullopt;
	}

	const std::filesystem::path ContentDirectory = Project.GetContentDirectory();
	std::filesystem::create_directories(ContentDirectory, ErrorCode);
	if (ErrorCode)
	{
		OutError = std::format("cannot create the directory '{}': {}",
			FFileHelper::PathToUtf8(ContentDirectory),
			FFileHelper::DescribeError(ErrorCode));
		return std::nullopt;
	}
	return Project;
}

std::optional<FProject> FProject::Open(const std::filesystem::path& Path, std::string& OutError)
{
	const std::string PathText = FFileHelper::PathToUtf8(Path);

	std::filesystem::path ProjectFile = Path;
	std::error_code ErrorCode;
	if (std::filesystem::is_directory(Path, ErrorCode))
	{
		const std::vector<std::filesystem::path> Files = FindProjectFiles(Path);
		if (Files.empty())
		{
			OutError = std::format("the directory '{}' holds no project file ({})", PathText, FileExtension);
			return std::nullopt;
		}
		if (Files.size() > 1)
		{
			OutError = std::format("the directory '{}' holds {} project files; say which one", PathText, Files.size());
			return std::nullopt;
		}
		ProjectFile = Files.front();
	}

	std::string Text;
	if (!FFileHelper::LoadFileToString(ProjectFile, Text, OutError))
	{
		return std::nullopt;
	}

	const std::string FileText = FFileHelper::PathToUtf8(ProjectFile);
	FJsonValue Document;
	std::string ParseError;
	if (!FJsonReader::Parse(Text, Document, ParseError))
	{
		OutError = std::format("'{}' is not a project file: {}", FileText, ParseError);
		return std::nullopt;
	}

	const FJsonValue* const Format = Document.IsObject() ? Document.FindMember("Format") : nullptr;
	if (Format == nullptr || *Format != FJsonValue(FormatName))
	{
		OutError = std::format("'{}' is not a project file: it lacks \"Format\": \"{}\"", FileText, FormatName);
		return std::nullopt;
	}
	const FJsonValue* const Version = Document.FindMember("Version");
	if (Version == nullptr || !Version->IsInteger() || Version->GetInteger() < 1)
	{
		OutError = std::format("'{}' does not say which version of the project format it is", FileText);
		return std::nullopt;
	}
	if (Version->GetInteger() > FormatVersion)
	{
		OutError = std::format("'{}' is of version {} of the project format, and this editor reads up to version {}",
			FileText,
			Version->GetInteger(),
			FormatVersion);
		return std::nullopt;
	}
	const FJsonValue* const NameValue = Document.FindMember("Name");
	if (NameValue == nullptr || !NameValue->IsString() || NameValue->GetString().empty())
	{
		OutError = std::format("'{}' does not give the project a name", FileText);
		return std::nullopt;
	}

	FProject Project;
	Project.Name = NameValue->GetString();
	// Version 1 had no plugins, and its builds read nothing more of a file: in a file of that version, neither does
	// this one.
	const bool bListsPlugins = Version->GetInteger() >= FirstVersionWithPlugins;
	if (bListsPlugins && !ReadPlugins(Document, FileText, Project.Plugins, OutError))
	{
		return std::nullopt;
	}
	// What a person or a later build put into the file is not lost when this build writes it again.
	for (const FJsonValue::FMember& Member : Document.GetMembers())
	{
		if (std::ranges::find(KnownKeys, Member.first) == KnownKeys.end())
		{
			Project.UnknownMembers.push_back(Member);
		}
	}
	Project.File = std::move(ProjectFile);
	return Project;
}

std::filesystem::path FProject::GetDirectory() const
{
	return File.parent_path();
}

std::filesystem::path FProject::GetContentDirectory() const
{
	return GetDirectory() / FFileHelper::PathFromUtf8(ContentDirectoryName);
}

std::filesystem::path FProject::GetSourceDirectory() const
{
	return GetDirectory() / FFileHelper::PathFromUtf8(SourceDirectoryName);
}

std::filesystem::path FProject::GetIntermediateDirectory() const
{
	return GetDirectory() / FFileHelper::PathFromUtf8(IntermediateDirectoryName);
}

void FProject::SetPlugins(std::vector<std::string> Names)
{
	for (const std::string& Plugin : Names)
	{
		WW_CHECKF(FPluginDescriptor::IsValidName(Plugin), "A project cannot enable a plugin called \"{}\"", Plugin);
	}
	std::ranges::sort(Names);
	const auto Repeated = std::ranges::adjacent_find(Names);
	WW_CHECKF(Repeated == Names.end(), "A project was given the plugin {} twice", *Repeated);
	Plugins = std::move(Names);
}

bool FProject::Save(std::string& OutError) const
{
	return FFileHelper::SaveStringToFile(WriteProjectText(Name, Plugins, UnknownMembers), File, OutError);
}
