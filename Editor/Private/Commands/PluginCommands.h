#pragma once

#include "CoreMinimal.h"

class FCommandRegistry;

/**
 * The commands that say which plugins there are and change which of them the project enables: Plugin.List,
 * Plugin.Enable and Plugin.Disable (D-119).
 */
class FPluginCommands
{
public:
	/** Adds the commands to a registry. */
	static void Register(FCommandRegistry& Registry);
};
