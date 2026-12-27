#include "Plugins/PluginDescriptor.h"

#include "Core/FileHelper.h"
#include "Json/JsonReader.h"
#include "Json/JsonValue.h"

#include <algorithm>
#include <format>
#include <utility>

namespace
{
	constexpr std::string_view FormatName = "WhiteWolfPlugin";

	/** The keys of a descriptor, in the order they are written, of which the build adds the last. */
	constexpr std::string_view KnownKeys[] = {
		"Format", "Version", "Name", "PluginVersion", "Description", "Dependencies", "Classes"};

	/** What the names of the engine's own libraries begin with, in small letters. */
	constexpr std::string_view EngineLibraryPrefix = "whitewolf";

	/** Returns whether a character is an ASCII letter. */
	bool IsLetter(char Character)
	{
		return (Character >= 'a' && Character <= 'z') || (Character >= 'A' && Character <= 'Z');
	}

	/** Returns whether a character is an ASCII letter or digit. */
	bool IsLetterOrDigit(char Character)
	{
		return IsLetter(Character) || (Character >= '0' && Character <= '9');
	}

	/** Returns why a plugin cannot be called this, or nothing if it can. */
	std::optional<std::string> FindNameProblem(std::string_view Name)
	{
		if (Name.empty() || !IsLetter(Name.front()) || !std::ranges::all_of(Name, IsLetterOrDigit))
		{
			return std::string("a name is made of ASCII letters and digits, and begins with a letter");
		}
		// The plugin's library would be one of the engine's own, whose classes would then be taken for the plugin's
		// and hidden with it; in any capitals, because Windows does not tell file names apart by them (D-116).
		std::string SmallLetters(Name);
		for (char& Character : SmallLetters)
		{
			if (Character >= 'A' && Character <= 'Z')
			{
				Character = static_cast<char>(Character - 'A' + 'a');
			}
		}
		if (SmallLetters.starts_with(EngineLibraryPrefix))
		{
			return std::string("it begins with WhiteWolf, as the names of the engine's own libraries do");
		}
		// The name is that of the plugin's library and descriptor, and Windows keeps no file under the name of a
		// device (D-098).
		if (const std::optional<std::string> Device = FFileHelper::FindWindowsDeviceName(Name))
		{
			return std::format("it is the device {} to Windows, which keeps no file under it", *Device);
		}
		return std::nullopt;
	}

	/**
	 * Returns whether a class can be called this. It need not begin with W, which only the header tool asks for: the
	 * registry takes any name.
	 */
	bool CanBeClassName(std::string_view Name)
	{
		const auto IsNameCharacter = [](char Character)
		{
			return IsLetterOrDigit(Character) || Character == '_';
		};
		const bool bBeginsWithDigit = !Name.empty() && IsLetterOrDigit(Name.front()) && !IsLetter(Name.front());
		return !Name.empty() && !bBeginsWithDigit && std::ranges::all_of(Name, IsNameCharacter);
	}

	/**
	 * Finds a member of the descriptor that must be there.
	 *
	 * @return The member, or null with OutError set if the descriptor does not have it.
	 */
	const FJsonValue* FindRequiredMember(const FJsonValue& Json, std::string_view Key, std::string& OutError)
	{
		const FJsonValue* const Member = Json.FindMember(Key);
		if (Member == nullptr)
		{
			OutError = std::format("the descriptor has no \"{}\"", Key);
		}
		return Member;
	}

	/** Returns the sentence that refuses a member of the wrong type. */
	std::string DescribeWrongType(std::string_view Key, std::string_view Expected, const FJsonValue& Value)
	{
		return std::format("\"{}\" must be {}, not {}", Key, Expected, Value.GetTypeDescription());
	}

	/** Reads the members of a descriptor after its format and version have been checked. */
	std::optional<FPluginDescriptor> ReadMembers(
		const FJsonValue& Json, std::string& OutError, std::vector<std::string>& OutWarnings)
	{
		FPluginDescriptor Descriptor;

		const FJsonValue* const NameValue = FindRequiredMember(Json, "Name", OutError);
		if (NameValue == nullptr)
		{
			return std::nullopt;
		}
		if (!NameValue->IsString())
		{
			OutError = DescribeWrongType("Name", "a string", *NameValue);
			return std::nullopt;
		}
		if (const std::optional<std::string> Problem = FindNameProblem(NameValue->GetString()))
		{
			OutError = std::format("\"{}\" cannot be the name of a plugin: {}", NameValue->GetString(), *Problem);
			return std::nullopt;
		}
		Descriptor.Name = NameValue->GetString();

		const FJsonValue* const VersionValue = FindRequiredMember(Json, "PluginVersion", OutError);
		if (VersionValue == nullptr)
		{
			return std::nullopt;
		}
		if (!VersionValue->IsString())
		{
			OutError = DescribeWrongType("PluginVersion", "a string", *VersionValue);
			return std::nullopt;
		}
		const std::optional<FVersion> Version = FVersion::Parse(VersionValue->GetString());
		if (!Version.has_value())
		{
			OutError = std::format(
				"\"PluginVersion\" must be a version such as \"1.0.0\", not \"{}\"", VersionValue->GetString());
			return std::nullopt;
		}
		Descriptor.Version = *Version;

		if (const FJsonValue* const DescriptionValue = Json.FindMember("Description"))
		{
			if (!DescriptionValue->IsString())
			{
				OutError = DescribeWrongType("Description", "a string", *DescriptionValue);
				return std::nullopt;
			}
			Descriptor.Description = DescriptionValue->GetString();
		}

		const FJsonValue* const DependenciesValue = FindRequiredMember(Json, "Dependencies", OutError);
		if (DependenciesValue == nullptr)
		{
			return std::nullopt;
		}
		if (!DependenciesValue->IsArray())
		{
			OutError = DescribeWrongType("Dependencies", "an array", *DependenciesValue);
			return std::nullopt;
		}
		for (const FJsonValue& Element : DependenciesValue->GetElements())
		{
			if (!Element.IsString())
			{
				OutError = std::format(
					"each of \"Dependencies\" must be the name of a plugin, not {}", Element.GetTypeDescription());
				return std::nullopt;
			}
			const std::string& Dependency = Element.GetString();
			if (const std::optional<std::string> Problem = FindNameProblem(Dependency))
			{
				OutError =
					std::format("the dependency \"{}\" cannot be the name of a plugin: {}", Dependency, *Problem);
				return std::nullopt;
			}
			if (Dependency == Descriptor.Name)
			{
				OutError = std::format("the plugin {} depends on itself", Descriptor.Name);
				return std::nullopt;
			}
			if (std::ranges::find(Descriptor.Dependencies, Dependency) != Descriptor.Dependencies.end())
			{
				OutError = std::format("the plugin {} names its dependency {} twice", Descriptor.Name, Dependency);
				return std::nullopt;
			}
			Descriptor.Dependencies.push_back(Dependency);
		}

		if (const FJsonValue* const ClassesValue = Json.FindMember("Classes"))
		{
			if (!ClassesValue->IsArray())
			{
				OutError = DescribeWrongType("Classes", "an array", *ClassesValue);
				return std::nullopt;
			}
			for (const FJsonValue& Element : ClassesValue->GetElements())
			{
				if (!Element.IsString())
				{
					OutError = std::format(
						"each of \"Classes\" must be the name of a class, not {}", Element.GetTypeDescription());
					return std::nullopt;
				}
				const std::string& Class = Element.GetString();
				if (!CanBeClassName(Class))
				{
					OutError =
						std::format("\"{}\" cannot be the name of a class: a name is made of ASCII letters, digits "
									"and underscores, and does not begin with a digit",
							Class);
					return std::nullopt;
				}
				if (std::ranges::find(Descriptor.Classes, Class) != Descriptor.Classes.end())
				{
					OutError = std::format("the plugin {} names its class {} twice", Descriptor.Name, Class);
					return std::nullopt;
				}
				Descriptor.Classes.push_back(Class);
			}
		}

		// The descriptor is read. What follows only warns of what it holds besides.
		for (const FJsonValue::FMember& Member : Json.GetMembers())
		{
			if (std::ranges::find(KnownKeys, Member.first) == std::ranges::end(KnownKeys))
			{
				OutWarnings.push_back(
					std::format("the descriptor has the unknown key \"{}\", which was ignored", Member.first));
			}
		}
		return Descriptor;
	}
}

bool FPluginDescriptor::IsValidName(std::string_view Candidate)
{
	return !FindNameProblem(Candidate).has_value();
}

std::optional<FPluginDescriptor> FPluginDescriptor::Parse(
	std::string_view Text, std::string& OutError, std::vector<std::string>& OutWarnings)
{
	FJsonValue Json;
	std::string ParseError;
	if (!FJsonReader::Parse(Text, Json, ParseError))
	{
		OutError = std::format("the descriptor is not valid JSON: {}", ParseError);
		return std::nullopt;
	}
	if (!Json.IsObject())
	{
		OutError = std::format("a plugin's descriptor must be a JSON object, not {}", Json.GetTypeDescription());
		return std::nullopt;
	}

	const FJsonValue* const FormatValue = Json.FindMember("Format");
	if (FormatValue == nullptr || !FormatValue->IsString() || FormatValue->GetString() != FormatName)
	{
		OutError = std::format("this is not a plugin's descriptor: \"Format\" must be \"{}\"", FormatName);
		return std::nullopt;
	}

	const FJsonValue* const VersionValue = Json.FindMember("Version");
	if (VersionValue == nullptr || !VersionValue->IsInteger() || VersionValue->GetInteger() < 1)
	{
		OutError = "\"Version\" must be a positive whole number";
		return std::nullopt;
	}
	if (VersionValue->GetInteger() > FormatVersion)
	{
		OutError = std::format("the descriptor is of format version {}, but this build reads only up to version {}",
			VersionValue->GetInteger(),
			FormatVersion);
		return std::nullopt;
	}

	// Warnings are given only for a descriptor that is read, as a refused one is reported by its error alone.
	std::vector<std::string> Warnings;
	std::optional<FPluginDescriptor> Descriptor = ReadMembers(Json, OutError, Warnings);
	if (Descriptor.has_value())
	{
		OutWarnings.insert(OutWarnings.end(), Warnings.begin(), Warnings.end());
	}
	return Descriptor;
}

std::optional<FPluginDescriptor> FPluginDescriptor::LoadFromFile(
	const std::filesystem::path& Path, std::string& OutError, std::vector<std::string>& OutWarnings)
{
	std::string Text;
	if (!FFileHelper::LoadFileToString(Path, Text, OutError))
	{
		return std::nullopt;
	}

	std::string ParseError;
	std::vector<std::string> Warnings;
	std::optional<FPluginDescriptor> Descriptor = Parse(Text, ParseError, Warnings);
	if (!Descriptor.has_value())
	{
		OutError = std::format("{}: {}", FFileHelper::PathToUtf8(Path), ParseError);
		return std::nullopt;
	}

	// One file is one plugin, which the file's name says before it is read; also where Windows does not tell
	// capitals apart.
	if (FFileHelper::PathToUtf8(Path.stem()) != Descriptor->Name)
	{
		OutError = std::format("{}: the descriptor of the plugin {} must be called {}{}",
			FFileHelper::PathToUtf8(Path),
			Descriptor->Name,
			Descriptor->Name,
			FileExtension);
		return std::nullopt;
	}
	OutWarnings.insert(OutWarnings.end(), Warnings.begin(), Warnings.end());
	return Descriptor;
}
