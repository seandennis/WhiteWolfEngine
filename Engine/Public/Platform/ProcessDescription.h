#pragma once

#include "CoreMinimal.h"

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

/** What a program is started with (FProcess::Start). Every path is a whole path, and every text is UTF-8. */
struct FProcessDescription
{
	/** The file of the program: a program itself, not a script or a batch file, which another program runs. */
	std::filesystem::path Executable;

	/** What the program is given after its own name. Each arrives as it is here, with its spaces and quotes. */
	std::vector<std::string> Arguments;

	/** The directory that the program begins in. */
	std::filesystem::path WorkingDirectory;

	/**
	 * Names and values of variables that are added to the environment of this process, which the program gets as well.
	 * One that has the name of a variable that is there, or of one that comes before it here, takes its place. Windows
	 * tells no capitals apart in the names.
	 */
	std::vector<std::pair<std::string, std::string>> EnvironmentVariables;

	/**
	 * The file that what the program writes to its standard output and its standard error goes to, in the order in
	 * which it is written. It is made, or made empty, in a directory that is there, and can be read while the program
	 * runs.
	 */
	std::filesystem::path OutputFile;
};
