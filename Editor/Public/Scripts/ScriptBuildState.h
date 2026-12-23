#pragma once

#include "CoreMinimal.h"

/** How far a build of a project's scripts has got (FScriptBuild). The last three are how one ends. */
enum class EScriptBuildState : uint8
{
	/** CMake configures the build. A build that is configured already does not have this. */
	Configuring,

	/** The compiler runs. */
	Building,

	/** The module is built and has its stamp. */
	Succeeded,

	/** A program failed or could not be started. */
	Failed,

	/** The build was ended because it took longer than it may. */
	TimedOut,
};
