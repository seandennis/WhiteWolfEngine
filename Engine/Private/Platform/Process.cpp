#include "Platform/Process.h"

#include "Core/FileHelper.h"
#include "Core/Utf8.h"
#include "Platform/ProcessDescription.h"
#include "Platform/SystemError.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <format>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <windows.h>

#include <map>
#else
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#endif

namespace
{
	/** Returns true if text can be given to a program: it is UTF-8 and has no U+0000, at which the system ends it. */
	bool CanBeGiven(std::string_view Text)
	{
		return FUtf8::IsValid(Text) && Text.find('\0') == std::string_view::npos;
	}

#if defined(_WIN32)
	/**
	 * Returns true if Windows takes a file for a batch file, by its name: in any capitals, and without the dots and
	 * spaces at its end, which Windows takes off a name.
	 */
	bool IsBatchFile(const std::filesystem::path& File)
	{
		std::string Name = FFileHelper::PathToUtf8(File.filename());
		Name.erase(Name.find_last_not_of(". ") + 1);
		constexpr std::size_t ExtensionSize = 4;
		if (Name.size() < ExtensionSize)
		{
			return false;
		}
		const std::string_view Extension = std::string_view(Name).substr(Name.size() - ExtensionSize);
		return FFileHelper::IsSameNameIgnoringCase(Extension, ".bat") ||
			FFileHelper::IsSameNameIgnoringCase(Extension, ".cmd");
	}
#endif

	/**
	 * Checks what a program is to be started with, for everything that can be told without the system's trying.
	 *
	 * @return Why the program cannot be started, as words to put into a sentence, or an empty text.
	 */
	std::string FindProblem(const FProcessDescription& Description)
	{
		std::error_code Error;
		if (!Description.Executable.is_absolute())
		{
			return "a program is started from a whole path";
		}
		if (!std::filesystem::is_regular_file(Description.Executable, Error))
		{
			return "there is no such file";
		}
#if defined(_WIN32)
		// Windows would run it with its command interpreter, which takes a command line apart by rules of its own: an
		// argument could then run a command, where each is promised to arrive as it is.
		if (IsBatchFile(Description.Executable))
		{
			return "a batch file is no program: start the program that runs it, with the file among its arguments";
		}
#endif

		for (std::size_t Index = 0; Index < Description.Arguments.size(); ++Index)
		{
			if (!CanBeGiven(Description.Arguments[Index]))
			{
				return std::format("the argument {} is not UTF-8 or holds U+0000", Index + 1);
			}
		}
		for (const auto& [Name, Value] : Description.EnvironmentVariables)
		{
			if (Name.empty())
			{
				return "a variable of the environment has no name";
			}
			if (!CanBeGiven(Name) || !CanBeGiven(Value))
			{
				return std::format(
					"the variable '{}' of the environment is not UTF-8 or holds U+0000", FUtf8::MakeValidName(Name));
			}
			if (Name.find('=') != std::string::npos)
			{
				return std::format("the name '{}' of a variable of the environment holds '='", Name);
			}
		}

		if (!Description.WorkingDirectory.is_absolute())
		{
			return std::format("the working directory '{}' is not a whole path",
				FFileHelper::PathToUtf8(Description.WorkingDirectory));
		}
		if (!std::filesystem::is_directory(Description.WorkingDirectory, Error))
		{
			return std::format(
				"the working directory '{}' is not there", FFileHelper::PathToUtf8(Description.WorkingDirectory));
		}
		if (!Description.OutputFile.is_absolute())
		{
			return std::format(
				"the output file '{}' is not a whole path", FFileHelper::PathToUtf8(Description.OutputFile));
		}
		std::string NameProblem;
		if (!FFileHelper::IsFreeOfDeviceNames(Description.OutputFile, NameProblem))
		{
			return std::format("the output file '{}' cannot be made: {}",
				FFileHelper::PathToUtf8(Description.OutputFile),
				NameProblem);
		}
		return std::string();
	}

	/** Says that the output file cannot be made, and why the system says so. */
	std::string DescribeOutputProblem(const std::filesystem::path& OutputFile, uint32 Error)
	{
		return std::format("the output file '{}' cannot be made: {}",
			FFileHelper::PathToUtf8(OutputFile),
			FSystemError::Describe(Error, FFileHelper::PathToUtf8(OutputFile.filename())));
	}
}

#if defined(_WIN32)
namespace
{
	/** Closes a handle of the system. */
	struct FHandleCloser
	{
		void operator()(HANDLE Handle) const
		{
			CloseHandle(Handle);
		}
	};

	/** A handle of the system, closed when it goes, or null. */
	using FHandle = std::unique_ptr<void, FHandleCloser>;

	/** Converts text that was checked (CanBeGiven) to what the system takes. */
	std::wstring ToWide(std::string_view Text)
	{
		const std::optional<std::u16string> Converted = FUtf8::ToUtf16(Text);
		WW_CHECKF(Converted.has_value(), "Text for the system was not checked");
		return std::wstring(Converted->begin(), Converted->end());
	}

	/**
	 * Appends an argument to a command line, in quotes where it needs them, as CommandLineToArgvW and the C runtime
	 * take a command line apart. A backslash is itself there, but for those right before a quote: each two of them are
	 * one, and an odd one makes the quote a character of the argument. So those that are before a quote, one in the
	 * argument or the one that ends it, are written twice.
	 */
	void AppendArgument(std::wstring& CommandLine, std::wstring_view Argument)
	{
		CommandLine.push_back(L' ');
		const bool bNeedsQuotes = Argument.empty() || Argument.find_first_of(L" \t\n\v\"") != std::wstring_view::npos;
		if (!bNeedsQuotes)
		{
			CommandLine.append(Argument);
			return;
		}

		CommandLine.push_back(L'"');
		std::size_t BackslashCount = 0;
		for (const wchar_t Character : Argument)
		{
			if (Character == L'\\')
			{
				++BackslashCount;
			}
			else
			{
				if (Character == L'"')
				{
					CommandLine.append(BackslashCount + 1, L'\\');
				}
				BackslashCount = 0;
			}
			CommandLine.push_back(Character);
		}
		CommandLine.append(BackslashCount, L'\\');
		CommandLine.push_back(L'"');
	}

	/** Returns the command line of a program: its own name and its arguments. */
	std::wstring MakeCommandLine(const std::filesystem::path& Executable, const std::vector<std::string>& Arguments)
	{
		// No path has a quote in it, and in the first word of a command line a backslash is always itself.
		std::wstring CommandLine = L"\"" + Executable.native() + L"\"";
		for (const std::string& Argument : Arguments)
		{
			AppendArgument(CommandLine, ToWide(Argument));
		}
		return CommandLine;
	}

	/** Orders the names of variables as the system wants them in an environment, which tells no capitals apart. */
	struct FVariableNameOrder
	{
		bool operator()(const std::wstring& First, const std::wstring& Second) const
		{
			return CompareStringOrdinal(First.c_str(), -1, Second.c_str(), -1, TRUE) == CSTR_LESS_THAN;
		}
	};

	/**
	 * Returns the environment of this process with variables added to it, as CreateProcessW takes one: each variable as
	 * "NAME=value" with a null after it, in the order of the names, and a null after the last.
	 */
	std::wstring MakeEnvironment(const std::vector<std::pair<std::string, std::string>>& AddedVariables)
	{
		std::map<std::wstring, std::wstring, FVariableNameOrder> Variables;
		LPWCH const Block = GetEnvironmentStringsW();
		WW_CHECKF(Block != nullptr, "The environment of the process cannot be read");
		for (const wchar_t* Entry = Block; *Entry != L'\0';)
		{
			const std::wstring_view Text(Entry);
			// Names that begin with "=" are the system's, as the directory of each drive.
			const std::size_t Equals = Text.find(L'=', 1);
			if (Equals != std::wstring_view::npos)
			{
				Variables.insert_or_assign(std::wstring(Text.substr(0, Equals)), std::wstring(Text.substr(Equals + 1)));
			}
			Entry += Text.size() + 1;
		}
		FreeEnvironmentStringsW(Block);

		for (const auto& [Name, Value] : AddedVariables)
		{
			Variables.insert_or_assign(ToWide(Name), ToWide(Value));
		}

		std::wstring Environment;
		for (const auto& [Name, Value] : Variables)
		{
			Environment += Name + L"=" + Value;
			Environment.push_back(L'\0');
		}
		Environment.push_back(L'\0');
		return Environment;
	}

	/** Opens a file that a program is to inherit, or returns null; GetLastError then says why. */
	FHandle OpenInherited(const std::filesystem::path& Path, DWORD Access, DWORD Disposition)
	{
		SECURITY_ATTRIBUTES Attributes{};
		Attributes.nLength = sizeof(Attributes);
		Attributes.bInheritHandle = TRUE;
		const HANDLE Handle = CreateFileW(Path.c_str(),
			Access,
			FILE_SHARE_READ | FILE_SHARE_WRITE,
			&Attributes,
			Disposition,
			FILE_ATTRIBUTE_NORMAL,
			nullptr);
		return FHandle(Handle == INVALID_HANDLE_VALUE ? nullptr : Handle);
	}

	/** Makes a job whose programs the system ends when its last handle is closed, or returns null. */
	FHandle MakeJob()
	{
		FHandle Job(CreateJobObjectW(nullptr, nullptr));
		if (Job == nullptr)
		{
			return nullptr;
		}
		JOBOBJECT_EXTENDED_LIMIT_INFORMATION Limits{};
		Limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
		if (SetInformationJobObject(Job.get(), JobObjectExtendedLimitInformation, &Limits, sizeof(Limits)) == FALSE)
		{
			return nullptr;
		}
		return Job;
	}

	/** The list of the only handles that a program inherits, for the attributes that it is started with. */
	class FInheritedHandles
	{
	public:
		explicit FInheritedHandles(std::vector<HANDLE> InHandles)
			: Handles(std::move(InHandles))
		{
			// The first call says how large the list has to be, and fails for having been given none.
			SIZE_T Size = 0;
			InitializeProcThreadAttributeList(nullptr, 1, 0, &Size);
			Storage.resize(Size);
			const LPPROC_THREAD_ATTRIBUTE_LIST List = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(Storage.data());
			if (InitializeProcThreadAttributeList(List, 1, 0, &Size) == FALSE)
			{
				return;
			}
			Attributes = List;
			bIsComplete = UpdateProcThreadAttribute(Attributes,
							  0,
							  PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
							  Handles.data(),
							  Handles.size() * sizeof(HANDLE),
							  nullptr,
							  nullptr) != FALSE;
		}

		~FInheritedHandles()
		{
			if (Attributes != nullptr)
			{
				DeleteProcThreadAttributeList(Attributes);
			}
		}

		FInheritedHandles(const FInheritedHandles&) = delete;
		FInheritedHandles& operator=(const FInheritedHandles&) = delete;

		/** Returns the attributes, or null if the system could not make them; GetLastError then says why. */
		LPPROC_THREAD_ATTRIBUTE_LIST GetAttributes() const
		{
			return bIsComplete ? Attributes : nullptr;
		}

	private:
		/** The attributes point at the handles, which therefore live as long as they. */
		std::vector<HANDLE> Handles;

		std::vector<std::byte> Storage;
		LPPROC_THREAD_ATTRIBUTE_LIST Attributes = nullptr;
		bool bIsComplete = false;
	};
}

struct FProcess::FSystemProcess
{
	FHandle Program;

	/** The job that the program and everything that it starts are in. */
	FHandle Job;

	/** Starts a program that FindProblem finds no problem with, or returns null and says why, in words. */
	static std::unique_ptr<FSystemProcess> Start(const FProcessDescription& Description, std::string& OutProblem);

	bool HasEnded() const;

	/** Waits until the program has ended, for at most a time, which may be cut short. */
	void WaitForPart(double Seconds) const;

	/** Returns the exit code of the program, which has ended. */
	int32 ReadExitCode() const;

	void EndAll();

	~FSystemProcess();
};

std::unique_ptr<FProcess::FSystemProcess> FProcess::FSystemProcess::Start(
	const FProcessDescription& Description, std::string& OutProblem)
{
	std::filesystem::path Executable = Description.Executable.lexically_normal();
	Executable.make_preferred();
	const auto DescribeLastError = [&Executable]()
	{
		// Asked first, before anything else calls the system.
		const DWORD Error = GetLastError();
		return FSystemError::Describe(Error, FFileHelper::PathToUtf8(Executable.filename()));
	};

	std::unique_ptr<FSystemProcess> Result = std::make_unique<FSystemProcess>();
	Result->Job = MakeJob();
	if (Result->Job == nullptr)
	{
		OutProblem = DescribeLastError();
		return nullptr;
	}
	const FHandle Input = OpenInherited(L"NUL", GENERIC_READ, OPEN_EXISTING);
	if (Input == nullptr)
	{
		OutProblem = DescribeLastError();
		return nullptr;
	}
	const FHandle Output = OpenInherited(Description.OutputFile, GENERIC_WRITE, CREATE_ALWAYS);
	if (Output == nullptr)
	{
		OutProblem = DescribeOutputProblem(Description.OutputFile, GetLastError());
		return nullptr;
	}

	// Without the list the program would inherit every handle of this process that can be inherited.
	const FInheritedHandles InheritedHandles({Input.get(), Output.get()});
	STARTUPINFOEXW StartupInfo{};
	StartupInfo.StartupInfo.cb = sizeof(StartupInfo);
	StartupInfo.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
	StartupInfo.StartupInfo.hStdInput = Input.get();
	StartupInfo.StartupInfo.hStdOutput = Output.get();
	StartupInfo.StartupInfo.hStdError = Output.get();
	StartupInfo.lpAttributeList = InheritedHandles.GetAttributes();
	if (StartupInfo.lpAttributeList == nullptr)
	{
		OutProblem = DescribeLastError();
		return nullptr;
	}

	// The program is put into the job before it runs, so that nothing it starts can be outside the job.
	constexpr DWORD Flags =
		CREATE_SUSPENDED | CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT;
	std::wstring CommandLine = MakeCommandLine(Executable, Description.Arguments);
	std::wstring Environment = MakeEnvironment(Description.EnvironmentVariables);
	PROCESS_INFORMATION Information{};
	if (CreateProcessW(Executable.c_str(),
			CommandLine.data(),
			nullptr,
			nullptr,
			TRUE,
			Flags,
			Environment.data(),
			Description.WorkingDirectory.c_str(),
			&StartupInfo.StartupInfo,
			&Information) == FALSE)
	{
		OutProblem = DescribeLastError();
		return nullptr;
	}
	Result->Program.reset(Information.hProcess);
	const FHandle Thread(Information.hThread);
	if (AssignProcessToJobObject(Result->Job.get(), Information.hProcess) == FALSE ||
		ResumeThread(Information.hThread) == static_cast<DWORD>(-1))
	{
		OutProblem = DescribeLastError();
		// It may be outside the job, and has not run yet.
		TerminateProcess(Information.hProcess, static_cast<UINT>(TerminatedExitCode));
		return nullptr;
	}
	return Result;
}

bool FProcess::FSystemProcess::HasEnded() const
{
	return WaitForSingleObject(Program.get(), 0) == WAIT_OBJECT_0;
}

void FProcess::FSystemProcess::WaitForPart(double Seconds) const
{
	constexpr double LongestSeconds = 3600.0;
	const double Milliseconds = std::ceil(std::min(Seconds, LongestSeconds) * 1000.0);
	WaitForSingleObject(Program.get(), static_cast<DWORD>(Milliseconds));
}

int32 FProcess::FSystemProcess::ReadExitCode() const
{
	DWORD ExitCode = 0;
	const bool bHasRead = GetExitCodeProcess(Program.get(), &ExitCode) != FALSE;
	WW_CHECKF(bHasRead, "The exit code of a program that has ended cannot be read");
	return static_cast<int32>(ExitCode);
}

void FProcess::FSystemProcess::EndAll()
{
	TerminateJobObject(Job.get(), static_cast<UINT>(TerminatedExitCode));
}

FProcess::FSystemProcess::~FSystemProcess()
{
	if (Program == nullptr)
	{
		return;
	}
	// Also where the program has ended, for what it started and left running.
	EndAll();
	WaitForSingleObject(Program.get(), INFINITE);
	// A job can be waited for only by asking it: what is told of its programs' ends can be lost.
	JOBOBJECT_BASIC_ACCOUNTING_INFORMATION Information{};
	while (QueryInformationJobObject(
			   Job.get(), JobObjectBasicAccountingInformation, &Information, sizeof(Information), nullptr) != FALSE &&
		Information.ActiveProcesses > 0)
	{
		Sleep(1);
	}
}
#else
namespace
{
	/** A file of the system, closed when it goes. */
	class FFileDescriptor
	{
	public:
		explicit FFileDescriptor(int InNumber)
			: Number(InNumber)
		{
		}

		~FFileDescriptor()
		{
			if (Number >= 0)
			{
				close(Number);
			}
		}

		FFileDescriptor(const FFileDescriptor&) = delete;
		FFileDescriptor& operator=(const FFileDescriptor&) = delete;

		/** Returns the number of the file, below zero for none. */
		int Get() const
		{
			return Number;
		}

	private:
		int Number;
	};

	/** What the system does in a program that it starts, before the program runs. */
	class FSpawnSettings
	{
	public:
		FSpawnSettings()
		{
			posix_spawn_file_actions_init(&Actions);
			posix_spawnattr_init(&Attributes);
		}

		~FSpawnSettings()
		{
			posix_spawnattr_destroy(&Attributes);
			posix_spawn_file_actions_destroy(&Actions);
		}

		FSpawnSettings(const FSpawnSettings&) = delete;
		FSpawnSettings& operator=(const FSpawnSettings&) = delete;

		/**
		 * Sets everything that a program is started with. Returns 0, or the error of the system.
		 *
		 * @param Output The file that the program's output goes to.
		 */
		int Set(const std::filesystem::path& WorkingDirectory, int Output)
		{
			// The output first: its number may be one that the program's own files are about to take.
			int Error = posix_spawn_file_actions_adddup2(&Actions, Output, STDOUT_FILENO);
			Error = Error != 0 ? Error : posix_spawn_file_actions_adddup2(&Actions, Output, STDERR_FILENO);
			Error =
				Error != 0 ? Error : posix_spawn_file_actions_addopen(&Actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
			// Nothing else that this process holds open: a file is inherited unless whoever opened it said otherwise,
			// which the standard library does not.
			Error = Error != 0 ? Error : posix_spawn_file_actions_addclosefrom_np(&Actions, STDERR_FILENO + 1);
			Error = Error != 0 ? Error : posix_spawn_file_actions_addchdir_np(&Actions, WorkingDirectory.c_str());
			// A process group of its own, which has the number of the program.
			Error = Error != 0 ? Error : posix_spawnattr_setpgroup(&Attributes, 0);
			return Error != 0 ? Error : posix_spawnattr_setflags(&Attributes, POSIX_SPAWN_SETPGROUP);
		}

		const posix_spawn_file_actions_t* GetActions() const
		{
			return &Actions;
		}

		const posix_spawnattr_t* GetAttributes() const
		{
			return &Attributes;
		}

	private:
		posix_spawn_file_actions_t Actions;
		posix_spawnattr_t Attributes;
	};

	/** Returns the environment of this process with variables added to it, each as "NAME=value". */
	std::vector<std::string> MakeEnvironment(const std::vector<std::pair<std::string, std::string>>& AddedVariables)
	{
		std::vector<std::string> Variables;
		for (char* const* Entry = environ; Entry != nullptr && *Entry != nullptr; ++Entry)
		{
			Variables.emplace_back(*Entry);
		}
		for (const auto& [Name, Value] : AddedVariables)
		{
			const std::string Beginning = Name + "=";
			std::erase_if(
				Variables, [&Beginning](const std::string& Variable) { return Variable.starts_with(Beginning); });
			Variables.push_back(Beginning + Value);
		}
		return Variables;
	}

	/** Returns the texts as the system takes them: a pointer to each, and a null after the last. */
	std::vector<char*> MakePointers(std::vector<std::string>& Texts)
	{
		std::vector<char*> Pointers;
		Pointers.reserve(Texts.size() + 1);
		for (std::string& Text : Texts)
		{
			Pointers.push_back(Text.data());
		}
		Pointers.push_back(nullptr);
		return Pointers;
	}
}

struct FProcess::FSystemProcess
{
	/** The number of the program, and of the process group that it and what it starts are in. */
	pid_t Id = 0;

	/** True if EndAll found the program running, so that the signal that ended it was this object's. */
	bool bWasEnded = false;

	/** Starts a program that FindProblem finds no problem with, or returns null and says why, in words. */
	static std::unique_ptr<FSystemProcess> Start(const FProcessDescription& Description, std::string& OutProblem);

	bool HasEnded() const;

	/** Waits until the program has ended, for at most a time, which may be cut short. */
	void WaitForPart(double Seconds) const;

	/** Returns the exit code of the program, which has ended. */
	int32 ReadExitCode() const;

	void EndAll();

	~FSystemProcess();

private:
	/**
	 * Asks how the program ended. The program is left with the system as one that has ended and was not asked for
	 * (WNOWAIT), until the destructor asks for it: as long as it is, no other program can be given its number, and a
	 * signal for its process group reaches no other group.
	 *
	 * @return What the system says, with the number 0 while the program runs.
	 */
	siginfo_t AskHowEnded() const;
};

std::unique_ptr<FProcess::FSystemProcess> FProcess::FSystemProcess::Start(
	const FProcessDescription& Description, std::string& OutProblem)
{
	const auto DescribeError = [&Description](int Error)
	{
		return FSystemError::Describe(
			static_cast<uint32>(Error), FFileHelper::PathToUtf8(Description.Executable.filename()));
	};

	const FFileDescriptor Output(open(Description.OutputFile.c_str(),
		O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC,
		S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH));
	if (Output.Get() < 0)
	{
		OutProblem = DescribeOutputProblem(Description.OutputFile, static_cast<uint32>(errno));
		return nullptr;
	}
	FSpawnSettings Settings;
	const int SettingsError = Settings.Set(Description.WorkingDirectory, Output.Get());
	if (SettingsError != 0)
	{
		OutProblem = DescribeError(SettingsError);
		return nullptr;
	}

	std::vector<std::string> Arguments{Description.Executable.native()};
	Arguments.insert(Arguments.end(), Description.Arguments.begin(), Description.Arguments.end());
	std::vector<std::string> Environment = MakeEnvironment(Description.EnvironmentVariables);
	const std::vector<char*> ArgumentPointers = MakePointers(Arguments);
	const std::vector<char*> EnvironmentPointers = MakePointers(Environment);
	std::unique_ptr<FSystemProcess> Result = std::make_unique<FSystemProcess>();
	const int SpawnError = posix_spawn(&Result->Id,
		Description.Executable.c_str(),
		Settings.GetActions(),
		Settings.GetAttributes(),
		ArgumentPointers.data(),
		EnvironmentPointers.data());
	if (SpawnError != 0)
	{
		Result->Id = 0;
		OutProblem = DescribeError(SpawnError);
		return nullptr;
	}
	return Result;
}

siginfo_t FProcess::FSystemProcess::AskHowEnded() const
{
	siginfo_t Information{};
	int Result = -1;
	do
	{
		Result = waitid(P_PID, static_cast<id_t>(Id), &Information, WEXITED | WNOHANG | WNOWAIT);
	}
	while (Result != 0 && errno == EINTR);
	WW_CHECKF(Result == 0, "The system does not know a program that this process started");
	return Information;
}

bool FProcess::FSystemProcess::HasEnded() const
{
	return AskHowEnded().si_pid != 0;
}

void FProcess::FSystemProcess::WaitForPart(double Seconds) const
{
	// The system has no wait for one program that ends after a time, so it is asked again and again.
	constexpr double LongestSeconds = 0.002;
	std::this_thread::sleep_for(std::chrono::duration<double>(std::min(Seconds, LongestSeconds)));
}

int32 FProcess::FSystemProcess::ReadExitCode() const
{
	const siginfo_t Information = AskHowEnded();
	if (Information.si_code == CLD_EXITED)
	{
		return Information.si_status;
	}
	constexpr int32 FirstSignalExitCode = 128;
	const bool bWasTerminated = bWasEnded && Information.si_status == SIGKILL;
	return bWasTerminated ? TerminatedExitCode : FirstSignalExitCode + Information.si_status;
}

void FProcess::FSystemProcess::EndAll()
{
	bWasEnded = bWasEnded || !HasEnded();
	kill(-Id, SIGKILL);
}

FProcess::FSystemProcess::~FSystemProcess()
{
	if (Id == 0)
	{
		return;
	}
	// Also where the program has ended, for what it started and left running.
	EndAll();
	while (waitpid(Id, nullptr, 0) < 0 && errno == EINTR)
	{
	}
}
#endif

std::unique_ptr<FProcess> FProcess::Start(const FProcessDescription& Description, std::string& OutError)
{
	OutError.clear();
	std::string Problem = FindProblem(Description);
	std::unique_ptr<FSystemProcess> Started;
	if (Problem.empty())
	{
		Started = FSystemProcess::Start(Description, Problem);
	}
	if (Started == nullptr)
	{
		OutError =
			std::format("cannot start the program '{}': {}", FFileHelper::PathToUtf8(Description.Executable), Problem);
		return nullptr;
	}
	return std::make_unique<FProcess>(std::move(Started));
}

FProcess::FProcess(std::unique_ptr<FSystemProcess> InSystem)
	: System(std::move(InSystem))
{
}

FProcess::~FProcess() = default;

bool FProcess::IsRunning() const
{
	return !System->HasEnded();
}

std::optional<int32> FProcess::GetExitCode() const
{
	return System->HasEnded() ? std::optional<int32>(System->ReadExitCode()) : std::nullopt;
}

bool FProcess::Wait(double Seconds) const
{
	WW_CHECKF(std::isfinite(Seconds) && Seconds >= 0.0, "A program cannot be waited for {} seconds", Seconds);

	const std::chrono::steady_clock::time_point Began = std::chrono::steady_clock::now();
	while (!System->HasEnded())
	{
		const std::chrono::duration<double> Waited = std::chrono::steady_clock::now() - Began;
		if (Waited.count() >= Seconds)
		{
			return false;
		}
		System->WaitForPart(Seconds - Waited.count());
	}
	return true;
}

void FProcess::Terminate()
{
	System->EndAll();
}
