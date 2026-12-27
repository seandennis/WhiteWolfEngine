#pragma once

#include "CoreMinimal.h"

class FCommandRegistry;

/**
 * The commands for the C++ scripts of the project, the files of its Source directory: Script.Create, Script.Write,
 * Script.Read, Script.Delete and Script.List (D-140).
 */
class FScriptCommands
{
public:
	/** Adds the commands to a registry. */
	static void Register(FCommandRegistry& Registry);
};
