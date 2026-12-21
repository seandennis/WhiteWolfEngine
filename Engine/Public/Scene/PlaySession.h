#pragma once

#include "CoreMinimal.h"

#include "Input/InputState.h"
#include "Object/WeakObjectPtr.h"
#include "Scene/PlayServices.h"
#include "Scene/Scene.h"

class FAudioEngine;

/**
 * A game that is being played: a scene that plays (WScene::BeginPlay) from the session's beginning to its end, and
 * whether the game is paused. What the editor plays in a copy of the scene being edited, and what a game that is
 * exported plays in the scene it starts with.
 *
 * The scene is the game's: the session keeps it alive, in the root set, while the game goes on, and destroys it at
 * its end, after its components have ended play. The game goes on by itself as real time passes (Advance), unless it
 * is paused; Step plays frames whether it is paused or not. While the game is paused, so is the audio engine that it
 * was given (FPlayServices::Audio), unless the frames of the game advance it: a device does not play on, and an engine
 * that the frames advance mixes the frames that Step plays meanwhile, so that what is heard keeps step with them.
 *
 * The game reads the input that the session owns (GetInput, D-132): whoever plays it feeds that, with the Handle
 * functions of FInputState, and what is fed between two frames is what the next frame reads. Of frames that are played
 * together, as Advance plays several, only the first reads a press that came before them.
 *
 * Create and destroy a session on the main thread, and never from inside a component's BeginPlay, Tick or EndPlay, or
 * a collision or trigger callback.
 */
class FPlaySession
{
public:
	/**
	 * Begins the game of a scene: every component of the scene begins play, and the scene is kept alive from now on.
	 *
	 * A fatal error if the scene has been destroyed or plays already, if FrameSeconds is not a number of seconds above
	 * zero, if the physics backend of the services is not a class of physics backend, is abstract or makes no physics
	 * scene, or if their audio engine is one that game frames advance and another game plays with it, unless the frames
	 * of this game are longer than a second, so that it is not heard and does not take the engine. A fatal error too if
	 * the services have an input: the game is given the session's own (GetInput), which is what whoever plays feeds.
	 *
	 * @param InScene The scene to play, which becomes the game's.
	 * @param FrameSeconds The game time that a frame stands for.
	 * @param Services What the game is given from outside the scene, as its physics backend and its audio engine
	 * (WScene::BeginPlay), without an input. The audio engine must outlive the session.
	 */
	ENGINE_API explicit FPlaySession(
		WScene& InScene, double FrameSeconds = WScene::DefaultFrameSeconds, const FPlayServices& Services = {});

	/**
	 * Ends the game, every component that began play told that it ended, and destroys the scene. Does nothing to a
	 * scene that something else destroyed already. An audio engine that the session paused goes on again.
	 */
	ENGINE_API ~FPlaySession();

	FPlaySession(const FPlaySession&) = delete;
	FPlaySession& operator=(const FPlaySession&) = delete;

	/** Returns the scene of the game. A fatal error if something other than the session has destroyed it. */
	ENGINE_API WScene& GetScene() const;

	/**
	 * Returns the input that the game reads (FPlayServices::Input), which lives as long as the session. Feed it with
	 * its Handle functions; the game begins a frame of it at the end of every frame that it plays.
	 */
	FInputState& GetInput()
	{
		return Input;
	}

	/** Returns true while the game is paused. */
	bool IsPaused() const
	{
		return bIsPaused;
	}

	/**
	 * Pauses the game: real time no longer passes for it (Advance), and its audio engine is paused, unless the frames
	 * of the game advance it or something else has paused it already. Does nothing if the game is paused already.
	 */
	ENGINE_API void Pause();

	/**
	 * Lets a paused game go on, without the part of a frame that was due when it was paused, and its audio engine with
	 * it, if the session paused that. Does nothing if it is not paused.
	 */
	ENGINE_API void Resume();

	/**
	 * Plays frames now, whether the game is paused or not, and leaves it paused or not as it was.
	 *
	 * @param FrameCount How many frames to play: at least one, or it is a fatal error.
	 */
	ENGINE_API void Step(int32 FrameCount);

	/**
	 * The most frames that Advance plays at once. What is due beyond them is forgotten, so that a machine that
	 * cannot keep up plays the game slower instead of falling ever further behind.
	 */
	static constexpr int32 MaxFramesPerAdvance = 5;

	/**
	 * Lets real time pass for the game: plays the frames that the time makes due, with what earlier calls left that
	 * was less than a frame, but at most MaxFramesPerAdvance, and forgets what is due beyond them. While the game is
	 * paused nothing is played and no time is kept, and time that is not a number of seconds above zero passes for
	 * nothing.
	 *
	 * @param ElapsedSeconds The real time since the last call.
	 * @return How many frames were played.
	 */
	ENGINE_API int32 Advance(double ElapsedSeconds);

private:
	/** Lets the audio engine go on, if the session paused it. */
	void ResumeAudio();

	/** The scene of the game. Weak, because the root set is what keeps it alive; this is how to find it. */
	TWeakObjectPtr<WScene> Scene;

	bool bIsPaused = false;

	/** The input that the game reads, which outlives the game: the destructor ends the game before members go. */
	FInputState Input;

	/** The audio engine of the game, or null for a game without one. */
	FAudioEngine* Audio = nullptr;

	/** True while the session has the audio engine paused. */
	bool bHasPausedAudio = false;

	/** The part of a frame that real time has made due and Advance has not played: less than one between calls. */
	double PendingFrames = 0.0;
};
