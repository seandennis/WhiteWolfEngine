#pragma once

#include "CoreMinimal.h"

#include "Object/ObjectMacros.h"
#include "TestPluginStillBackend.h"

/**
 * The physics backend of the plugin TestPluginDependent, which is built only with the tests: a second plugin with a
 * backend, for the tests of what the engine does while several are active (FPhysicsBackends::FindActive, D-122). It
 * makes the scenes of the backend of TestPluginBase, which it derives from.
 */
WCLASS()
class TESTPLUGINDEPENDENT_API WTestPluginDependentBackend : public WTestPluginStillBackend
{
	WW_DECLARE_CLASS(WTestPluginDependentBackend, WTestPluginStillBackend)
};
