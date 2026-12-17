#pragma once

#include "CoreMinimal.h"

#include "Object/ObjectMacros.h"
#include "Physics/PhysicsBackend.h"

#include <memory>

class IPhysicsScene;

/**
 * The physics backend of the ChronoPhysics plugin, which the engine finds while the plugin is active
 * (FPhysicsBackends::FindActive, D-122): each game that it is given gets a scene of its own on Project Chrono
 * (FChronoPhysicsScene, D-125), in which dynamic bodies fall, collide and come to rest.
 */
WCLASS()
class WChronoPhysicsBackend : public WPhysicsBackend
{
	WW_DECLARE_CLASS(WChronoPhysicsBackend, WPhysicsBackend)

public:
	std::unique_ptr<IPhysicsScene> CreateScene() const override;
};
