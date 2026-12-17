#pragma once

#include "CoreMinimal.h"

#include "Object/ObjectGlobals.h"

/**
 * Collects garbage before and after a test of the ChronoPhysics plugin, so that the objects of one test cannot affect
 * another and none is left for the report of leaked objects at the end of the run.
 *
 * It does for the plugin's tests what FScopedObjectTest does for the engine's: that one lives beside reflected classes
 * of EngineTests and cannot be linked into another test executable.
 */
class FScopedChronoPhysicsTest
{
public:
	FScopedChronoPhysicsTest()
	{
		CollectGarbage();
	}

	~FScopedChronoPhysicsTest()
	{
		CollectGarbage();
	}

	FScopedChronoPhysicsTest(const FScopedChronoPhysicsTest&) = delete;
	FScopedChronoPhysicsTest& operator=(const FScopedChronoPhysicsTest&) = delete;
};
