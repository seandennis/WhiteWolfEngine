#pragma once

#include "CoreMinimal.h"

/** How grave a message of a build is. */
enum class EBuildDiagnosticSeverity : uint8
{
	/** The program that wrote it went on. */
	Warning,

	/** What the program was to make was not made. */
	Error,
};
