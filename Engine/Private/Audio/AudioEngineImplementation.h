#pragma once

#include "CoreMinimal.h"

#include "Audio/AudioAdvance.h"
#include "Audio/AudioEngine.h"
#include "Audio/MiniaudioLibrary.h"

#include <vector>

/**
 * What an audio engine is made of. It stays where it was made, because miniaudio's device, the sounds of the engine and
 * the thread of the device point at its members.
 */
struct FAudioEngine::FImplementation
{
	/** miniaudio's engine, which mixes the sounds. */
	ma_engine Engine{};

	/** The sound device that plays what the engine mixes, if bHasDevice. */
	ma_device Device{};

	/** True for an engine with a device. */
	bool bHasDevice = false;

	/** What lets time pass for an engine without a device. */
	EAudioAdvance Advance = EAudioAdvance::ByOwner;

	/** True while the engine is paused. */
	bool bIsPaused = false;

	/** How many games play with the engine now: their audio worlds (FAudioWorld). */
	int32 GameCount = 0;

	/** The samples that the last AdvanceOffline mixed, left and right one after the other. */
	std::vector<float> RecentMix;

	/** How many samples of each channel AdvanceOffline has mixed. */
	int64 MixedSampleCount = 0;

	/** How many sounds games play in the engine now (FPlayingSound). */
	int32 SoundCount = 0;
};
