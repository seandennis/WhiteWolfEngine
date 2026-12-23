#include "Scripts/BuildDiagnostics.h"

#include "Core/FileHelper.h"
#include "Core/Utf8.h"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <format>
#include <optional>
#include <set>
#include <string>
#include <system_error>
#include <utility>

namespace
{
	constexpr std::string_view ByteOrderMark = "\xEF\xBB\xBF";
	constexpr std::string_view Blanks = " \t\r";

	/** Where a message is, as the text before its severity says it. */
	struct FLocation
	{
		std::string_view File;
		int32 Line = 0;
		int32 Column = 0;
	};

	bool IsDigit(char Character)
	{
		return Character >= '0' && Character <= '9';
	}

	bool IsLetter(char Character)
	{
		return (Character >= 'a' && Character <= 'z') || (Character >= 'A' && Character <= 'Z');
	}

	std::string_view TrimEnd(std::string_view Text)
	{
		return Text.substr(0, Text.find_last_not_of(Blanks) + 1);
	}

	std::size_t CountLeadingBlanks(std::string_view Text)
	{
		return std::min(Text.find_first_not_of(Blanks), Text.size());
	}

	std::string_view Trim(std::string_view Text)
	{
		return TrimEnd(Text.substr(CountLeadingBlanks(Text)));
	}

	/** Takes a text off the beginning of another. Returns false, and changes nothing, if it is not there. */
	bool TakeBeginning(std::string_view& Text, std::string_view Beginning)
	{
		if (!Text.starts_with(Beginning))
		{
			return false;
		}
		Text.remove_prefix(Beginning.size());
		return true;
	}

	/** Takes a number off the beginning of a text. Returns nothing if there is none, or one that is too large. */
	std::optional<int32> TakeNumber(std::string_view& Text)
	{
		int32 Number = 0;
		const char* const End = Text.data() + Text.size();
		const auto [Rest, ErrorCode] = std::from_chars(Text.data(), End, Number);
		if (Text.empty() || !IsDigit(Text.front()) || ErrorCode != std::errc())
		{
			return std::nullopt;
		}
		Text.remove_prefix(static_cast<std::size_t>(Rest - Text.data()));
		return Number;
	}

	/** Takes a colon and a number off the end of a text. Returns nothing if they are not there. */
	std::optional<int32> TakeLastNumber(std::string_view& Text)
	{
		const std::size_t Colon = Text.rfind(':');
		if (Colon == std::string_view::npos || Colon == 0)
		{
			return std::nullopt;
		}
		std::string_view Digits = Text.substr(Colon + 1);
		const std::optional<int32> Number = TakeNumber(Digits);
		if (!Number.has_value() || !Digits.empty())
		{
			return std::nullopt;
		}
		Text = Text.substr(0, Colon);
		return Number;
	}

	std::vector<std::string_view> SplitLines(std::string_view Text)
	{
		std::vector<std::string_view> Lines;
		std::size_t Begin = 0;
		while (Begin < Text.size())
		{
			const std::size_t End = std::min(Text.find('\n', Begin), Text.size());
			Lines.push_back(TrimEnd(Text.substr(Begin, End - Begin)));
			Begin = End + 1;
		}
		return Lines;
	}

	/** Returns a line without the project that MSBuild names at its end. */
	std::string_view RemoveProjectSuffix(std::string_view Line)
	{
		if (!Line.ends_with(".vcxproj]"))
		{
			return Line;
		}
		// The path of the project may have a bracket after a space in it, as "D:\Games [1]\Door": it begins after the
		// last bracket that a drive follows, or after the last of all where none does.
		std::size_t Bracket = Line.rfind(" [");
		while (Bracket != std::string_view::npos)
		{
			const std::string_view Path = Line.substr(Bracket + 2);
			if (IsLetter(Path.front()) && Path.substr(1, 1) == ":")
			{
				return TrimEnd(Line.substr(0, Bracket));
			}
			Bracket = Bracket == 0 ? std::string_view::npos : Line.rfind(" [", Bracket - 1);
		}
		return TrimEnd(Line.substr(0, Line.rfind(" [")));
	}

	/** Reads "Door.cpp(12)", "Door.cpp(12,5)", "Door.cpp:12", "Door.cpp:12:5", or the name of a file or a program. */
	FLocation ParseLocation(std::string_view Text)
	{
		FLocation Location;
		const std::size_t Parenthesis = Text.rfind('(');
		if (Text.ends_with(')') && Parenthesis != std::string_view::npos)
		{
			std::string_view Numbers = Text.substr(Parenthesis + 1);
			const std::optional<int32> Line = TakeNumber(Numbers);
			// The name of an object file in a library may begin with a digit, as in "Doors.lib(1Door.obj)".
			const bool bIsLineNumber =
				Line.has_value() && (Numbers.front() == ')' || Numbers.front() == ',' || Numbers.front() == '-');
			if (bIsLineNumber)
			{
				Location.File = Text.substr(0, Parenthesis);
				Location.Line = *Line;
				if (TakeBeginning(Numbers, ","))
				{
					Location.Column = TakeNumber(Numbers).value_or(0);
				}
				return Location;
			}
		}

		if (const std::optional<int32> LastNumber = TakeLastNumber(Text))
		{
			const std::optional<int32> NumberBefore = TakeLastNumber(Text);
			Location.File = Text;
			Location.Line = NumberBefore.value_or(*LastNumber);
			Location.Column = NumberBefore.has_value() ? *LastNumber : 0;
			return Location;
		}

		// A program that names itself, as "LINK" and "collect2" do, has no extension, and a file has.
		if (Text.find('.') != std::string_view::npos)
		{
			Location.File = Text;
		}
		return Location;
	}

	/** Returns a path as text with forward slashes, whichever slashes the program that wrote it uses. */
	std::string NormalizePath(std::string_view Text)
	{
		std::string Path(Text);
		std::ranges::replace(Path, '\\', '/');
		std::string Normal = FFileHelper::PathToUtf8(FFileHelper::PathFromUtf8(Path).lexically_normal());
		// What lexically_normal writes has the slashes of the system.
		std::ranges::replace(Normal, '\\', '/');
		return Normal;
	}

	/** Returns the directory of a project as the whole path that programs name its files by, ending in a slash. */
	std::string DescribeProjectDirectory(const std::filesystem::path& ProjectDirectory)
	{
		std::error_code ErrorCode;
		const std::filesystem::path Whole = std::filesystem::absolute(ProjectDirectory, ErrorCode);
		std::string Directory = NormalizePath(FFileHelper::PathToUtf8(ErrorCode ? ProjectDirectory : Whole));
		if (!Directory.ends_with('/'))
		{
			Directory += '/';
		}
		return Directory;
	}

	/** Returns how a diagnostic names a file: from the project's directory if it is inside that. */
	std::string DescribeFile(std::string_view File, const std::string& ProjectDirectory)
	{
		std::string Path = NormalizePath(File);
		const std::string_view Beginning = std::string_view(Path).substr(0, ProjectDirectory.size());
#if defined(_WIN32)
		// A compiler of Windows may write a path in other capitals than its folders have.
		const bool bIsInProject = FFileHelper::IsSameNameIgnoringCase(Beginning, ProjectDirectory);
#else
		const bool bIsInProject = Beginning == ProjectDirectory;
#endif
		if (bIsInProject)
		{
			Path.erase(0, ProjectDirectory.size());
		}
		return Path;
	}

	/**
	 * Takes the severity off the beginning of what follows the location in a line, with the words that some programs
	 * have before it.
	 */
	std::optional<EBuildDiagnosticSeverity> TakeSeverity(std::string_view& Text)
	{
		// MSVC, GCC and Clang say of an error after which they stop that it is fatal, and MSVC of an option.
		for (const std::string_view Word : {"fatal ", "Command line ", "command line "})
		{
			if (TakeBeginning(Text, Word))
			{
				break;
			}
		}
		if (TakeBeginning(Text, "error"))
		{
			return EBuildDiagnosticSeverity::Error;
		}
		if (TakeBeginning(Text, "warning"))
		{
			return EBuildDiagnosticSeverity::Warning;
		}
		return std::nullopt;
	}

	/** Takes " C2065", letters and then digits, off the beginning of a text. Returns nothing if it is not there. */
	std::string_view TakeCode(std::string_view& Text)
	{
		if (!Text.starts_with(' '))
		{
			return {};
		}
		std::size_t LettersEnd = 1;
		while (LettersEnd < Text.size() && IsLetter(Text[LettersEnd]))
		{
			++LettersEnd;
		}
		std::size_t DigitsEnd = LettersEnd;
		while (DigitsEnd < Text.size() && IsDigit(Text[DigitsEnd]))
		{
			++DigitsEnd;
		}
		if (LettersEnd == 1 || DigitsEnd == LettersEnd)
		{
			return {};
		}
		const std::string_view Code = Text.substr(1, DigitsEnd - 1);
		Text.remove_prefix(DigitsEnd);
		return Code;
	}

	/** Takes the option that GCC and Clang name at the end of a warning, " [-Wunused-variable]", off a message. */
	std::string_view TakeOption(std::string_view& Message)
	{
		const std::size_t Bracket = Message.rfind(" [-W");
		if (!Message.ends_with(']') || Bracket == std::string_view::npos)
		{
			return {};
		}
		const std::string_view Option = Message.substr(Bracket + 2, Message.size() - Bracket - 3);
		Message = TrimEnd(Message.substr(0, Bracket));
		return Option;
	}

	/** Reads what follows the location of a message: "error C2065: 'Door': undeclared", "error : no such class". */
	std::optional<FBuildDiagnostic> ParseMessage(std::string_view Text)
	{
		const std::optional<EBuildDiagnosticSeverity> Severity = TakeSeverity(Text);
		if (!Severity.has_value())
		{
			return std::nullopt;
		}
		std::string_view Code = TakeCode(Text);
		Text.remove_prefix(CountLeadingBlanks(Text));
		if (!TakeBeginning(Text, ":"))
		{
			return std::nullopt;
		}
		std::string_view Message = Trim(Text);
		if (Code.empty())
		{
			Code = TakeOption(Message);
		}

		FBuildDiagnostic Diagnostic;
		Diagnostic.Severity = *Severity;
		Diagnostic.Code = Code;
		Diagnostic.Message = Message;
		return Diagnostic;
	}

	/** Returns whether a text is a note that a compiler adds to a message, without its place. */
	bool IsNote(std::string_view Text)
	{
		return TakeBeginning(Text, "note") && Text.substr(CountLeadingBlanks(Text)).starts_with(':');
	}

	/**
	 * Returns whether a line shows source under a message, or the marks below that, as GCC and Clang write them: the
	 * number of the line, which the marks have none of, and a bar.
	 */
	bool IsShownSource(std::string_view Text)
	{
		Text.remove_prefix(std::min(Text.find_first_not_of("0123456789"), Text.size()));
		return Text.substr(CountLeadingBlanks(Text)).starts_with('|');
	}

	/** Reads a message that is one line, of any program but CMake. */
	std::optional<FBuildDiagnostic> ParseLine(std::string_view Line, const std::string& ProjectDirectory)
	{
		const std::string_view Text = Trim(RemoveProjectSuffix(Line));
		// What these lines are about can read as an error, as the text of a string in the source does.
		if (IsNote(Text) || IsShownSource(Text))
		{
			return std::nullopt;
		}
		// A message of a program that says neither a file nor its name, as the header tool's of its arguments.
		if (std::optional<FBuildDiagnostic> Diagnostic = ParseMessage(Text))
		{
			return Diagnostic;
		}

		// The first colon that a severity follows: there is one after a drive and one after each number before it, and
		// the message may have any.
		for (std::size_t Colon = Text.find(':'); Colon != std::string_view::npos; Colon = Text.find(':', Colon + 1))
		{
			std::string_view Rest = Text.substr(Colon + 1);
			Rest.remove_prefix(CountLeadingBlanks(Rest));
			if (std::optional<FBuildDiagnostic> Diagnostic = ParseMessage(Rest))
			{
				const FLocation Location = ParseLocation(TrimEnd(Text.substr(0, Colon)));
				if (!Location.File.empty())
				{
					Diagnostic->File = DescribeFile(Location.File, ProjectDirectory);
				}
				Diagnostic->Line = Location.Line;
				Diagnostic->Column = Location.Column;
				return Diagnostic;
			}
			if (IsNote(Rest))
			{
				return std::nullopt;
			}
		}
		return std::nullopt;
	}

	/**
	 * Reads a message of CMake, whose first line is "CMake Error at CMakeLists.txt:12 (message):" and whose text is in
	 * the lines after it, further to the right, or "CMake Error: " with the text in the same line.
	 *
	 * @param Index The first line of the message, which is moved past it if it is one.
	 */
	std::optional<FBuildDiagnostic> ParseCMakeMessage(
		const std::vector<std::string_view>& Lines, std::size_t& Index, const std::string& ProjectDirectory)
	{
		const std::size_t Indentation = CountLeadingBlanks(Lines[Index]);
		std::string_view Head = Lines[Index].substr(Indentation);
		FBuildDiagnostic Diagnostic;
		if (TakeBeginning(Head, "CMake Warning"))
		{
			Diagnostic.Severity = EBuildDiagnosticSeverity::Warning;
		}
		else if (!TakeBeginning(Head, "CMake Error"))
		{
			return std::nullopt;
		}
		// A warning for whoever develops the project, as one of a policy, says so.
		TakeBeginning(Head, " (dev)");

		if (TakeBeginning(Head, ": "))
		{
			Diagnostic.Message = Trim(Head);
			++Index;
			return Diagnostic;
		}
		if (!Head.ends_with(':') || !(TakeBeginning(Head, " at ") || TakeBeginning(Head, " in ")))
		{
			return std::nullopt;
		}
		Head.remove_suffix(1);
		// The command that failed is in brackets after the line, and a folder may have brackets too.
		const std::size_t Command = Head.rfind(" (");
		if (Head.ends_with(')') && Command != std::string_view::npos)
		{
			Head = Head.substr(0, Command);
		}
		Diagnostic.Line = TakeLastNumber(Head).value_or(0);
		Diagnostic.File = DescribeFile(Head, ProjectDirectory);

		// The text goes on for as long as the lines are further to the right than the first, with empty ones between.
		for (++Index; Index < Lines.size(); ++Index)
		{
			const std::string_view Text = Trim(Lines[Index]);
			if (Text.empty())
			{
				continue;
			}
			if (CountLeadingBlanks(Lines[Index]) <= Indentation)
			{
				break;
			}
			Diagnostic.Message += Diagnostic.Message.empty() ? "" : " ";
			Diagnostic.Message += Text;
		}
		return Diagnostic;
	}
}

std::vector<FBuildDiagnostic> FBuildDiagnostics::Parse(
	std::string_view Text, const std::filesystem::path& ProjectDirectory)
{
	TakeBeginning(Text, ByteOrderMark);
	const std::string ValidText = FUtf8::MakeValid(Text);
	const std::vector<std::string_view> Lines = SplitLines(ValidText);
	const std::string Directory = DescribeProjectDirectory(ProjectDirectory);

	std::vector<FBuildDiagnostic> Diagnostics;
	// A build of many scripts can have many thousands of messages, too many to look through the list for each.
	std::set<FBuildDiagnostic> Seen;
	std::size_t Index = 0;
	while (Index < Lines.size())
	{
		std::optional<FBuildDiagnostic> Diagnostic = ParseCMakeMessage(Lines, Index, Directory);
		if (!Diagnostic.has_value())
		{
			Diagnostic = ParseLine(Lines[Index], Directory);
			++Index;
		}
		if (Diagnostic.has_value() && Seen.insert(*Diagnostic).second)
		{
			Diagnostics.push_back(std::move(*Diagnostic));
		}
	}
	return Diagnostics;
}

FBuildDiagnostic FBuildDiagnostics::MakeFailure(int32 ExitCode, std::string_view Text)
{
	TakeBeginning(Text, ByteOrderMark);
	const std::string ValidText = FUtf8::MakeValid(Text);
	std::vector<std::string_view> Lines = SplitLines(ValidText);
	std::erase(Lines, std::string_view());

	FBuildDiagnostic Diagnostic;
	if (Lines.empty())
	{
		Diagnostic.Message = std::format("the program ended with the exit code {} and wrote nothing", ExitCode);
		return Diagnostic;
	}
	Diagnostic.Message = std::format("the program ended with the exit code {}; the last that it wrote:", ExitCode);
	const std::size_t ShownCount = std::min(Lines.size(), static_cast<std::size_t>(FailureLineCount));
	for (std::size_t Index = Lines.size() - ShownCount; Index < Lines.size(); ++Index)
	{
		Diagnostic.Message += '\n';
		Diagnostic.Message += Lines[Index];
	}
	return Diagnostic;
}

std::vector<FBuildDiagnostic> FBuildDiagnostics::ParseFailure(
	int32 ExitCode, std::string_view Text, const std::filesystem::path& ProjectDirectory)
{
	std::vector<FBuildDiagnostic> Diagnostics = Parse(Text, ProjectDirectory);
	const auto IsError = [](const FBuildDiagnostic& Diagnostic)
	{
		return Diagnostic.Severity == EBuildDiagnosticSeverity::Error;
	};
	if (std::ranges::none_of(Diagnostics, IsError))
	{
		Diagnostics.push_back(MakeFailure(ExitCode, Text));
	}
	return Diagnostics;
}
