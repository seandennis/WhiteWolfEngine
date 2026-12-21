#pragma once

#include "CoreMinimal.h"

class FAudioEngine;
class FInputState;
class WClass;

/**
 * What a game is given from outside the scene that plays it (D-122), which WScene::BeginPlay and FPlaySession take.
 * It is a structure, so that what else a game comes to be given joins it without a change to either.
 *
 * The editor gives the game that it plays the physics backend of the active plugins (FPhysicsBackends::FindActive) and
 * its audio engine (D-129), and a test gives a game a backend and an engine of its own. A game played in an
 * FPlaySession is given the session's own input (FPlaySession::GetInput, D-132).
 */
struct FPlayServices
{
	/**
	 * The class of the physics backend that moves the rigid bodies of the game (WPhysicsBackend), of which the scene
	 * makes an object for the game, or null for a game without physics, whose rigid bodies do not move. A class that is
	 * not a physics backend, is abstract or makes no physics scene is a fatal error when the game begins.
	 */
	WClass* PhysicsBackend = nullptr;

	/**
	 * The audio engine that the sounds of the game are played in (WAudioSourceComponent), or null for a game that is
	 * not heard, whose sounds play all the same without a sample being mixed. It must outlive the game. An engine that
	 * the frames of a game advance (EAudioAdvance::ByGameFrames) and that another game plays with already is a fatal
	 * error when the game begins, unless the frames of the game are longer than a second: such a game is not heard and
	 * does not take the engine.
	 */
	FAudioEngine* Audio = nullptr;

	/**
	 * The keys, the mouse buttons, the mouse's movement and the wheel that the game reads (WScene::IsKeyDown and the
	 * others of its category Input), or null for a game without input, in which every key and button is up and nothing
	 * moves. It must outlive the game. The scene begins a frame of it (FInputState::BeginFrame) at the end of every
	 * frame that it plays, after everything else in the frame, so that what it is given between two frames is what the
	 * next frame reads. What is given during a frame is read from then on in that frame only: the end of the frame
	 * forgets what was pressed, released, moved and scrolled, and of it the next frame reads no more than which keys
	 * and buttons are still down.
	 */
	FInputState* Input = nullptr;
};
