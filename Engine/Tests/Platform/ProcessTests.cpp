#include "Platform/Process.h"

#include "Core/FileHelper.h"
#include "Platform/NativeLibrary.h"
#include "Platform/ProcessDescription.h"
#include "TestSupport/ScopedLogCapture.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "TestSupport/ScopedWorkingDirectory.h"

#include <doctest/doctest.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace
{
	/** Longer than any program here takes: a test that waits so long for one has failed. */
	constexpr double LongSeconds = 60.0;

	/** The arguments with which the program sleeps for longer than a test waits, but not without an end. */
	const std::vector<std::string> SleepLong{"Sleep", "90000"};

	/** How often a program that was started by the program appends to its file: for a minute and a half. */
	constexpr const char* AppendCount = "1800";

	/** Returns the program of the tests (Engine/TestPrograms). */
	std::filesystem::path GetTestProgram()
	{
#if defined(_WIN32)
		constexpr const char* FileName = "ProcessTestProgram.exe";
#else
		constexpr const char* FileName = "ProcessTestProgram";
#endif
		return FNativeLibrary::GetEngineLibraryPath().parent_path() / "TestPrograms" / FileName;
	}

	/** A directory for the files of one test, and programs that begin in it. */
	class FProcessTest
	{
	public:
		/** Returns what starts the program of the tests with arguments. */
		FProcessDescription Describe(std::vector<std::string> Arguments) const
		{
			FProcessDescription Description;
			Description.Executable = GetTestProgram();
			Description.Arguments = std::move(Arguments);
			Description.WorkingDirectory = Directory.GetPath();
			Description.OutputFile = GetOutputFile();
			return Description;
		}

		/** Starts a program, which has to start. */
		static std::unique_ptr<FProcess> Start(const FProcessDescription& Description)
		{
			std::string Error = "not emptied";
			std::unique_ptr<FProcess> Process = FProcess::Start(Description, Error);
			INFO(Error);
			REQUIRE(Process != nullptr);
			CHECK(Error == "");
			return Process;
		}

		/** Runs a program, which has to end with the exit code 0, and returns what it wrote. */
		std::string Run(const FProcessDescription& Description) const
		{
			const std::unique_ptr<FProcess> Process = Start(Description);
			REQUIRE(Process->Wait(LongSeconds));
			CHECK(Process->GetExitCode() == 0);
			return ReadOutput();
		}

		/** Returns what is in the output file, or nothing if it is not there. */
		std::string ReadOutput() const
		{
			std::string Text;
			std::string Error;
			FFileHelper::LoadFileToString(GetOutputFile(), Text, Error);
			return Text;
		}

		/** Checks that a program is not started, for a reason, and that its output file is not made. */
		void CheckRefused(const FProcessDescription& Description, std::string_view Reason) const
		{
			std::string Error;
			CHECK(FProcess::Start(Description, Error) == nullptr);
			CHECK(Error ==
				"cannot start the program '" + FFileHelper::PathToUtf8(Description.Executable) +
					"': " + std::string(Reason));
			CHECK_FALSE(std::filesystem::exists(GetOutputFile()));
		}

		std::filesystem::path GetOutputFile() const
		{
			return Directory.GetPath() / "Output.txt";
		}

		/** The file that a program which was started by the program appends to. */
		std::filesystem::path GetAppendedFile() const
		{
			return Directory.GetPath() / "Appended.txt";
		}

		/** Returns the arguments with which the program starts another, which appends to a file, and then sleeps. */
		std::vector<std::string> StartsAnother(std::string Milliseconds) const
		{
			return {"StartAppend", FFileHelper::PathToUtf8(GetAppendedFile()), AppendCount, std::move(Milliseconds)};
		}

		/** Returns the size of the file that is appended to, 0 where it is not there. */
		std::uintmax_t GetAppendedSize() const
		{
			std::error_code Error;
			const std::uintmax_t Size = std::filesystem::file_size(GetAppendedFile(), Error);
			return Error ? 0 : Size;
		}

		/** Waits until the file that is appended to is larger than a size, and returns whether it is. */
		bool WaitForGrowth(std::uintmax_t Size) const
		{
			return WaitUntil([this, Size]() { return GetAppendedSize() > Size; });
		}

		/** Returns whether nothing is appended any more, once what was ended a moment ago has had time to end. */
		bool HasStoppedGrowing() const
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(500));
			const std::uintmax_t Size = GetAppendedSize();
			std::this_thread::sleep_for(std::chrono::seconds(1));
			return GetAppendedSize() == Size;
		}

		/** Waits until something is so, for as long as a test waits at most, and returns whether it is. */
		template <typename PredicateType>
		static bool WaitUntil(PredicateType Predicate)
		{
			const std::chrono::steady_clock::time_point Deadline = std::chrono::steady_clock::now() +
				std::chrono::duration_cast<std::chrono::steady_clock::duration>(
					std::chrono::duration<double>(LongSeconds));
			while (!Predicate())
			{
				if (std::chrono::steady_clock::now() >= Deadline)
				{
					return false;
				}
				std::this_thread::sleep_for(std::chrono::milliseconds(5));
			}
			return true;
		}

		const std::filesystem::path& GetDirectory() const
		{
			return Directory.GetPath();
		}

	private:
		FScopedTempDirectory Directory;
	};
}

TEST_SUITE("FProcess")
{
	TEST_CASE("Every argument arrives as it was given")
	{
		const FProcessTest Test;
		const std::vector<std::string> Texts{"plain",
			"two words",
			"a\ttab",
			"a \"quoted\" word",
			"\"",
			"back\\slash",
			"before a quote \\\" one",
			"before a quote \\\\\" two",
			"ends in one \\",
			"ends in two \\\\",
			"C:\\No\\Spaces\\",
			"",
			"%PATH% $HOME * ?",
			"--Option=a b",
			"Caf\xC3\xA9 \xD0\x9C\xD0\xB8\xD1\x80 \xE5\x8B\x87 \xF0\x9F\x90\xBA",
			"last"};
		std::vector<std::string> Arguments{"Arguments"};
		std::string Expected;
		for (const std::string& Text : Texts)
		{
			Arguments.push_back(Text);
			Expected += Text + "\n";
		}

		CHECK(Test.Run(Test.Describe(Arguments)) == Expected);
	}

	TEST_CASE("A program begins in its working directory, and its paths may have letters of any language")
	{
		const FProcessTest Test;
		const std::filesystem::path Folder =
			Test.GetDirectory() / FFileHelper::PathFromUtf8("A folder \xE5\x8B\x87 \xC3\xA9");
		REQUIRE(std::filesystem::create_directory(Folder));
		const std::filesystem::path Program = Folder / GetTestProgram().filename();
		REQUIRE(std::filesystem::copy_file(GetTestProgram(), Program));
		// Another than the program's own, in which it could begin by mistake.
		const std::filesystem::path WorkingFolder = Folder / FFileHelper::PathFromUtf8("Begins \xD0\x96");
		REQUIRE(std::filesystem::create_directory(WorkingFolder));

		FProcessDescription Description = Test.Describe({"WorkingDirectory"});
		Description.Executable = Program;
		Description.WorkingDirectory = WorkingFolder;
		Description.OutputFile = Folder / FFileHelper::PathFromUtf8("Output \xE5\x8B\x87.txt");
		const std::unique_ptr<FProcess> Process = FProcessTest::Start(Description);
		REQUIRE(Process->Wait(LongSeconds));
		std::string Output;
		std::string Error;
		REQUIRE(FFileHelper::LoadFileToString(Description.OutputFile, Output, Error));
		REQUIRE(Output.ends_with("\n"));
		Output.pop_back();
		CHECK(std::filesystem::equivalent(FFileHelper::PathFromUtf8(Output), WorkingFolder));
	}

	TEST_CASE("A program gets the variables that are added, beside those of this process")
	{
		const FProcessTest Test;
		FProcessDescription Description = Test.Describe({"Variable", "WW_PROCESS_TEST"});
		CHECK(Test.Run(Description) == "none\n");

		Description.EnvironmentVariables = {
			{"WW_PROCESS_TEST", "first"}, {"WW_PROCESS_OTHER", "other"}, {"WW_PROCESS_TEST", "a=b \xE5\x8B\x87"}};
		CHECK(Test.Run(Description) == "a=b \xE5\x8B\x87\n");

		// PATH is there on every system.
		Description.Arguments = {"Variable", "PATH"};
		const std::string Inherited = Test.Run(Description);
		CHECK(Inherited != "none\n");
		CHECK(Inherited != "\n");
		Description.EnvironmentVariables = {{"PATH", "replaced"}};
		CHECK(Test.Run(Description) == "replaced\n");
	}

#if defined(_WIN32)
	TEST_CASE("Windows tells no capitals apart in the names of the variables that are added")
	{
		const FProcessTest Test;
		FProcessDescription Description = Test.Describe({"Variable", "PATH"});
		Description.EnvironmentVariables = {{"pAtH", "replaced"}};
		CHECK(Test.Run(Description) == "replaced\n");
	}
#endif

	TEST_CASE("The output and the errors go to one file in their order, in place of what was in it")
	{
		const FProcessTest Test;
		std::string Error;
		REQUIRE(FFileHelper::SaveStringToFile(std::string(1000, 'x'), Test.GetOutputFile(), Error));
		CHECK(Test.Run(Test.Describe({"Outputs"})) == "first\nsecond\nthird\n");
	}

	TEST_CASE("The output can be read while the program runs")
	{
		const FProcessTest Test;
		const std::unique_ptr<FProcess> Process = FProcessTest::Start(Test.Describe(SleepLong));
		CHECK(FProcessTest::WaitUntil([&Test]() { return Test.ReadOutput() == "asleep\n"; }));
		CHECK(Process->IsRunning());
	}

	TEST_CASE("The standard input is there and empty")
	{
		const FProcessTest Test;
		CHECK(Test.Run(Test.Describe({"Input"})) == "empty\n");
	}

	TEST_CASE("A program gets none of the files that this process holds open")
	{
		const FProcessTest Test;
		const std::filesystem::path File = std::filesystem::canonical(Test.GetDirectory()) / "Held.txt";
		std::ofstream Held(File);
		REQUIRE(Held.is_open());
		CHECK(Test.Run(Test.Describe({"HasOpen", FFileHelper::PathToUtf8(File)})) == "closed\n");

		// On Windows a file that a program has open cannot be removed.
		const std::unique_ptr<FProcess> Process = FProcessTest::Start(Test.Describe(SleepLong));
		Held.close();
		std::error_code Error;
		CHECK(std::filesystem::remove(File, Error));
		CHECK(Process->IsRunning());
	}

	TEST_CASE("A program that ends has its own exit code")
	{
		const FProcessTest Test;
		const std::unique_ptr<FProcess> Process = FProcessTest::Start(Test.Describe({"Exit", "3"}));
		REQUIRE(Process->Wait(LongSeconds));
		CHECK_FALSE(Process->IsRunning());
		CHECK(Process->GetExitCode() == 3);

		// One that has ended is not ended again.
		Process->Terminate();
		CHECK(Process->GetExitCode() == 3);
		CHECK(Process->Wait(0.0));
	}

	TEST_CASE("Wait says whether the program has ended in the time that it is given, and can wait again")
	{
		const FProcessTest Test;
		const std::unique_ptr<FProcess> Process = FProcessTest::Start(Test.Describe(SleepLong));
		CHECK_FALSE(Process->Wait(0.0));
		CHECK_FALSE(Process->Wait(0.05));
		CHECK(Process->IsRunning());
		CHECK_FALSE(Process->GetExitCode().has_value());

		Process->Terminate();
		CHECK(Process->Wait(LongSeconds));
		CHECK_FALSE(Process->IsRunning());

		const std::unique_ptr<FProcess> ShortProcess = FProcessTest::Start(Test.Describe({"Sleep", "1"}));
		CHECK(ShortProcess->Wait(LongSeconds));
		CHECK_FALSE(ShortProcess->IsRunning());
		CHECK(ShortProcess->GetExitCode() == 0);
	}

	TEST_CASE("Waiting for a time below zero or for one that is no number is a fatal error")
	{
		const FProcessTest Test;
		const std::unique_ptr<FProcess> Process = FProcessTest::Start(Test.Describe({"Exit", "0"}));
		const FScopedLogCapture LogCapture;
		CHECK_THROWS_AS(Process->Wait(-0.001), FFatalErrorException);
		CHECK_THROWS_AS(Process->Wait(std::numeric_limits<double>::infinity()), FFatalErrorException);
		CHECK_THROWS_AS(Process->Wait(std::numeric_limits<double>::quiet_NaN()), FFatalErrorException);
	}

	TEST_CASE("Terminate ends the program and what it started")
	{
		const FProcessTest Test;
		const std::unique_ptr<FProcess> Process = FProcessTest::Start(Test.Describe(Test.StartsAnother("90000")));
		REQUIRE(Test.WaitForGrowth(0));

		Process->Terminate();
		REQUIRE(Process->Wait(LongSeconds));
		CHECK(Process->GetExitCode() == FProcess::TerminatedExitCode);
		CHECK(Test.HasStoppedGrowing());

		// Once more does nothing.
		Process->Terminate();
		CHECK(Process->GetExitCode() == FProcess::TerminatedExitCode);
	}

	TEST_CASE("The destructor ends the program and what it started")
	{
		const FProcessTest Test;
		std::unique_ptr<FProcess> Process = FProcessTest::Start(Test.Describe(Test.StartsAnother("90000")));
		REQUIRE(Test.WaitForGrowth(0));

		Process.reset();
		CHECK(Test.HasStoppedGrowing());
	}

	TEST_CASE("The destructor waits until the program has ended")
	{
		// On Windows a file that a program has open cannot be removed, and the output file is open until the program
		// has ended, which takes the system a moment. Several times, as a single moment can be missed.
		for (int32 Round = 0; Round < 20; ++Round)
		{
			const FProcessTest Test;
			std::unique_ptr<FProcess> Process = FProcessTest::Start(Test.Describe(SleepLong));
			REQUIRE(FProcessTest::WaitUntil([&Test]() { return Test.ReadOutput() == "asleep\n"; }));

			Process.reset();
			std::error_code Error;
			CHECK(std::filesystem::remove(Test.GetOutputFile(), Error));
		}
	}

	TEST_CASE("What a program started runs on after it, until the destructor ends it")
	{
		const FProcessTest Test;
		std::unique_ptr<FProcess> Process = FProcessTest::Start(Test.Describe(Test.StartsAnother("0")));
		REQUIRE(Process->Wait(LongSeconds));
		CHECK(Process->GetExitCode() == 0);
		REQUIRE(Test.WaitForGrowth(0));
		CHECK(Test.WaitForGrowth(Test.GetAppendedSize()));

		Process.reset();
		CHECK(Test.HasStoppedGrowing());
	}

	TEST_CASE("Terminate ends what a program that has ended left running")
	{
		const FProcessTest Test;
		const std::unique_ptr<FProcess> Process = FProcessTest::Start(Test.Describe(Test.StartsAnother("0")));
		REQUIRE(Process->Wait(LongSeconds));
		REQUIRE(Test.WaitForGrowth(0));

		Process->Terminate();
		CHECK(Test.HasStoppedGrowing());
		CHECK(Process->GetExitCode() == 0);
	}

	TEST_CASE("A program that is not there, or not named by a whole path, is not started")
	{
		const FProcessTest Test;
		FProcessDescription Description = Test.Describe({"Exit", "0"});
		Description.Executable = GetTestProgram().filename();
		Test.CheckRefused(Description, "a program is started from a whole path");
		Description.Executable = std::filesystem::path();
		Test.CheckRefused(Description, "a program is started from a whole path");
		Description.Executable = Test.GetDirectory() / "Missing.exe";
		Test.CheckRefused(Description, "there is no such file");
		Description.Executable = Test.GetDirectory();
		Test.CheckRefused(Description, "there is no such file");
	}

#if defined(_WIN32)
	TEST_CASE("A batch file is not started, however its name is written")
	{
		const FProcessTest Test;
		const std::filesystem::path Started = Test.GetDirectory() / "Started.txt";
		for (const char* const FileName : {"Batch.bat", "Batch.CMD"})
		{
			std::string Error;
			REQUIRE(FFileHelper::SaveStringToFile("@echo started> \"" + FFileHelper::PathToUtf8(Started) + "\"\r\n",
				Test.GetDirectory() / FileName,
				Error));
			for (const char* const Ending : {"", ".", " ", ". ."})
			{
				FProcessDescription Description = Test.Describe({"\"&exit 7"});
				Description.Executable = Test.GetDirectory() / (std::string(FileName) + Ending);
				CAPTURE(Description.Executable);
				Test.CheckRefused(Description,
					"a batch file is no program: start the program that runs it, with the file among its arguments");
			}
		}
		CHECK_FALSE(std::filesystem::exists(Started));
	}
#endif

	TEST_CASE("A file that is no program is not started, for the reason that the system gives")
	{
		const FProcessTest Test;
		FProcessDescription Description = Test.Describe({});
		Description.Executable = Test.GetDirectory() / "NoProgram.exe";
		std::string Error;
		REQUIRE(FFileHelper::SaveStringToFile("This is no program.", Description.Executable, Error));
		std::filesystem::permissions(
			Description.Executable, std::filesystem::perms::owner_exec, std::filesystem::perm_options::add);

		CHECK(FProcess::Start(Description, Error) == nullptr);
		const std::string Beginning =
			"cannot start the program '" + FFileHelper::PathToUtf8(Description.Executable) + "': ";
		CAPTURE(Error);
		CHECK(Error.starts_with(Beginning));
		CHECK(Error.size() > Beginning.size());
		// The name of the file stands where the system's sentence has a place for it.
		CHECK(Error.find("%1") == std::string::npos);
	}

	TEST_CASE("A working directory that is not there, or not a whole path, is refused")
	{
		const FProcessTest Test;
		FProcessDescription Description = Test.Describe({"Exit", "0"});
		Description.WorkingDirectory = "Relative";
		Test.CheckRefused(Description, "the working directory 'Relative' is not a whole path");
		Description.WorkingDirectory = std::filesystem::path();
		Test.CheckRefused(Description, "the working directory '' is not a whole path");
		for (const std::filesystem::path& Path : {Test.GetDirectory() / "Missing", GetTestProgram()})
		{
			Description.WorkingDirectory = Path;
			Test.CheckRefused(
				Description, "the working directory '" + FFileHelper::PathToUtf8(Path) + "' is not there");
		}
	}

	TEST_CASE("An output file that cannot be made is refused")
	{
		const FProcessTest Test;
		FProcessDescription Description = Test.Describe({"Exit", "0"});
		Description.OutputFile = "Output.txt";
		{
			// Where a file that was made by mistake would be the output file that the check looks for.
			const FScopedWorkingDirectory WorkingDirectory(Test.GetDirectory());
			Test.CheckRefused(Description, "the output file 'Output.txt' is not a whole path");
		}

		// In a folder that is not there, which is not made, and in the place of a folder.
		for (const std::filesystem::path& Path : {Test.GetDirectory() / "Missing" / "Output.txt", Test.GetDirectory()})
		{
			Description.OutputFile = Path;
			std::string Error;
			CHECK(FProcess::Start(Description, Error) == nullptr);
			const std::string Beginning = "cannot start the program '" +
				FFileHelper::PathToUtf8(Description.Executable) + "': the output file '" +
				FFileHelper::PathToUtf8(Path) + "' cannot be made: ";
			CAPTURE(Error);
			CHECK(Error.starts_with(Beginning));
			CHECK(Error.size() > Beginning.size());
		}
		CHECK_FALSE(std::filesystem::exists(Test.GetDirectory() / "Missing"));
	}

	TEST_CASE("An output file under a name that Windows takes for a device is refused on every system")
	{
		const FProcessTest Test;
		FProcessDescription Description = Test.Describe({"Exit", "0"});
		Description.OutputFile = Test.GetDirectory() / "aux.log";
		Test.CheckRefused(Description,
			"the output file '" + FFileHelper::PathToUtf8(Description.OutputFile) +
				"' cannot be made: the name \"aux.log\" is the device AUX to Windows, which keeps no file or "
				"folder under it");
		CHECK(std::filesystem::is_empty(Test.GetDirectory()));
	}

	TEST_CASE("An argument that is not UTF-8 or holds U+0000 is refused")
	{
		const FProcessTest Test;
		for (const std::string& Text : {std::string("Caf\xE9"), std::string("a\0b", 3)})
		{
			Test.CheckRefused(
				Test.Describe({"Arguments", Text, "after"}), "the argument 2 is not UTF-8 or holds U+0000");
		}
	}

	TEST_CASE("A variable that no environment can hold is refused")
	{
		const FProcessTest Test;
		FProcessDescription Description = Test.Describe({"Exit", "0"});
		Description.EnvironmentVariables = {{"GOOD", "value"}, {"", "value"}};
		Test.CheckRefused(Description, "a variable of the environment has no name");
		Description.EnvironmentVariables = {{"A=B", "value"}};
		Test.CheckRefused(Description, "the name 'A=B' of a variable of the environment holds '='");
		Description.EnvironmentVariables = {{"=B", "value"}};
		Test.CheckRefused(Description, "the name '=B' of a variable of the environment holds '='");

		const std::vector<std::pair<std::string, std::string>> Unusable{{"NAME", "Caf\xE9"},
			{"NAME", std::string("a\0b", 3)},
			{"NAME\xE9", "value"},
			{std::string("NAME\0", 5), ""}};
		for (const std::pair<std::string, std::string>& Variable : Unusable)
		{
			Description.EnvironmentVariables = {Variable};
			const std::string Shown = Variable.first == "NAME" ? "NAME" : "NAME\xEF\xBF\xBD";
			Test.CheckRefused(
				Description, "the variable '" + Shown + "' of the environment is not UTF-8 or holds U+0000");
		}
	}
}
