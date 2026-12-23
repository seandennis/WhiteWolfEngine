#pragma once

#include "CoreMinimal.h"

#include "Object/ClassObjectCount.h"

#include <vector>

/** What FGameModule::LetGo found of a module that would have kept it loaded, and has let go of. */
struct FGameModuleRemains
{
	/** For each class of the module, in the order of FGameModule::GetClasses, the objects that were destroyed. */
	std::vector<FClassObjectCount> Objects;

	/** The sinks that the module's code had added to the log, which were removed. */
	int32 SinkCount = 0;

	/**
	 * Whether a handler of fatal errors that the module's code had set was in force, which the default one replaced.
	 */
	bool bHadFatalErrorHandler = false;
};
