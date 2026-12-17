#pragma once

#include "CoreMinimal.h"

/** What lets time pass for an audio engine without a device, which nothing plays (FAudioEngine::CreateOffline, D-129).
 */
enum class EAudioAdvance : uint8
{
	/**
	 * The game that the engine is given: every frame of the game mixes as many samples as the frame stands for, as a
	 * device would have played them while the frame was shown. What the editor has while it has no device, and what a
	 * test that listens to a game has.
	 */
	ByGameFrames,

	/** The engine's owner, who calls FAudioEngine::AdvanceOffline: the frames of a game mix nothing by themselves. */
	ByOwner,
};
