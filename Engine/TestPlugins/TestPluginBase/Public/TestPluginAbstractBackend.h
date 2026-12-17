#pragma once

#include "CoreMinimal.h"

#include "Object/ObjectMacros.h"
#include "Physics/PhysicsBackend.h"

/**
 * An abstract physics backend of the plugin TestPluginBase, which is built only with the tests: a class of an active
 * plugin that derives from WPhysicsBackend and whose name comes before that of every other backend of the tests, so
 * that FPhysicsBackends::FindActive is seen to pass over a class that cannot be made (D-122). It makes no scene.
 */
WCLASS()
class TESTPLUGINBASE_API WTestPluginAbstractBackend : public WPhysicsBackend
{
	WW_DECLARE_CLASS(WTestPluginAbstractBackend, WPhysicsBackend)
};
