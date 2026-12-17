#pragma once

#include "CoreMinimal.h"

#include "Assets/Asset.h"
#include "Object/ObjectMacros.h"

#include <memory>
#include <span>
#include <string>
#include <vector>

/**
 * A sound: the samples of one channel, or of two, left and right, and how many of them come in a second. A WAV or
 * FLAC file of the content directory is one sound, decoded whole when the file is loaded.
 *
 * The samples are 32-bit floats, from -1 to 1 for the loudest that a file of whole numbers can hold; a file of floats
 * may hold louder ones. Two channels are interleaved, the left sample first: a frame is one sample of each channel,
 * and the length of a sound is counted in frames.
 */
WCLASS()
class ENGINE_API WSound : public WAsset
{
	WW_DECLARE_CLASS(WSound, WAsset)

public:
	/** The most channels a sound can have: two, left and right. */
	static constexpr int32 MaxChannelCount = 2;

	/** The highest rate a sound can have, in samples of each channel a second: eight times the rate of 48 kHz. */
	static constexpr int32 MaxSampleRate = 384000;

	/**
	 * The most frames a sound can have: 2^25, a little over eleven and a half minutes at 48 kHz, which are 256 MiB
	 * of samples in two channels. A sound is held whole in memory, so a longer piece is refused.
	 */
	static constexpr int32 MaxFrameCount = 1 << 25;

	/**
	 * Replaces the samples.
	 *
	 * @param InChannelCount One or two.
	 * @param InSampleRate The frames of a second, from 1 to MaxSampleRate.
	 * @param InSamples The samples, the channels of a frame one after the other. At least one frame and at most
	 * MaxFrameCount, each sample a finite number. The sound keeps them in no more memory than they take up, whatever
	 * room the vector had set aside for more.
	 * @param OutError Receives the reason when the samples are refused: a channel count or a rate outside those
	 * bounds, no samples, a number of samples that is no whole number of frames, more than MaxFrameCount frames, or a
	 * sample that is not finite.
	 * @return True if the sound now has the given samples. Otherwise it is left as it was.
	 */
	bool SetSamples(int32 InChannelCount, int32 InSampleRate, std::vector<float> InSamples, std::string& OutError);

	/** Returns how many channels the sound has: one or two, or zero for a sound that has been given no samples. */
	int32 GetChannelCount() const;

	/** Returns how many frames come in a second, or zero for a sound that has been given no samples. */
	int32 GetSampleRate() const;

	/** Returns how many frames the sound has: its length. Zero for a sound that has been given no samples. */
	int32 GetFrameCount() const;

	/** Returns the samples, the channels of a frame one after the other. Empty for a sound without samples. */
	std::span<const float> GetSamples() const;

	/**
	 * Returns the samples as a block that is never changed and lives for as long as anyone holds it, also after the
	 * sound is given other samples or is destroyed: what plays the sound reads them from there while the main thread
	 * goes on (D-129). Null for a sound without samples.
	 */
	std::shared_ptr<const std::vector<float>> GetSharedSamples() const;

private:
	int32 ChannelCount = 0;
	int32 SampleRate = 0;
	std::shared_ptr<const std::vector<float>> Samples;
};
