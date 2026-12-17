#pragma once

#include "CoreMinimal.h"

#include "Object/ObjectMacros.h"

#include <memory>

class IPhysicsScene;

/** The log category of physics: what a game's rigid bodies, their colliders and physics plugins report. */
extern ENGINE_API FLogCategory LogPhysics;

/**
 * Where the physics of games comes from (D-122): a physics plugin derives a class from this one, which makes the
 * plugin's scenes. The engine finds it by reflection, as the backend of the first active plugin that has one
 * (FPhysicsBackends::FindActive), and makes an object of it for each game.
 */
WCLASS()
class ENGINE_API WPhysicsBackend : public WObject
{
	WW_DECLARE_CLASS(WPhysicsBackend, WObject)

public:
	/** Makes a physics scene without bodies, for one game. Never null. */
	virtual std::unique_ptr<IPhysicsScene> CreateScene() const = 0;
};
