#pragma once

#include "CoreMinimal.h"

#include "Logging/Log.h"

#include <filesystem>
#include <memory>
#include <mutex>
#include <vector>

class ILogSink;

/** Everything that the log shares between threads. Internal to the Engine module. */
struct FLogState
{
	/** A sink of the log. */
	struct FRegisteredSink
	{
		std::shared_ptr<ILogSink> Sink;

		/** The file of the library or program whose code added the sink, or nothing if it is not known. */
		std::filesystem::path ModuleFile;
	};

	/** Held by whoever reads or changes the rest. */
	std::mutex Mutex;

	std::vector<FRegisteredSink> Sinks;

	/** The handler in force, which is empty for the default one. */
	FLog::FFatalErrorHandler FatalErrorHandler;

	/** The file of the library or program whose code set the handler in force, or nothing for the default handler. */
	std::filesystem::path FatalErrorHandlerModuleFile;

	/** Returns the state of the log, which is made on first use. */
	static FLogState& Get();
};
