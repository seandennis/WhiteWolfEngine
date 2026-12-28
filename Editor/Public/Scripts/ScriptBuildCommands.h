#pragma once

#include "CoreMinimal.h"

#include "Platform/ProcessDescription.h"

#include <filesystem>
#include <string>
#include <string_view>

class FProject;
struct FScriptBuildDescription;

/**
 * The two programs that build the scripts of a project into its game module, one after the other (D-136): CMake, which
 * configures the engine's CMake project of a game module (CMake/GameModule) for the project, and CMake again, which
 * builds it. This is the only place that knows their arguments. Nothing is started here and no file is looked at.
 *
 * Everything that they write is below the Scripts directory in the project's intermediate directory, which is the
 * working directory of both, and which whoever starts them makes first:
 *
 *     Intermediate/Scripts/
 *       Configure.log       what the configure wrote
 *       Build.log           what the build wrote, in UTF-8
 *       BuildOutput.log     with Visual Studio, the same as MSBuild prints it, in the code page of the console
 *       Build/              the directory of CMake's build
 *       Binaries/<Config>/  the module, with its stamp and its program database
 *
 * Beside the module the editor adds the list of the files that it was built from, once the build has succeeded.
 */
struct FScriptBuildCommands
{
	/** The directory that the configure makes CMake's build in. */
	std::filesystem::path BuildDirectory;

	/** The directory that the built module is in, as FGameModule::Load takes it. */
	std::filesystem::path BuiltDirectory;

	/**
	 * The log of the build, which has every message of the compiler in UTF-8. Where the build ends before MSBuild has
	 * begun, there is no new one, and Build.OutputFile says why.
	 */
	std::filesystem::path BuildLogFile;

	/**
	 * Configures the build. Its last run has to have succeeded before the build, and it has to run again when what it
	 * is given has changed or CMake's cache is gone. Whoever runs it again removes CMakeCache.txt and CMakeFiles from
	 * BuildDirectory first: CMake refuses a cache of another generator or another directory, and given another
	 * compiler than a cache names, it begins the cache anew without the other values that it was given. They are
	 * removed whatever has changed, as FScriptBuild does.
	 */
	FProcessDescription Configure;

	/** Builds the module, in the configuration of the engine, and its stamp: only what is not up to date. */
	FProcessDescription Build;

	/**
	 * Makes the commands for a project.
	 *
	 * @param Description What the engine was built with, which the module is built with too.
	 * @param CompilerServerName With MSVC, what the build's own server of program databases is called: letters, digits
	 *		  and hyphens, at least one, and never the name of another build (MakeCompilerServerName). The compilers of
	 *		  every build of one person write through one such server otherwise, whichever build started it, and would
	 *		  lose it when that build ends, as FProcess ends with a program everything that it started. Another
	 *		  character is a fatal error.
	 */
	EDITOR_API static FScriptBuildCommands Make(
		const FScriptBuildDescription& Description, const FProject& Project, std::string_view CompilerServerName);

	/**
	 * Returns the directory in which a build leaves the module of a project, the BuiltDirectory of the commands that
	 * Make gives, as a whole path, for whoever looks for what was built and builds nothing.
	 */
	EDITOR_API static std::filesystem::path GetBuiltDirectory(
		const FScriptBuildDescription& Description, const FProject& Project);

	/** Returns a name for the server of one build that this process gives no other, and another process hardly. */
	EDITOR_API static std::string MakeCompilerServerName();
};
