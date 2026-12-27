#pragma once

#include "CoreMinimal.h"

#include "Json/JsonValue.h"
#include "TestSupport/ScopedTempDirectory.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

class FEditor;

/**
 * A project with one script for a test of builds, and a program that stands in for the CMake that builds it:
 * ProcessTestProgram, which does what the test says instead of running a compiler (Engine/TestPrograms). Create it
 * before the editor, so that when the project's directory is removed, the program that the editor runs has ended and
 * the scripts that it loaded from there are unloaded: Windows removes no library that is loaded, and the directory
 * would stay on the disk of whoever runs the tests. A test in which scripts are loaded when a project goes fails.
 */
class FScriptBuildTest
{
public:
	/** The directory of the project: letters of another language and a space, as a person's folder can have. */
	static constexpr std::string_view ProjectName = "Башня one";

	/** Makes the project, with Source/Door.h, and a GameModule.json that names the stand-in as the engine's CMake. */
	FScriptBuildTest();

	~FScriptBuildTest();

	FScriptBuildTest(const FScriptBuildTest&) = delete;
	FScriptBuildTest& operator=(const FScriptBuildTest&) = delete;

	/** Opens the project in an editor, and has the editor build with the stand-in. */
	void OpenIn(FEditor& Editor) const;

	const std::filesystem::path& GetProjectDirectory() const
	{
		return ProjectDirectory;
	}

	/** Returns Intermediate/Scripts of the project, which a build writes into. */
	std::filesystem::path GetScriptsDirectory() const;

	/** Returns the file that says what to build with: the engine's own, but for the CMake. */
	const std::filesystem::path& GetDescriptionFile() const
	{
		return DescriptionFile;
	}

	/** Gives the file that says what to build with another value. */
	void SetDescriptionValue(std::string_view Key, std::string_view Value);

	/** Moves the project's directory to another name, and opens it from there in an editor. */
	void MoveProject(FEditor& Editor);

	/** Tells the stand-in what to do, a step to a line, as "Build Exit 1"; see ProcessTestProgram.cpp. */
	void SetSteps(const std::vector<std::string>& Steps) const;

	/** Returns what the stand-in was run for, one line for each run, as "Configure" and "Build". */
	std::vector<std::string> ReadRuns() const;

	/** Returns a directory outside the project with a test game module as a build would leave it for the project. */
	std::filesystem::path StageModule(std::string_view Name) const;

	/** Waits until the stand-in, told to append to a file, does so. */
	void WaitForAppending() const;

	/** Returns whether the stand-in appends to its file no longer, once it has had time to end. */
	bool HasStoppedAppending() const;

	/** Advances the build of an editor until it has ended, which it has to within a minute. */
	static void UpdateUntilEnded(FEditor& Editor);

	/**
	 * Copies a game module of the engine's tests as a build of a project would leave it: the library, with the time at
	 * which it was written, the program database where there is one, and the stamp with the project's directory of
	 * sources.
	 *
	 * @param Name The module, as "First" (Engine/TestGameModules).
	 * @param BuiltDirectory Where the files go. It is made if it is not there.
	 * @param SourceDirectory What the stamp says that the module was built from.
	 */
	static void StageGameModule(std::string_view Name,
		const std::filesystem::path& BuiltDirectory,
		const std::filesystem::path& SourceDirectory);

private:
	std::uintmax_t GetAppendedSize() const;
	void WriteDescription() const;

	FScopedTempDirectory Directory;
	std::filesystem::path ProjectDirectory;
	std::filesystem::path DescriptionFile;
	FJsonValue Description;
};

/** Puts a text in the place of the library of a module, with a stamp that is true of it. */
void SpoilLibrary(const std::filesystem::path& BuiltDirectory);

/** Returns the directory in which a build of a project leaves its module. */
std::filesystem::path GetLastBuildDirectory(const FScriptBuildTest& Build);

/** Leaves a module of the engine's tests as what was built last from the scripts of a project. */
void LeaveLastBuild(const FScriptBuildTest& Build, std::string_view Name);
