#pragma once

#include "CoreMinimal.h"

#include "Object/ObjectMacros.h"
#include "Physics/PhysicsBackend.h"

#include <memory>

class IPhysicsScene;

/**
 * The physics backend of the plugin TestPluginBase that can be made, which is built only with the tests: a backend of a
 * plugin, as the engine finds it (FPhysicsBackends::FindActive, D-122), where no physics plugin is built. Its scenes
 * keep every body where it was put and report no contacts (FTestPluginStillScene).
 */
WCLASS()
class TESTPLUGINBASE_API WTestPluginStillBackend : public WPhysicsBackend
{
	WW_DECLARE_CLASS(WTestPluginStillBackend, WPhysicsBackend)

public:
	std::unique_ptr<IPhysicsScene> CreateScene() const override;
};
