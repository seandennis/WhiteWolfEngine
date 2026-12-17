#pragma once

#include "CoreMinimal.h"

#include "Object/ObjectMacros.h"
#include "Scene/Component.h"

/**
 * The ears of a game (D-129): the sounds of its audio sources (WAudioSourceComponent) are heard as from the place of
 * this component's entity, facing as the entity faces, along its -Z axis with +X to its right, so that a sound to the
 * entity's right is heard on the right. The entity's scale changes nothing.
 *
 * A game has one listener: the first in the order of the scene that has begun play, in every frame. Another that has
 * begun play does not listen, and is warned of once in a game that is heard; a game without one plays its sounds
 * silently, and warns once. The camera's entity is where a listener usually goes.
 */
WCLASS()
class ENGINE_API WAudioListenerComponent : public WComponent
{
	WW_DECLARE_CLASS(WAudioListenerComponent, WComponent)
};
