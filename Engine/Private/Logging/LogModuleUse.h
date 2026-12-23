#pragma once

#include "CoreMinimal.h"

#include <filesystem>

/**
 * What the code of one library or program has given the log that is still in it: what has to be out of the log before
 * the library is unloaded, as it would be called afterwards (D-138). Internal to the Engine module.
 *
 * Whose a sink or a handler is follows from the code that called FLog::AddSink or FLog::SetFatalErrorHandler, not from
 * its type: a sink of a type of the engine that a script makes has its functions called through a std::shared_ptr that
 * the script's library made, whose code is that library's.
 */
struct FLogModuleUse
{
	/** How many sinks of the log the code added. */
	int32 SinkCount = 0;

	/** Whether the handler of fatal errors in force is one that the code set. */
	bool bHasFatalErrorHandler = false;

	/**
	 * Returns what a module has in the log.
	 *
	 * @param ModuleFile The module's file, as FNativeLibrary::FindModuleOfAddress names it.
	 */
	static FLogModuleUse Find(const std::filesystem::path& ModuleFile);

	/** Takes what a module has in the log out of it, puts the default handler in the place of its, and returns it. */
	static FLogModuleUse Remove(const std::filesystem::path& ModuleFile);
};
