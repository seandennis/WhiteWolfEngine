#include "Platform/NativeLibrary.h"

#include "Core/FileHelper.h"
#include "Logging/LogMessage.h"
#include "Platform/NativeLibraryHandle.h"
#include "Plugins/PluginManager.h"
#include "TestSupport/ScopedLogCapture.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "TestSupport/ScopedWorkingDirectory.h"
#include "TestSupport/TestFolderLinks.h"

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <type_traits>
#include <utility>

#if defined(_WIN32)
#include <windows.h>

#include <vector>
#endif

namespace
{
	/** A byte of the test executable, whose address is in the executable's file. */
	constinit const char ExecutableMarker = 0;

	/** Returns the file of the running test executable, as the system names it, asked without FNativeLibrary. */
	std::filesystem::path GetExecutablePath()
	{
#if defined(_WIN32)
		std::vector<wchar_t> Buffer(32768);
		const DWORD Length = GetModuleFileNameW(nullptr, Buffer.data(), static_cast<DWORD>(Buffer.size()));
		REQUIRE(Length > 0);
		REQUIRE(Length < Buffer.size());
		return std::filesystem::path(std::wstring(Buffer.data(), Length));
#else
		return std::filesystem::read_symlink("/proc/self/exe");
#endif
	}

	/** Returns whether a path that was found names the same file as another. */
	bool IsSameFile(const std::optional<std::filesystem::path>& Found, const std::filesystem::path& Expected)
	{
		std::error_code Error;
		return Found.has_value() && std::filesystem::equivalent(*Found, Expected, Error) && !Error;
	}

	/** Returns the file in a directory of a library with this name, named as the system names libraries. */
	std::filesystem::path GetTestLibraryFile(const std::filesystem::path& Directory, std::string_view Name)
	{
		return Directory / FFileHelper::PathFromUtf8(FPluginManager::GetLibraryFileName(Name));
	}

	/** Returns the library that the tests load and unload, where the build put it. */
	std::filesystem::path GetUnloadableLibraryFile()
	{
		const std::filesystem::path File = GetTestLibraryFile(
			FNativeLibrary::GetEngineLibraryPath().parent_path() / "TestLibraries", "TestUnloadableLibrary");
		REQUIRE_MESSAGE(std::filesystem::is_regular_file(File), "the test libraries are not built");
		return File;
	}

	/** Returns the texts of the warnings that a capture saw logged to LogPlatform, in order. */
	std::vector<std::string> FindPlatformWarnings(const FScopedLogCapture& Capture)
	{
		std::vector<std::string> Warnings;
		for (const FLogMessage& Message : Capture.GetMessages())
		{
			if (Message.Category == "LogPlatform" && Message.Verbosity == ELogVerbosity::Warning)
			{
				Warnings.push_back(Message.Text);
			}
		}
		return Warnings;
	}

	/**
	 * Removes a file that nothing of this process uses, and returns whether it is gone. Another program may have the
	 * file open for a moment, as a virus scanner does (D-100), so it is tried again for up to a second.
	 */
	bool RemoveUnusedFile(const std::filesystem::path& File)
	{
		const std::chrono::steady_clock::time_point Deadline =
			std::chrono::steady_clock::now() + std::chrono::seconds(1);
		constexpr std::chrono::milliseconds Pause(5);
		while (true)
		{
			std::error_code Error;
			if (std::filesystem::remove(File, Error))
			{
				return true;
			}
			if (std::chrono::steady_clock::now() >= Deadline)
			{
				return false;
			}
			std::this_thread::sleep_for(Pause);
		}
	}
}

TEST_SUITE("FNativeLibrary")
{
	TEST_CASE("The module of an address in the engine is the engine's library, and in the executable the executable")
	{
		const std::filesystem::path Executable = GetExecutablePath();
		// The engine's library is built beside the programs that use it.
		const std::filesystem::path EngineLibrary =
			Executable.parent_path() / FFileHelper::PathFromUtf8(FPluginManager::GetLibraryFileName("WhiteWolfEngine"));

		CHECK(IsSameFile(FNativeLibrary::FindModuleOfAddress(&ExecutableMarker), Executable));
		CHECK(IsSameFile(FNativeLibrary::FindModuleOfAddress(reinterpret_cast<const void*>(&FPluginManager::Activate)),
			EngineLibrary));
		CHECK(IsSameFile(FNativeLibrary::GetEngineLibraryPath(), EngineLibrary));
		CHECK(FNativeLibrary::GetEngineLibraryPath().is_absolute());
		CHECK(FNativeLibrary::IsLoaded(FNativeLibrary::GetEngineLibraryPath()));
	}

	TEST_CASE("An address in no module, of memory on the heap, has no module")
	{
		const std::unique_ptr<int32> Memory = std::make_unique<int32>(0);

		CHECK_FALSE(FNativeLibrary::FindModuleOfAddress(Memory.get()).has_value());
	}

	TEST_CASE("Loading a file that does not exist fails with the system's reason, and a relative path is refused")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path Missing = GetTestLibraryFile(Directory.GetPath(), "Missing");
		std::string Error;

		CHECK_FALSE(FNativeLibrary::Load(Missing, Error));

		// What the system says is the system's: only the beginning of the sentence is the engine's.
		const std::string Beginning = std::format("cannot load the library '{}': ", FFileHelper::PathToUtf8(Missing));
		CHECK(Error.starts_with(Beginning));
		CHECK(Error.size() > Beginning.size());
		CHECK_FALSE(FNativeLibrary::IsLoaded(Missing));

		const std::filesystem::path Relative = FFileHelper::PathFromUtf8(FPluginManager::GetLibraryFileName("Missing"));
		CHECK_FALSE(FNativeLibrary::Load(Relative, Error));
		CHECK(Error ==
			std::format("cannot load the library '{}': a library is loaded from a whole path",
				FFileHelper::PathToUtf8(Relative)));
		CHECK_FALSE(FNativeLibrary::IsLoaded(Relative));
	}

	TEST_CASE("Loading a file that is no library fails with the system's reason, which names the file")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path File = GetTestLibraryFile(Directory.GetPath(), "Text");
		std::string Error;
		REQUIRE_MESSAGE(FFileHelper::SaveStringToFile("This is no library.\n", File, Error), Error);

		CHECK_FALSE(FNativeLibrary::Load(File, Error));

		// The system's reason is in the language of the machine. Windows writes the file of its message as an insert,
		// which the sentence must not show as it is.
		const std::string Beginning = std::format("cannot load the library '{}': ", FFileHelper::PathToUtf8(File));
		REQUIRE(Error.starts_with(Beginning));
		const std::string Reason = Error.substr(Beginning.size());
		CHECK(Reason.find(FFileHelper::PathToUtf8(File.filename())) != std::string::npos);
		CHECK(Reason.find("%1") == std::string::npos);
		CHECK_FALSE(FNativeLibrary::IsLoaded(File));
	}

	TEST_CASE("A library finds what it needs beside itself, also through letters of other languages, and not elsewhere")
	{
		const std::filesystem::path TestLibraries =
			FNativeLibrary::GetEngineLibraryPath().parent_path() / "TestLibraries";
		const std::filesystem::path Dependency = GetTestLibraryFile(TestLibraries, "TestLibraryDependency");
		REQUIRE_MESSAGE(std::filesystem::is_regular_file(Dependency), "the test libraries are not built");
		// This test is the only one that loads the test libraries, and it can be run once in a process.
		REQUIRE_FALSE(FNativeLibrary::IsLoaded(Dependency));
		const FScopedTempDirectory Directory;

		// The library alone, in a directory without the library it needs, which is in the working directory instead:
		// the system must not look for it there, where anybody may have put a file of that name.
		const std::filesystem::path Alone = Directory.GetPath() / "Alone";
		REQUIRE(std::filesystem::create_directory(Alone));
		const std::filesystem::path Copy = GetTestLibraryFile(Alone, "TestLibrary");
		REQUIRE(std::filesystem::copy_file(GetTestLibraryFile(TestLibraries, "TestLibrary"), Copy));
		{
			const FScopedWorkingDirectory WorkingDirectory(TestLibraries);
			std::string Error;

			CHECK_FALSE(FNativeLibrary::Load(Copy, Error));

			CHECK(Error.starts_with(std::format("cannot load the library '{}': ", FFileHelper::PathToUtf8(Copy))));
		}
		CHECK_FALSE(FNativeLibrary::IsLoaded(Copy));
		CHECK_FALSE(FNativeLibrary::IsLoaded(Dependency));

		// The two libraries together, in a directory reached through a link whose name is not in English.
		const std::filesystem::path Link =
			Directory.GetPath() / FFileHelper::PathFromUtf8("Библиотеки 库 Bibliothèques");
		REQUIRE(MakeTestFolderLink(Link, TestLibraries));
		const std::filesystem::path Library = GetTestLibraryFile(Link, "TestLibrary");
		std::string Error;

		REQUIRE_MESSAGE(FNativeLibrary::Load(Library, Error), Error);

		CHECK(FNativeLibrary::IsLoaded(Library));
		CHECK(FNativeLibrary::IsLoaded(GetTestLibraryFile(Link, "TestLibraryDependency")));
		// Loading a library that is loaded loads nothing more.
		CHECK(FNativeLibrary::Load(Library, Error));

		// What Load loaded stays, also where it was loaded once more to be unloaded.
		const FScopedLogCapture Capture;
		std::optional<FNativeLibraryHandle> Handle = FNativeLibrary::LoadUnloadable(Library, Error);
		REQUIRE(Handle.has_value());
		CHECK(FNativeLibrary::Unload(std::move(*Handle), Error));
		CHECK(FNativeLibrary::IsLoaded(Library));
		CHECK(FindPlatformWarnings(Capture).size() == 1);
	}

	TEST_CASE("A library that is loaded to be unloaded is gone after, can be loaded again, and stays where it is held")
	{
		// This test is the only one that loads this file, and it can be run once in a process, as its end leaves the
		// library loaded.
		const std::filesystem::path Library = GetUnloadableLibraryFile();
		REQUIRE_FALSE(FNativeLibrary::IsLoaded(Library));
		const FScopedLogCapture Capture;
		std::string Error;

		for (int32 Round = 0; Round < 2; ++Round)
		{
			std::optional<FNativeLibraryHandle> Handle = FNativeLibrary::LoadUnloadable(Library, Error);
			REQUIRE_MESSAGE(Handle.has_value(), Error);
			CHECK(FNativeLibrary::IsLoaded(Library));
			CHECK_MESSAGE(FNativeLibrary::Unload(std::move(*Handle), Error), Error);
			CHECK_FALSE(FNativeLibrary::IsLoaded(Library));
		}
		CHECK(FindPlatformWarnings(Capture).empty());

		// Loaded twice, it is loaded until it was unloaded twice, and the first time is warned about.
		std::optional<FNativeLibraryHandle> First = FNativeLibrary::LoadUnloadable(Library, Error);
		std::optional<FNativeLibraryHandle> Second = FNativeLibrary::LoadUnloadable(Library, Error);
		REQUIRE(First.has_value());
		REQUIRE(Second.has_value());
		CHECK(FNativeLibrary::Unload(std::move(*First), Error));
		CHECK(FNativeLibrary::IsLoaded(Library));
		const std::vector<std::string> Expected{
			std::format("The library '{}' was unloaded and is still loaded: something else holds it",
				FFileHelper::PathToUtf8(Library))};
		CHECK(FindPlatformWarnings(Capture) == Expected);
		CHECK(FNativeLibrary::Unload(std::move(*Second), Error));
		CHECK_FALSE(FNativeLibrary::IsLoaded(Library));
		CHECK(FindPlatformWarnings(Capture) == Expected);

		// A handle that another is moved into drops its library, which stays loaded. So does one that is destroyed, by
		// which the libraries of Load stay loaded.
		const FScopedTempDirectory Directory;
		const std::filesystem::path Copy = GetTestLibraryFile(Directory.GetPath(), "Copy");
		REQUIRE(std::filesystem::copy_file(Library, Copy));
		First = FNativeLibrary::LoadUnloadable(Library, Error);
		Second = FNativeLibrary::LoadUnloadable(Copy, Error);
		REQUIRE(First.has_value());
		REQUIRE(Second.has_value());
		*First = std::move(*Second);
		CHECK(FNativeLibrary::IsLoaded(Library));
		CHECK(FNativeLibrary::Unload(std::move(*First), Error));
		CHECK_FALSE(FNativeLibrary::IsLoaded(Copy));
		CHECK(FNativeLibrary::IsLoaded(Library));
		CHECK(FindPlatformWarnings(Capture) == Expected);
	}

	TEST_CASE("The handle of a library is moved and not copied, and an empty one unloads nothing: it is a fatal error")
	{
		static_assert(!std::is_copy_constructible_v<FNativeLibraryHandle>);
		static_assert(!std::is_copy_assignable_v<FNativeLibraryHandle>);
		const FScopedTempDirectory Directory;
		const std::filesystem::path FirstCopy = GetTestLibraryFile(Directory.GetPath(), "First");
		const std::filesystem::path SecondCopy = GetTestLibraryFile(Directory.GetPath(), "Second");
		REQUIRE(std::filesystem::copy_file(GetUnloadableLibraryFile(), FirstCopy));
		REQUIRE(std::filesystem::copy_file(GetUnloadableLibraryFile(), SecondCopy));
		const FScopedLogCapture Capture;
		std::string Error;
		std::optional<FNativeLibraryHandle> First = FNativeLibrary::LoadUnloadable(FirstCopy, Error);
		REQUIRE_MESSAGE(First.has_value(), Error);
		std::optional<FNativeLibraryHandle> Second = FNativeLibrary::LoadUnloadable(SecondCopy, Error);
		REQUIRE_MESSAGE(Second.has_value(), Error);

		FNativeLibraryHandle Moved(std::move(*First));
		CHECK_THROWS_AS(FNativeLibrary::Unload(std::move(*First), Error), FFatalErrorException);
		CHECK(FNativeLibrary::IsLoaded(FirstCopy));
		CHECK(FNativeLibrary::Unload(std::move(Moved), Error));
		CHECK_FALSE(FNativeLibrary::IsLoaded(FirstCopy));
		CHECK(FNativeLibrary::IsLoaded(SecondCopy));

		// The handle that was given is empty, and can take over another library.
		CHECK_THROWS_AS(FNativeLibrary::Unload(std::move(Moved), Error), FFatalErrorException);
		Moved = std::move(*Second);
		CHECK_THROWS_AS(FNativeLibrary::Unload(std::move(*Second), Error), FFatalErrorException);
		CHECK(FNativeLibrary::IsLoaded(SecondCopy));

		// It knows the file of the library that it took over, which another handle still holds.
		std::optional<FNativeLibraryHandle> Again = FNativeLibrary::LoadUnloadable(SecondCopy, Error);
		REQUIRE_MESSAGE(Again.has_value(), Error);
		CHECK(FNativeLibrary::Unload(std::move(Moved), Error));
		CHECK(FindPlatformWarnings(Capture) ==
			std::vector<std::string>{
				std::format("The library '{}' was unloaded and is still loaded: something else holds it",
					FFileHelper::PathToUtf8(SecondCopy))});
		CHECK(FNativeLibrary::Unload(std::move(*Again), Error));
		CHECK_FALSE(FNativeLibrary::IsLoaded(SecondCopy));
	}

	TEST_CASE("The file of a library is found by its handle, whole and in one text, whatever path it was loaded by")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path Folder = Directory.GetPath() / "Folder";
		REQUIRE(std::filesystem::create_directory(Folder));
		const std::filesystem::path Copy = GetTestLibraryFile(Folder, "TestUnloadableLibrary");
		REQUIRE(std::filesystem::copy_file(GetUnloadableLibraryFile(), Copy));
		std::string Error;
		std::optional<FNativeLibraryHandle> Handle =
			FNativeLibrary::LoadUnloadable(Folder / ".." / "Folder" / Copy.filename(), Error);
		REQUIRE_MESSAGE(Handle.has_value(), Error);

		const std::optional<std::filesystem::path> File = FNativeLibrary::FindFile(*Handle);

		CHECK(IsSameFile(File, Copy));
		REQUIRE(File.has_value());
		CHECK(File->is_absolute());
		CHECK(FFileHelper::PathToUtf8(*File) == FFileHelper::PathToUtf8(FNativeLibrary::FindFile(*Handle).value()));

		// An empty handle is of no library, which must not be taken for the program.
		FNativeLibraryHandle Moved(std::move(*Handle));
		const FScopedLogCapture Capture;
		CHECK_THROWS_AS(FNativeLibrary::FindFile(*Handle), FFatalErrorException);
		CHECK(IsSameFile(FNativeLibrary::FindFile(Moved), Copy));
		REQUIRE_MESSAGE(FNativeLibrary::Unload(std::move(Moved), Error), Error);
	}

	TEST_CASE("The file of a library that was unloaded can be removed")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path Copy = GetTestLibraryFile(Directory.GetPath(), "TestUnloadableLibrary");
		REQUIRE(std::filesystem::copy_file(GetUnloadableLibraryFile(), Copy));
		std::string Error;
		std::optional<FNativeLibraryHandle> Handle = FNativeLibrary::LoadUnloadable(Copy, Error);
		REQUIRE_MESSAGE(Handle.has_value(), Error);
#if defined(_WIN32)
		// Windows keeps the file of a library that is loaded: that it can be removed says that the library is gone.
		std::error_code RemoveError;
		CHECK_FALSE(std::filesystem::remove(Copy, RemoveError));
		REQUIRE(std::filesystem::exists(Copy));
#endif

		REQUIRE_MESSAGE(FNativeLibrary::Unload(std::move(*Handle), Error), Error);

		CHECK(RemoveUnusedFile(Copy));
	}

	TEST_CASE("A library that cannot be loaded gives no handle, for the reason that Load gives")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path Relative = FFileHelper::PathFromUtf8(FPluginManager::GetLibraryFileName("Missing"));
		for (const std::filesystem::path& Path : {Relative, Directory.GetPath() / Relative})
		{
			std::string Error;
			std::string LoadError;

			CHECK_FALSE(FNativeLibrary::LoadUnloadable(Path, Error).has_value());

			CHECK_FALSE(FNativeLibrary::Load(Path, LoadError));
			CHECK(Error.starts_with(std::format("cannot load the library '{}': ", FFileHelper::PathToUtf8(Path))));
			CHECK(Error == LoadError);
			CHECK_FALSE(FNativeLibrary::IsLoaded(Path));
		}
	}

#if defined(_WIN32)
	// Only Windows can be asked to unload what is not loaded: elsewhere, giving the system the handle of a library
	// that is gone is undefined.
	TEST_CASE("Unloading a library that the system refuses to unload fails with its reason, and leaves the handle")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path Copy = GetTestLibraryFile(Directory.GetPath(), "TestUnloadableLibrary");
		REQUIRE(std::filesystem::copy_file(GetUnloadableLibraryFile(), Copy));
		std::string Error;
		std::optional<FNativeLibraryHandle> Handle = FNativeLibrary::LoadUnloadable(Copy, Error);
		REQUIRE_MESSAGE(Handle.has_value(), Error);
		// Another part of the program lets go of the library more often than it took hold of it.
		const HMODULE Module = GetModuleHandleW(Copy.c_str());
		REQUIRE(Module != nullptr);
		REQUIRE(FreeLibrary(Module) != FALSE);
		REQUIRE_FALSE(FNativeLibrary::IsLoaded(Copy));

		CHECK_FALSE(FNativeLibrary::Unload(std::move(*Handle), Error));

		const std::string Beginning = std::format("cannot unload the library '{}': ", FFileHelper::PathToUtf8(Copy));
		CHECK(Error.starts_with(Beginning));
		CHECK(Error.size() > Beginning.size());
		// The handle is not empty, which would be a fatal error: the system refuses it again.
		CHECK_FALSE(FNativeLibrary::Unload(std::move(*Handle), Error));
	}
#endif
}
