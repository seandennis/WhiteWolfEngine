#pragma once

#include "CoreMinimal.h"

class WClass;

/**
 * What a game is given from outside the scene that plays it (D-122), which WScene::BeginPlay and FPlaySession take.
 * It is a structure, so that what else a game comes to be given joins it without a change to either.
 *
 * The editor gives the game that it plays the physics backend of the active plugins (FPhysicsBackends::FindActive),
 * and a test gives a game a backend of its own.
 */
struct FPlayServices
{
	/**
	 * The class of the physics backend that moves the rigid bodies of the game (WPhysicsBackend), of which the scene
	 * makes an object for the game, or null for a game without physics, whose rigid bodies do not move. A class that is
	 * not a physics backend, or is abstract, is a fatal error when the game begins.
	 */
	WClass* PhysicsBackend = nullptr;
};
