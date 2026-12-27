#include "Scripts/ScriptFiles.h"

#include "Core/FileHelper.h"
#include "Project/Project.h"

#include <algorithm>
#include <cstddef>
#include <format>
#include <system_error>

namespace
{
	/**
	 * Returns whether the name of a file ends in an ending of ASCII, in any capitals. A name that is the ending and
	 * nothing else does too, as to the build of the scripts.
	 */
	bool HasEndingIgnoringCase(std::string_view Name, std::string_view Ending)
	{
		return Name.size() >= Ending.size() &&
			FFileHelper::IsSameNameIgnoringCase(Name.substr(Name.size() - Ending.size()), Ending);
	}

	/** Returns the names of a path, which are the texts between its slashes. */
	std::vector<std::string_view> SplitPath(std::string_view File)
	{
		std::vector<std::string_view> Names;
		std::size_t Begin = 0;
		for (std::size_t End = File.find('/'); End != std::string_view::npos; End = File.find('/', Begin))
		{
			Names.push_back(File.substr(Begin, End - Begin));
			Begin = End + 1;
		}
		Names.push_back(File.substr(Begin));
		return Names;
	}

	/** Returns whether a name can be a part of a path: one name on every system, and no way up. */
	bool IsPlainName(std::string_view Name)
	{
		// A ":" would begin a drive of Windows, or name a second stream of a file.
		return !Name.empty() && Name != "." && Name != ".." && Name.find_first_of("\\:") == std::string_view::npos;
	}

	/** Returns whether a path is below a directory. Both are canonical, and so spelt alike as far as they agree. */
	bool IsBelow(const std::filesystem::path& Path, const std::filesystem::path& Directory)
	{
		const auto [PathPart, DirectoryPart] =
			std::mismatch(Path.begin(), Path.end(), Directory.begin(), Directory.end());
		return DirectoryPart == Directory.end() && PathPart != Path.end();
	}

	/** Checks that a file is below the Source directory of a project once every link on the way is followed. */
	bool IsInSourceDirectory(
		const FProject& Project, std::string_view File, const std::filesystem::path& Path, std::string& OutError)
	{
		std::error_code Error;
		const std::filesystem::path Source = std::filesystem::weakly_canonical(Project.GetSourceDirectory(), Error);
		const std::filesystem::path Target = Error ? Path : std::filesystem::weakly_canonical(Path, Error);
		if (Error)
		{
			OutError = std::format("where \"{}\" is cannot be found out: {}", File, FFileHelper::DescribeError(Error));
			return false;
		}
		if (!IsBelow(Target, Source))
		{
			OutError = std::format("\"{}\" leads out of the project's {} directory, through a link to '{}'",
				File,
				FProject::SourceDirectoryName,
				FFileHelper::PathToUtf8(Target));
			return false;
		}
		return true;
	}
}

std::vector<std::filesystem::path> FScriptFiles::Find(const FProject& Project)
{
	std::vector<std::filesystem::path> Files;
	std::error_code Error;
	std::filesystem::recursive_directory_iterator Entry(
		Project.GetSourceDirectory(), std::filesystem::directory_options::skip_permission_denied, Error);
	for (; !Error && Entry != std::filesystem::recursive_directory_iterator(); Entry.increment(Error))
	{
		const std::string Name = FFileHelper::PathToUtf8(Entry->path().filename());
		const bool bIsSource = HasEndingIgnoringCase(Name, ".h") || HasEndingIgnoringCase(Name, ".cpp");
		std::error_code FileError;
		if (bIsSource && Entry->is_regular_file(FileError))
		{
			Files.push_back(Entry->path().lexically_relative(Project.GetDirectory()));
		}
	}
	return Files;
}

std::optional<std::filesystem::path> FScriptFiles::Resolve(
	const FProject& Project, std::string_view File, std::string& OutError)
{
	const std::vector<std::string_view> Names = SplitPath(File);
	if (!std::ranges::all_of(Names, IsPlainName))
	{
		OutError = std::format("\"{}\" is not a path from the project's directory as \"Source/Mover.cpp\" is, of names "
							   "with \"/\" between them, none of which is empty, \".\" or \"..\" or has a \"\\\" or a "
							   "\":\" in it",
			File);
		return std::nullopt;
	}
	if (Names.front() != FProject::SourceDirectoryName)
	{
		OutError = std::format("\"{}\" does not begin with \"{}/\", spelt so, where the scripts of a project are",
			File,
			FProject::SourceDirectoryName);
		return std::nullopt;
	}
	if (!File.ends_with(".h") && !File.ends_with(".cpp"))
	{
		OutError = std::format(
			"\"{}\" does not end in \".h\" or \".cpp\", in small letters, as the files of scripts do", File);
		return std::nullopt;
	}
	const std::filesystem::path Path = Project.GetDirectory() / FFileHelper::PathFromUtf8(File);
	std::string DeviceError;
	if (!FFileHelper::IsFreeOfDeviceNames(Path, DeviceError))
	{
		OutError = std::format("\"{}\" cannot be the path of a file: {}", File, DeviceError);
		return std::nullopt;
	}
	if (!IsInSourceDirectory(Project, File, Path, OutError))
	{
		return std::nullopt;
	}

	std::error_code Error;
	for (std::size_t End = File.find('/'); End != std::string_view::npos; End = File.find('/', End + 1))
	{
		const std::string_view Folder = File.substr(0, End);
		const std::filesystem::path FolderPath = Project.GetDirectory() / FFileHelper::PathFromUtf8(Folder);
		if (std::filesystem::exists(FolderPath, Error) && !std::filesystem::is_directory(FolderPath, Error))
		{
			OutError = std::format("the project has a file \"{}\" where a folder would be", Folder);
			return std::nullopt;
		}
	}
	if (std::filesystem::is_directory(Path, Error))
	{
		OutError = std::format("the project has a folder \"{}\" where the file would be", File);
		return std::nullopt;
	}
	return Path;
}
