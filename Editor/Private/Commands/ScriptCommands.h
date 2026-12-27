#pragma once

#include "CoreMinimal.h"

class FCommandRegistry;

/**
 * The commands for the C++ scripts of the project, the files of its Source directory: Script.Create, Script.Write,
 * Script.Read, Script.Delete and Script.List, and for their build, Script.Build, which begins one and waits for it, and
 * Script.GetStatus; and those for what a script can use of the engine, which need no project:
 * Script.ListApi and Script.ReadEngineHeader (D-140).
 */
class FScriptCommands
{
public:
	/** Adds the commands to a registry. */
	static void Register(FCommandRegistry& Registry);
};
