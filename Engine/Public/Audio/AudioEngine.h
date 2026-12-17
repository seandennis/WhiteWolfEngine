#pragma once

#include "CoreMinimal.h"

#include "Audio/AudioAdvance.h"
#include "Audio/AudioDeviceBackends.h"

#include <memory>
#include <span>
#include <string>

/** Log category of the sound of games. */
extern ENGINE_API FLogCategory LogAudio;

/**
 * What the sounds of games are mixed by (D-129): two channels, left and right, at SampleRate samples of each channel
 * a second, in which a sound is heard as its audio listener hears it, louder the nearer it is and on the side that it
 * is on. A game is given an engine from outside (FPlayServices::Audio), and its audio source components play their
 * sounds in it (WAudioSourceComponent).
 *
 * An engine either has a sound device of the system, which plays what it mixes on a thread of its own as time passes,
 * or has none, and mixes only when it is told to: by the frames of the game that it is given, or by its owner
 * (EAudioAdvance). Only the editor in its window opens a device; a test, an agent's session and a screenshot have an
 * engine without one, which mixes the same samples whatever machine it is on, and keeps the last of them to be read
 * (GetRecentMix).
 *
 * The engine must outlive every game that it is given, and an engine that game frames advance can be given to one game
 * at a time. Make, use and destroy it on the main thread. On Windows, the thread that opens a device has COM set up in
 * its multithreaded apartment until the engine is destroyed.
 */
class FAudioEngine
{
private:
	struct FImplementation;

public:
	/** How many samples of each channel an engine mixes in a second. */
	static constexpr int32 SampleRate = 48000;

	/** How many channels an engine mixes: two, left and right. */
	static constexpr int32 ChannelCount = 2;

	/** The most samples of each channel that AdvanceOffline mixes at once: a minute of them. */
	static constexpr int64 MaxAdvanceSampleCount = int64{60} * SampleRate;

	/**
	 * Makes an engine without a device. A fatal error if miniaudio cannot make one, which only a machine without memory
	 * makes it fail to.
	 *
	 * @param Advance What lets time pass for the engine.
	 */
	ENGINE_API static std::unique_ptr<FAudioEngine> CreateOffline(EAudioAdvance Advance);

	/**
	 * Makes an engine that plays what it mixes on a sound device of the system, which it opens, and starts it.
	 *
	 * @param Backends The ways to a device that may be tried.
	 * @param OutError Receives the reason when no engine is made: no device could be opened, as on a machine without
	 * sound, or the device that was opened could not be played to.
	 * @return The engine, or null.
	 */
	ENGINE_API static std::unique_ptr<FAudioEngine> CreateWithDevice(
		EAudioDeviceBackends Backends, std::string& OutError);

	/** Used by CreateOffline and CreateWithDevice. Other code cannot call it, because it cannot name the type. */
	explicit FAudioEngine(std::unique_ptr<FImplementation> InImplementation);

	/** Stops the device, if the engine has one, and closes it. Every game that the engine was given has ended. */
	ENGINE_API ~FAudioEngine();

	FAudioEngine(const FAudioEngine&) = delete;
	FAudioEngine& operator=(const FAudioEngine&) = delete;

	/** Returns true if the engine plays what it mixes on a sound device. */
	ENGINE_API bool HasDevice() const;

	/** Returns true if the engine has no device and the frames of the game that it is given let time pass for it. */
	ENGINE_API bool IsAdvancedByGameFrames() const;

	/**
	 * Lets time pass for an engine without a device: mixes the next samples of what plays in it, which GetRecentMix
	 * then returns. While the engine is paused nothing is mixed, and no time passes for it.
	 *
	 * A fatal error for an engine with a device, which time lets pass by itself, and for a count below zero or above
	 * MaxAdvanceSampleCount.
	 *
	 * @param SampleCount How many samples of each channel to mix.
	 */
	ENGINE_API void AdvanceOffline(int64 SampleCount);

	/**
	 * Returns the samples that the last AdvanceOffline mixed, left and right one after the other. Empty before the
	 * first, after one that mixed nothing, and always for an engine with a device.
	 */
	ENGINE_API std::span<const float> GetRecentMix() const;

	/** Returns how many samples of each channel AdvanceOffline has mixed since the engine was made. */
	ENGINE_API int64 GetMixedSampleCount() const;

	/**
	 * Returns how many sounds the engine has: those that games play in it now, and in an engine that mixes by itself
	 * those that have ended in a game and whose end it may have yet to mix, for half a second of the game.
	 */
	ENGINE_API int32 GetSoundCount() const;

	/**
	 * Pauses the engine: a device stops playing, and an engine without one mixes nothing, until Resume. Does nothing
	 * if it is paused already. A device that refuses to stop is warned of in the log.
	 */
	ENGINE_API void Pause();

	/**
	 * Lets a paused engine go on where it was: a device plays again. Does nothing if it is not paused. A device that
	 * refuses to start is warned of in the log.
	 */
	ENGINE_API void Resume();

	/** Returns true while the engine is paused. */
	ENGINE_API bool IsPaused() const;

private:
	friend class FAudioWorld;
	friend class FPlayingSound;

	std::unique_ptr<FImplementation> Implementation;
};
