#include "Platform/NativeLibrary.h"

#include "Core/FileHelper.h"
#include "Plugins/PluginManager.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "TestSupport/ScopedWorkingDirectory.h"
#include "TestSupport/TestFolderLinks.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <system_error>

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
	}
}
