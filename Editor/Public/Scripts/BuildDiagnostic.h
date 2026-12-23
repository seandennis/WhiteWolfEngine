#pragma once

#include "CoreMinimal.h"

#include "Scripts/BuildDiagnosticSeverity.h"

#include <compare>
#include <string>

/** One error or warning of a build of a project's scripts, as FBuildDiagnostics reads it from the build's log. */
struct FBuildDiagnostic
{
	/**
	 * The file that the message is about, with forward slashes: relative to the project's directory if it is inside
	 * that, as "Source/Door.cpp", and otherwise as the log names it, as an object file without its directory. Empty if
	 * the message names none.
	 */
	std::string File;

	/** The line in the file, counted from 1, or 0 if the message names none. */
	int32 Line = 0;

	/** The column in the line as the program counts it, or 0 if the message names none. */
	int32 Column = 0;

	EBuildDiagnosticSeverity Severity = EBuildDiagnosticSeverity::Error;

	/** What the program calls this kind of message, as "C2065", "LNK2019" or "-Wunused-variable", or empty. */
	std::string Code;

	/** What the program says, without what is kept in the other members. */
	std::string Message;

	bool operator==(const FBuildDiagnostic& Other) const = default;

	/** An order that means nothing but that two are the same, for a set of them. */
	std::strong_ordering operator<=>(const FBuildDiagnostic& Other) const = default;
};
