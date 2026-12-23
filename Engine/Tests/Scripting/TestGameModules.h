#pragma once

#include "CoreMinimal.h"

#include "Scripting/GameModule.h"

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

struct FGameModuleStamp;

/** What the tests of game modules share: the modules that are built for them, and copies of those to change. */
class FTestGameModules
{
public:
	/** Returns the directory that the build put a game module of Engine/TestGameModules/ into, as "First". */
	static std::filesystem::path GetBuiltDirectory(std::string_view Name);

	/** Returns the library of a game module in its directory. */
	static std::filesystem::path GetLibraryFile(const std::filesystem::path& Directory);

	/** Returns the stamp of a game module in its directory. */
	static std::filesystem::path GetStampFile(const std::filesystem::path& Directory);

	/**
	 * Copies the library and the stamp of a built module into a directory, which is made, with the time of the
	 * library, so that the copy is a built module like the first, for a test that changes it.
	 */
	static void CopyBuilt(std::string_view Name, const std::filesystem::path& Directory);

	/** Reads the stamp in the directory of a module. */
	static FGameModuleStamp ReadStamp(const std::filesystem::path& Directory);

	/** Writes the stamp in the directory of a module. */
	static void WriteStamp(const FGameModuleStamp& Stamp, const std::filesystem::path& Directory);

	/** Writes the size and the time that the library of a module has into its stamp. */
	static void StampLibrary(const std::filesystem::path& Directory);
};

/**
 * A game module that a test has loaded, which the test's end unloads if the test has not: a test that is given up at a
 * failed REQUIRE must not leave classes for the tests after it.
 */
class FScopedGameModule
{
public:
	/** Loads a module, which has to succeed. */
	FScopedGameModule(const std::filesystem::path& BuiltDirectory, const std::filesystem::path& LoadDirectory);

	/** Lets go of what is left of the module, collects garbage and unloads it if it is loaded, which has to succeed. */
	~FScopedGameModule();

	FScopedGameModule(const FScopedGameModule&) = delete;
	FScopedGameModule& operator=(const FScopedGameModule&) = delete;

	FGameModule& Get() const
	{
		return *Module;
	}

	/** Unloads the module, which has to succeed. */
	void Unload();

	/** Asks the module to unload, which has to be refused, and returns the reason. */
	std::string FindUnloadError() const;

private:
	std::unique_ptr<FGameModule> Module;
};
