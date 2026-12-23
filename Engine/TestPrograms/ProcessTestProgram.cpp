#include "Core/CoreTypes.h"

#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <vector>

#if defined(_WIN32)
#include <windows.h>

#include <fcntl.h>
#include <io.h>
#else
#include <cstdlib>
#include <spawn.h>
#include <unistd.h>
#endif

/**
 * A program for the tests of FProcess and of the builds of scripts. Its first argument says what it does, and the
 * others with what:
 *
 *   Arguments <text>...           writes each of the texts on a line of its own
 *   WorkingDirectory              writes the directory that it was started in
 *   Variable <name>               writes the value of a variable of the environment, or "none"
 *   Input                         writes "empty" where its standard input is there and ends at once, or "error"
 *   HasOpen <file>                writes "open" if it was started with a file open, on Linux, or "closed"
 *   Outputs                       writes a line to its standard output, one to its standard error and one more
 *   Exit <code>                   ends with an exit code
 *   Sleep <milliseconds>          writes "asleep" and sleeps
 *   Append <file> <count>         appends a line to a file every 50 milliseconds, as often as it is told
 *   StartAppend <file> <count> <milliseconds>
 *                                 starts itself with Append, writes "started", and sleeps for a time before it ends
 *   -S ... or --build ...         stands in for the CMake that configures or builds the scripts of a project
 *
 * As CMake, it writes "Configure" or "Build" as a line of the file StandInRuns.txt of its working directory. A
 * configure then writes a cache, and fails where one is there already; a build fails where none is. Then it does what
 * the lines of StandInSteps.txt say, those that begin with Configure or with Build, or nothing where there is no such
 * file:
 *
 *   Print <text>                  writes a line to its standard output
 *   Log <text>                    writes a line to the log that MSBuild was told to write, or to its standard output
 *   LogVariable <name>            writes the value of a variable of the environment there, or "none"
 *   Copy <directory>              copies the files of a directory, with the times at which they were written, to where
 *                                 the module is to be built
 *   Append <count>                appends a line to StandInAppended.txt every 50 milliseconds, as often as it is told
 *   Exit <code>, Sleep <milliseconds>  as above, but for the word that Sleep writes
 *
 * It ends with the exit code 0 where nothing else is said, and with 100 where it is told something that it does not
 * know or cannot do. Nothing that it does goes on without an end.
 */
namespace
{
	constexpr int UsageExitCode = 100;

#if defined(_WIN32)
	std::string ToUtf8(std::wstring_view Text)
	{
		if (Text.empty())
		{
			return std::string();
		}
		const int WideSize = static_cast<int>(Text.size());
		const int Size = WideCharToMultiByte(CP_UTF8, 0, Text.data(), WideSize, nullptr, 0, nullptr, nullptr);
		std::string Result(static_cast<std::size_t>(Size), '\0');
		WideCharToMultiByte(CP_UTF8, 0, Text.data(), WideSize, Result.data(), Size, nullptr, nullptr);
		return Result;
	}

	std::wstring ToWide(std::string_view Text)
	{
		const int NarrowSize = static_cast<int>(Text.size());
		const int Size = MultiByteToWideChar(CP_UTF8, 0, Text.data(), NarrowSize, nullptr, 0);
		std::wstring Result(static_cast<std::size_t>(Size), L'\0');
		MultiByteToWideChar(CP_UTF8, 0, Text.data(), NarrowSize, Result.data(), Size);
		return Result;
	}
#endif

	/** Writes a line at once, so that whoever reads the file while the program runs finds it there. */
	void WriteLine(std::string_view Text, std::FILE* Stream = stdout)
	{
		std::fwrite(Text.data(), 1, Text.size(), Stream);
		std::fputc('\n', Stream);
		std::fflush(Stream);
	}

	std::filesystem::path ToPath(std::string_view Text)
	{
#if defined(_WIN32)
		return std::filesystem::path(ToWide(Text));
#else
		return std::filesystem::path(Text);
#endif
	}

	std::string GetWorkingDirectory()
	{
		const std::filesystem::path Path = std::filesystem::current_path();
#if defined(_WIN32)
		return ToUtf8(Path.native());
#else
		return Path.native();
#endif
	}

	std::string GetVariable(const std::string& Name)
	{
#if defined(_WIN32)
		std::vector<wchar_t> Buffer(32768);
		SetLastError(ERROR_SUCCESS);
		const DWORD Length =
			GetEnvironmentVariableW(ToWide(Name).c_str(), Buffer.data(), static_cast<DWORD>(Buffer.size()));
		const bool bIsThere = Length > 0 || GetLastError() == ERROR_SUCCESS;
		return bIsThere ? ToUtf8(std::wstring_view(Buffer.data(), Length)) : "none";
#else
		const char* const Value = std::getenv(Name.c_str());
		return Value != nullptr ? Value : "none";
#endif
	}

	/** Reads the standard input with the system's own function, which tells an end from an error. */
	std::string DescribeInput()
	{
		char Byte = '\0';
#if defined(_WIN32)
		DWORD Count = 0;
		const bool bHasRead = ReadFile(GetStdHandle(STD_INPUT_HANDLE), &Byte, 1, &Count, nullptr) != FALSE;
		return bHasRead && Count == 0 ? "empty" : "error";
#else
		return read(STDIN_FILENO, &Byte, 1) == 0 ? "empty" : "error";
#endif
	}

	/** Returns whether one of the files that this process has open is a file, where the system lists them in /proc. */
	bool HasOpen(const std::filesystem::path& File)
	{
		std::error_code Error;
		const std::filesystem::directory_iterator End;
		for (std::filesystem::directory_iterator Entry("/proc/self/fd", Error); !Error && Entry != End;
			 Entry.increment(Error))
		{
			std::error_code LinkError;
			if (std::filesystem::read_symlink(Entry->path(), LinkError) == File)
			{
				return true;
			}
		}
		return false;
	}

	void Sleep(int32 Milliseconds)
	{
		std::this_thread::sleep_for(std::chrono::milliseconds(Milliseconds));
	}

	void Append(const std::filesystem::path& File, int32 Count)
	{
		for (int32 Index = 0; Index < Count; ++Index)
		{
			std::ofstream(File, std::ios::app | std::ios::binary) << "line\n";
			Sleep(50);
		}
	}

	/** Starts this program again with Append, and lets it be. */
	bool StartAppend(const std::string& File, const std::string& Count)
	{
#if defined(_WIN32)
		std::vector<wchar_t> Program(32768);
		GetModuleFileNameW(nullptr, Program.data(), static_cast<DWORD>(Program.size()));
		std::wstring CommandLine = L"ProcessTestProgram Append \"" + ToWide(File) + L"\" " + ToWide(Count);
		STARTUPINFOW StartupInfo{};
		StartupInfo.cb = sizeof(StartupInfo);
		PROCESS_INFORMATION Information{};
		if (CreateProcessW(Program.data(),
				CommandLine.data(),
				nullptr,
				nullptr,
				FALSE,
				0,
				nullptr,
				nullptr,
				&StartupInfo,
				&Information) == FALSE)
		{
			return false;
		}
		CloseHandle(Information.hThread);
		CloseHandle(Information.hProcess);
		return true;
#else
		std::vector<std::string> Texts{"ProcessTestProgram", "Append", File, Count};
		std::vector<char*> Pointers;
		for (std::string& Text : Texts)
		{
			Pointers.push_back(Text.data());
		}
		Pointers.push_back(nullptr);
		pid_t Id = 0;
		return posix_spawn(&Id, "/proc/self/exe", nullptr, nullptr, Pointers.data(), environ) == 0;
#endif
	}

	/** Reads a whole number, or returns false. */
	bool ReadNumber(std::string_view Text, int32& OutNumber)
	{
		const char* const End = Text.data() + Text.size();
		const std::from_chars_result Result = std::from_chars(Text.data(), End, OutNumber);
		return Result.ec == std::errc() && Result.ptr == End;
	}

	/** Returns the argument that comes after another, or nothing. */
	std::string_view FindArgumentAfter(std::span<const std::string> Arguments, std::string_view Name)
	{
		for (std::size_t Index = 1; Index < Arguments.size(); ++Index)
		{
			if (Arguments[Index - 1] == Name)
			{
				return Arguments[Index];
			}
		}
		return std::string_view();
	}

	/** Returns what an argument that begins with a text goes on with, or nothing. */
	std::string_view FindArgumentWith(std::span<const std::string> Arguments, std::string_view Beginning)
	{
		for (const std::string& Argument : Arguments)
		{
			if (Argument.starts_with(Beginning))
			{
				return std::string_view(Argument).substr(Beginning.size());
			}
		}
		return std::string_view();
	}

	/** Takes the first word off a text, with the blank after it. */
	std::string TakeWord(std::string& Text)
	{
		const std::size_t Blank = Text.find(' ');
		std::string Word = Text.substr(0, Blank);
		Text.erase(0, Blank == std::string::npos ? Blank : Blank + 1);
		return Word;
	}

	/** Writes a line where MSBuild was told to write its log, with its byte order mark, or to the standard output. */
	void WriteLogLine(std::span<const std::string> Arguments, std::string_view Line)
	{
		std::string_view LogFile = FindArgumentWith(Arguments, "-flp:LogFile=");
		LogFile = LogFile.substr(0, LogFile.find(";Encoding="));
		if (LogFile.empty())
		{
			WriteLine(Line);
			return;
		}
		const std::filesystem::path File = ToPath(LogFile);
		const bool bIsNew = !std::filesystem::exists(File);
		std::ofstream(File, std::ios::app | std::ios::binary) << (bIsNew ? "\xEF\xBB\xBF" : "") << Line << '\n';
	}

	/** Copies the files of a directory into another, with the times at which they were written. */
	bool CopyFiles(const std::filesystem::path& From, const std::filesystem::path& To)
	{
		std::error_code Error;
		std::filesystem::create_directories(To, Error);
		std::filesystem::directory_iterator Entry(From, Error);
		for (; !Error && Entry != std::filesystem::directory_iterator(); Entry.increment(Error))
		{
			const std::filesystem::path Copy = To / Entry->path().filename();
			if (!std::filesystem::copy_file(
					Entry->path(), Copy, std::filesystem::copy_options::overwrite_existing, Error))
			{
				return false;
			}
			const std::filesystem::file_time_type WriteTime = Entry->last_write_time(Error);
			std::filesystem::last_write_time(Copy, WriteTime, Error);
			if (Error)
			{
				return false;
			}
		}
		return !Error;
	}

	/**
	 * Does what CMake leaves behind when it configures: a cache, which holds the directory of what is built. Where one
	 * is there already, as whoever starts CMake should have removed it, it does nothing and returns false.
	 */
	bool WriteCache(std::span<const std::string> Arguments, const std::filesystem::path& BuildDirectory)
	{
		if (std::filesystem::exists(BuildDirectory / "CMakeCache.txt") ||
			std::filesystem::exists(BuildDirectory / "CMakeFiles"))
		{
			WriteLine("CMake Error: there is a cache of another configure");
			return false;
		}
		std::filesystem::create_directories(BuildDirectory / "CMakeFiles");
		std::ofstream(BuildDirectory / "CMakeCache.txt", std::ios::binary)
			<< FindArgumentWith(Arguments, "-DWW_GAME_OUTPUT_DIRECTORY=");
		return true;
	}

	/** Stands in for CMake; see the comment at the head of this file. */
	int RunAsCMake(std::span<const std::string> Arguments)
	{
		const bool bIsConfigure = Arguments[0] == "-S";
		const std::string RunName = bIsConfigure ? "Configure" : "Build";
		std::ofstream("StandInRuns.txt", std::ios::app | std::ios::binary) << RunName << '\n';

		const std::filesystem::path BuildDirectory =
			ToPath(FindArgumentAfter(Arguments, bIsConfigure ? "-B" : "--build"));
		if (bIsConfigure && !WriteCache(Arguments, BuildDirectory))
		{
			return UsageExitCode;
		}
		std::string OutputDirectory;
		std::ifstream Cache(BuildDirectory / "CMakeCache.txt", std::ios::binary);
		if (!std::getline(Cache, OutputDirectory))
		{
			WriteLine("CMake Error: there is no cache");
			return UsageExitCode;
		}

		std::ifstream Steps("StandInSteps.txt", std::ios::binary);
		std::string Step;
		while (std::getline(Steps, Step))
		{
			if (TakeWord(Step) != RunName)
			{
				continue;
			}
			const std::string Action = TakeWord(Step);
			int32 Number = 0;
			if (Action == "Print")
			{
				WriteLine(Step);
			}
			else if (Action == "Log")
			{
				WriteLogLine(Arguments, Step);
			}
			else if (Action == "LogVariable")
			{
				WriteLogLine(Arguments, GetVariable(Step));
			}
			else if (Action == "Exit" && ReadNumber(Step, Number))
			{
				return Number;
			}
			else if (Action == "Sleep" && ReadNumber(Step, Number))
			{
				Sleep(Number);
			}
			else if (Action == "Append" && ReadNumber(Step, Number))
			{
				Append("StandInAppended.txt", Number);
			}
			else if (Action != "Copy" ||
				!CopyFiles(ToPath(Step), ToPath(OutputDirectory) / ToPath(FindArgumentAfter(Arguments, "--config"))))
			{
				WriteLine("CMake Error: a step that cannot be done: " + Action);
				return UsageExitCode;
			}
		}
		return 0;
	}

	int Run(std::span<const std::string> Arguments)
	{
		if (Arguments.empty())
		{
			return UsageExitCode;
		}
		const std::string& Action = Arguments[0];
		const std::span<const std::string> Texts = Arguments.subspan(1);
		int32 Number = 0;
		int32 Milliseconds = 0;
		if (Action == "-S" || Action == "--build")
		{
			return RunAsCMake(Arguments);
		}
		if (Action == "Arguments")
		{
			for (const std::string& Text : Texts)
			{
				WriteLine(Text);
			}
			return 0;
		}
		if (Action == "WorkingDirectory" && Texts.empty())
		{
			WriteLine(GetWorkingDirectory());
			return 0;
		}
		if (Action == "Variable" && Texts.size() == 1)
		{
			WriteLine(GetVariable(Texts[0]));
			return 0;
		}
		if (Action == "Input" && Texts.empty())
		{
			WriteLine(DescribeInput());
			return 0;
		}
		if (Action == "HasOpen" && Texts.size() == 1)
		{
			WriteLine(HasOpen(ToPath(Texts[0])) ? "open" : "closed");
			return 0;
		}
		if (Action == "Outputs" && Texts.empty())
		{
			WriteLine("first");
			WriteLine("second", stderr);
			WriteLine("third");
			return 0;
		}
		if (Action == "Exit" && Texts.size() == 1 && ReadNumber(Texts[0], Number))
		{
			return Number;
		}
		if (Action == "Sleep" && Texts.size() == 1 && ReadNumber(Texts[0], Number))
		{
			WriteLine("asleep");
			Sleep(Number);
			return 0;
		}
		if (Action == "Append" && Texts.size() == 2 && ReadNumber(Texts[1], Number))
		{
			Append(ToPath(Texts[0]), Number);
			return 0;
		}
		if (Action == "StartAppend" && Texts.size() == 3 && ReadNumber(Texts[2], Milliseconds) &&
			StartAppend(Texts[0], Texts[1]))
		{
			WriteLine("started");
			Sleep(Milliseconds);
			return 0;
		}
		return UsageExitCode;
	}
}

#if defined(_WIN32)
int wmain(int ArgumentCount, wchar_t* ArgumentValues[])
{
	// Lines end as they are written, on every system.
	_setmode(_fileno(stdout), _O_BINARY);
	_setmode(_fileno(stderr), _O_BINARY);
	std::vector<std::string> Arguments;
	for (int Index = 1; Index < ArgumentCount; ++Index)
	{
		Arguments.push_back(ToUtf8(ArgumentValues[Index]));
	}
	return Run(Arguments);
}
#else
int main(int ArgumentCount, char* ArgumentValues[])
{
	const std::vector<std::string> Arguments(ArgumentValues + 1, ArgumentValues + ArgumentCount);
	return Run(Arguments);
}
#endif
