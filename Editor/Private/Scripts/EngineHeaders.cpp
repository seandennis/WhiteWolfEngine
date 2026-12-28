#include "Scripts/EngineHeaders.h"

#include "Core/FileHelper.h"
#include "Scripts/ScriptPaths.h"

#include <format>
#include <system_error>

std::optional<std::filesystem::path> FEngineHeaders::Resolve(
	const std::filesystem::path& EngineSourceDirectory, std::string_view Header, std::string& OutError)
{
	if (!FScriptPaths::HasPlainNames(Header))
	{
		OutError =
			std::format("\"{}\" is not a path from the engine's Engine/Public as \"Core/Version.h\" is, of names "
						"with \"/\" between them, none of which is empty, \".\" or \"..\" or has a \"\\\" or a "
						"\":\" in it",
				Header);
		return std::nullopt;
	}
	if (!Header.ends_with(".h"))
	{
		OutError =
			std::format("\"{}\" does not end in \".h\", in small letters, as the headers of the engine do", Header);
		return std::nullopt;
	}

	const std::filesystem::path Public = EngineSourceDirectory / "Engine" / "Public";
	const std::filesystem::path Path = Public / FFileHelper::PathFromUtf8(Header);
	std::error_code Error;
	const std::filesystem::path CanonicalPublic = std::filesystem::weakly_canonical(Public, Error);
	const std::filesystem::path Target = Error ? Path : std::filesystem::weakly_canonical(Path, Error);
	if (Error)
	{
		OutError = std::format("where \"{}\" is cannot be found out: {}", Header, FFileHelper::DescribeError(Error));
		return std::nullopt;
	}
	if (!FScriptPaths::IsBelow(Target, CanonicalPublic))
	{
		OutError = std::format("\"{}\" leads out of the engine's Engine/Public, through a link to '{}'",
			Header,
			FFileHelper::PathToUtf8(Target));
		return std::nullopt;
	}
	if (!std::filesystem::is_regular_file(Path, Error))
	{
		OutError = std::format("the engine has no header \"{}\"", Header);
		return std::nullopt;
	}
	return Path;
}
