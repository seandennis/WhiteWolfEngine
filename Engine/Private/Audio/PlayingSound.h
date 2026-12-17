#pragma once

#include "CoreMinimal.h"

#include "Audio/AudioEngine.h"
#include "Audio/MiniaudioLibrary.h"
#include "Math/Vector.h"

#include <memory>
#include <vector>

/**
 * One sound that a game plays in an audio engine (D-129), from its first sample, once it is started: miniaudio's sound,
 * which reads the samples where they are, through a buffer that points at them. What plays a sound again makes a new
 * one: miniaudio's own ways to begin a sound again, or to say whether it has ended, are not exact to the sample.
 *
 * The sound is placed relative to the listener of the engine, which stays where miniaudio puts it, at the origin and
 * looking along -Z with +Y up, as an entity does that is not turned. It keeps the samples alive until it is destroyed,
 * whatever becomes of the WSound that they came from, because a device's thread may be reading them. It is made and
 * destroyed by the audio world of a game (FAudioWorld), on the main thread, and is never moved: miniaudio points at
 * its members.
 */
class FPlayingSound
{
public:
	/**
	 * Makes the sound in an engine, silent and not started. A fatal error if miniaudio cannot make it, which only a
	 * machine without memory makes it fail to.
	 *
	 * @param InEngine The engine that mixes the sound, which outlives it.
	 * @param InSamples The samples, at least one frame of them, the channels of a frame one after the other.
	 * @param ChannelCount One or two.
	 * @param SampleRate The frames of the samples that come in a second. miniaudio takes the sound to that rate.
	 */
	FPlayingSound(FAudioEngine& InEngine,
		std::shared_ptr<const std::vector<float>> InSamples,
		int32 ChannelCount,
		int32 SampleRate);

	/** Takes the sound out of the engine, which no longer reads its samples once this returns. */
	~FPlayingSound();

	FPlayingSound(const FPlayingSound&) = delete;
	FPlayingSound& operator=(const FPlayingSound&) = delete;

	/** Sets how loud the sound is: 1 as it is, 0 silent. From the first sample that the engine mixes after the call. */
	void SetVolume(float Volume);

	/**
	 * Sets where the sound is from the listener, along the listener's own axes: +X to its right, +Y up and -Z in front.
	 * The loudness of each channel slides to the new place over the first sample mixed after the call in an engine
	 * without a device, and over 8 ms in one with a device.
	 */
	void SetPosition(const FVector3f& Position);

	/** Sets whether the sound begins again from its first sample when it reaches its end. */
	void SetLooping(bool bShouldLoop);

	/** Starts the sound: its first sample is the first that the engine mixes after the call. */
	void Start();

private:
	/** What the engine is made of, whose count of sounds this sound is one of. */
	FAudioEngine::FImplementation& Engine;

	/** The samples that the buffer points at. */
	std::shared_ptr<const std::vector<float>> Samples;

	/** miniaudio's buffer, which points at the samples. */
	ma_audio_buffer Buffer{};

	/** miniaudio's sound, which reads the buffer. */
	ma_sound Sound{};
};
