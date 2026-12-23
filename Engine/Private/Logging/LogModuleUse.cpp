#include "Logging/LogModuleUse.h"

#include "Logging/LogState.h"

#include <algorithm>
#include <mutex>
#include <utility>
#include <vector>

FLogModuleUse FLogModuleUse::Find(const std::filesystem::path& ModuleFile)
{
	FLogState& State = FLogState::Get();
	const std::scoped_lock Lock(State.Mutex);

	FLogModuleUse Use;
	Use.SinkCount =
		static_cast<int32>(std::ranges::count(State.Sinks, ModuleFile, &FLogState::FRegisteredSink::ModuleFile));
	Use.bHasFatalErrorHandler = State.FatalErrorHandler && State.FatalErrorHandlerModuleFile == ModuleFile;
	return Use;
}

FLogModuleUse FLogModuleUse::Remove(const std::filesystem::path& ModuleFile)
{
	// What is taken out goes once the log is free again: destroying it runs the module's code, which may log.
	std::vector<FLogState::FRegisteredSink> RemovedSinks;
	FLog::FFatalErrorHandler RemovedHandler;
	FLogModuleUse Use;
	{
		FLogState& State = FLogState::Get();
		const std::scoped_lock Lock(State.Mutex);

		for (FLogState::FRegisteredSink& Registered : State.Sinks)
		{
			if (Registered.ModuleFile == ModuleFile)
			{
				RemovedSinks.push_back(std::move(Registered));
			}
		}
		std::erase_if(
			State.Sinks, [](const FLogState::FRegisteredSink& Registered) { return Registered.Sink == nullptr; });
		Use.SinkCount = static_cast<int32>(RemovedSinks.size());

		if (State.FatalErrorHandler && State.FatalErrorHandlerModuleFile == ModuleFile)
		{
			Use.bHasFatalErrorHandler = true;
			RemovedHandler = std::exchange(State.FatalErrorHandler, nullptr);
			State.FatalErrorHandlerModuleFile.clear();
		}
	}
	return Use;
}
