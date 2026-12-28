#pragma once

#include "CoreMinimal.h"

#include "Scripts/BuildDiagnostic.h"
#include "Scripts/ScriptBuildState.h"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

class FProject;

/**
 * One build of a project's scripts into its game module, which runs in the background (D-139): CMake configures it,
 * where that is needed, and then builds it (FScriptBuildCommands), each a program of its own.
 *
 * Nothing in here waits for them: Update asks whether the program that runs has ended, and starts the next. A build
 * that is destroyed while it runs ends its program, with everything that that has started. What it built is loaded by
 * the editor (FEditor::LoadGameModule).
 *
 * A build has CMake configure only where it has to: where there is no cache of CMake's, where the last configure did
 * not succeed, and where GameModule.json or what the configure is given has changed since, as after the engine was
 * built with another compiler or the project was moved. Build/GameModule.stamp, beside CMake's cache, says what the
 * last one that succeeded was given. What CMake remembers is removed before such a configure: CMake refuses a cache of
 * another generator or another directory, and given another compiler than a cache names, it begins the cache anew
 * without the other values that it was given. What CMake remembers is removed before every such configure, also where
 * only a value of GameModule.json has changed that CMake is not given, as the version of the compiler. A script that is
 * added or taken away is noticed by CMake itself, in the build.
 */
class FScriptBuild
{
public:
	/** How long a build may take, in seconds, before it is ended. */
	static constexpr double TimeLimitSeconds = 1800.0;

	/**
	 * Begins a build. Where it is refused, no program was started and no directory made, unless the system refuses to
	 * make a file or a directory or to start the program.
	 *
	 * @param DescriptionFile The file that says what to build with (FScriptBuildDescription).
	 * @param LongestSeconds How long the build may take before it is ended, which Update looks at.
	 * @param OutError Set to the reason if there is nothing to build, as the project's Source directory has no .h and
	 *		  no .cpp file, if DescriptionFile cannot be read, or if the CMake, the engine's sources, the compiler or
	 *		  the Visual Studio that it names are not there; and where the system refuses, to its reason.
	 * @return The build, or null.
	 */
	EDITOR_API static std::unique_ptr<FScriptBuild> Start(const std::filesystem::path& DescriptionFile,
		const FProject& Project,
		double LongestSeconds,
		std::string& OutError);

	/** Ends the program that runs, with everything that it started. */
	EDITOR_API ~FScriptBuild();

	FScriptBuild(const FScriptBuild&) = delete;
	FScriptBuild& operator=(const FScriptBuild&) = delete;

	/**
	 * Looks how far the build has got: once the program that runs has ended, starts the next or notes how the build
	 * ended, and ends one that has run for too long. Waits for nothing. Does nothing once the build has ended.
	 */
	EDITOR_API void Update();

	EDITOR_API EScriptBuildState GetState() const;

	/** Returns whether the build has not ended yet. */
	EDITOR_API bool IsRunning() const;

	/**
	 * Returns the errors and warnings of the programs that have ended or were ended, the configure's before the
	 * build's. A build that failed or was ended has an error at least.
	 */
	EDITOR_API const std::vector<FBuildDiagnostic>& GetDiagnostics() const;

	/** Returns what the program that ended last has written, as UTF-8, or nothing while the first runs. */
	EDITOR_API const std::string& GetLog() const;

	/** Returns the directory that the module is built into, as FGameModule::Load takes it. */
	EDITOR_API const std::filesystem::path& GetBuiltDirectory() const;

	/** What a build is made of; Start makes it. */
	struct FImplementation;

	/** Takes a build that has begun. Use Start. */
	explicit FScriptBuild(std::unique_ptr<FImplementation> InImplementation);

private:
	std::unique_ptr<FImplementation> Implementation;
};
