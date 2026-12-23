#pragma once

#include "CoreMinimal.h"

#include "Scripts/BuildDiagnostic.h"

#include <filesystem>
#include <string_view>
#include <vector>

/**
 * Reads the errors and warnings of a build of a project's scripts from what its programs wrote (D-136): MSVC and its
 * linker, GCC, Clang, the header tool, MSBuild and CMake.
 */
struct FBuildDiagnostics
{
	/** How many of the last lines of a log MakeFailure shows. */
	static constexpr int32 FailureLineCount = 10;

	/**
	 * Returns the errors and warnings of a log, in the order in which it has them, each once however often it is there.
	 * A line of another kind, as a note to an error or the line of source that a compiler shows under one, is passed
	 * over. The project file that MSBuild writes at the end of a line, " [WhiteWolfGame.vcxproj]", is no part of the
	 * message.
	 *
	 * @param Text The log. A byte order mark at its beginning is passed over, and bytes that are not UTF-8 are mended.
	 * @param ProjectDirectory The directory of the project, which the files inside it are named from.
	 */
	EDITOR_API static std::vector<FBuildDiagnostic> Parse(
		std::string_view Text, const std::filesystem::path& ProjectDirectory);

	/**
	 * Returns an error for a program that failed and whose log has none: its exit code and the last lines of the log
	 * that are not empty, FailureLineCount of them at most, each on a line of its own.
	 */
	EDITOR_API static FBuildDiagnostic MakeFailure(int32 ExitCode, std::string_view Text);

	/**
	 * Returns what Parse does for the log of a program that failed, with the error of MakeFailure after it where it has
	 * no error, so that a failure never goes without one.
	 */
	EDITOR_API static std::vector<FBuildDiagnostic> ParseFailure(
		int32 ExitCode, std::string_view Text, const std::filesystem::path& ProjectDirectory);
};
