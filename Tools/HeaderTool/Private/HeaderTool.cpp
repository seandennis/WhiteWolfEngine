#include "HeaderTool.h"

#include "CodeGenerator.h"
#include "HeaderParser.h"
#include "InterfaceHash.h"
#include "ReflectedHeader.h"
#include "ToolFiles.h"

#include <cstddef>
#include <filesystem>
#include <format>
#include <map>
#include <ostream>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
	constexpr int32 ExitSuccess = 0;
	constexpr int32 ExitHeaderError = 1;
	constexpr int32 ExitUsageError = 2;

	/** The files the tool reads. */
	constexpr std::string_view HeaderExtensions[] = {".h"};

	constexpr std::string_view Usage =
		"usage: WhiteWolfHeaderTool --output <file> [--classes <file>] --root <dir> [--root <dir>...]\n"
		"       WhiteWolfHeaderTool --interface-hash <file> --root <dir> [--root <dir>...]";

	/** What the tool is asked to do. A file that is not to be written has no path. */
	struct FArguments
	{
		std::filesystem::path OutputFile;
		std::filesystem::path ClassesFile;
		std::filesystem::path InterfaceHashFile;
		std::vector<std::filesystem::path> Roots;
	};

	bool ParseArguments(std::span<const std::string> Arguments, FArguments& OutArguments, std::ostream& ErrorStream)
	{
		for (std::size_t Index = 0; Index < Arguments.size(); ++Index)
		{
			const std::string& Option = Arguments[Index];
			const bool bIsKnownOption =
				Option == "--output" || Option == "--classes" || Option == "--interface-hash" || Option == "--root";
			if (!bIsKnownOption)
			{
				ErrorStream << std::format("error: unknown argument '{}'\n{}\n", Option, Usage);
				return false;
			}
			if (Index + 1 == Arguments.size())
			{
				ErrorStream << std::format("error: {} needs a value\n{}\n", Option, Usage);
				return false;
			}

			++Index;
			if (Option == "--output")
			{
				OutArguments.OutputFile = Arguments[Index];
			}
			else if (Option == "--classes")
			{
				OutArguments.ClassesFile = Arguments[Index];
			}
			else if (Option == "--interface-hash")
			{
				OutArguments.InterfaceHashFile = Arguments[Index];
			}
			else
			{
				OutArguments.Roots.emplace_back(Arguments[Index]);
			}
		}

		const bool bWritesModule = !OutArguments.OutputFile.empty() || !OutArguments.ClassesFile.empty();
		if (bWritesModule && !OutArguments.InterfaceHashFile.empty())
		{
			ErrorStream << std::format("error: --interface-hash is given without --output and --classes\n{}\n", Usage);
			return false;
		}
		const bool bHasOutput = !OutArguments.OutputFile.empty() || !OutArguments.InterfaceHashFile.empty();
		if (!bHasOutput || OutArguments.Roots.empty())
		{
			ErrorStream << std::format(
				"error: --output or --interface-hash, and at least one --root, are required\n{}\n", Usage);
			return false;
		}

		return true;
	}

	/** Writes a file that the build uses, and reports a file that cannot be written. */
	bool WriteOutputFile(const std::filesystem::path& Path, std::string_view Text, std::ostream& ErrorStream)
	{
		if (!FToolFiles::WriteTextFileIfChanged(Path, Text))
		{
			ErrorStream << std::format("error: cannot write '{}'\n", FToolFiles::ToUtf8(Path));
			return false;
		}
		return true;
	}

	/**
	 * Returns the names of the reflected classes as JSON, in the order in which the generated code registers them. A
	 * name is letters, digits and underscores, which stand in JSON for themselves.
	 */
	std::string MakeClassesText(const std::vector<FReflectedHeader>& Headers)
	{
		std::string Names;
		for (const FReflectedHeader& Header : Headers)
		{
			for (const FReflectedClass& Class : Header.Classes)
			{
				Names += std::format("{}\"{}\"", Names.empty() ? "" : ", ", Class.Name);
			}
		}
		return std::format("{{\"Classes\": [{}]}}\n", Names);
	}

	int32 WriteInterfaceHash(const FArguments& Options, std::ostream& ErrorStream)
	{
		std::string Hash;
		std::string HashError;
		if (!FInterfaceHash::Compute(Options.Roots, Hash, HashError))
		{
			ErrorStream << std::format("error: {}\n", HashError);
			return ExitUsageError;
		}
		return WriteOutputFile(Options.InterfaceHashFile, Hash, ErrorStream) ? ExitSuccess : ExitUsageError;
	}
}

int32 FHeaderTool::Run(std::span<const std::string> Arguments, std::ostream& ErrorStream)
{
	FArguments Options;
	if (!ParseArguments(Arguments, Options, ErrorStream))
	{
		return ExitUsageError;
	}
	if (!Options.InterfaceHashFile.empty())
	{
		return WriteInterfaceHash(Options, ErrorStream);
	}

	std::vector<FReflectedHeader> Headers;
	// Where each class was declared, to report a name that is used twice.
	std::map<std::string, std::string> ClassLocations;
	bool bHasHeaderErrors = false;

	for (const std::filesystem::path& Root : Options.Roots)
	{
		std::vector<std::filesystem::path> HeaderPaths;
		std::string FindError;
		if (!FToolFiles::FindFiles(Root, HeaderExtensions, HeaderPaths, FindError))
		{
			ErrorStream << std::format("error: {}\n", FindError);
			return ExitUsageError;
		}

		for (const std::filesystem::path& HeaderPath : HeaderPaths)
		{
			std::string Source;
			if (!FToolFiles::ReadTextFile(HeaderPath, Source))
			{
				ErrorStream << std::format("error: cannot read '{}'\n", FToolFiles::ToUtf8(HeaderPath));
				return ExitUsageError;
			}

			FReflectedHeader Header;
			std::vector<FParseError> Errors;
			if (!FHeaderParser::Parse(Source, Header.Classes, Errors))
			{
				for (const FParseError& Error : Errors)
				{
					ErrorStream << std::format(
						"{}({}): error: {}\n", FToolFiles::ToUtf8(HeaderPath), Error.Line, Error.Message);
				}
				bHasHeaderErrors = true;
				continue;
			}

			for (const FReflectedClass& Class : Header.Classes)
			{
				const std::string Location = std::format("{}({})", FToolFiles::ToUtf8(HeaderPath), Class.Line);
				const auto [Existing, bIsNew] = ClassLocations.emplace(Class.Name, Location);
				if (!bIsNew)
				{
					ErrorStream << std::format("{}: error: class {} is already declared at {}; class names must be "
											   "unique\n",
						Location,
						Class.Name,
						Existing->second);
					bHasHeaderErrors = true;
				}
			}

			Header.IncludePath = FToolFiles::ToUtf8(HeaderPath.lexically_relative(Root));
			Headers.push_back(std::move(Header));
		}
	}

	if (bHasHeaderErrors)
	{
		return ExitHeaderError;
	}

	if (!WriteOutputFile(Options.OutputFile, FCodeGenerator::Generate(Headers), ErrorStream))
	{
		return ExitUsageError;
	}
	const bool bWritesClasses = !Options.ClassesFile.empty();
	if (bWritesClasses && !WriteOutputFile(Options.ClassesFile, MakeClassesText(Headers), ErrorStream))
	{
		return ExitUsageError;
	}

	return ExitSuccess;
}
