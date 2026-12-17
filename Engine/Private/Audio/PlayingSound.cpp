#include "Audio/PlayingSound.h"

#include "Audio/AudioEngineImplementation.h"

#include <cstddef>
#include <utility>

FPlayingSound::FPlayingSound(
	FAudioEngine& InEngine, std::shared_ptr<const std::vector<float>> InSamples, int32 ChannelCount, int32 SampleRate)
	: Engine(*InEngine.Implementation)
	, Samples(std::move(InSamples))
{
	WW_CHECKF(Samples != nullptr && ChannelCount >= 1 && Samples->size() >= static_cast<std::size_t>(ChannelCount),
		"A sound without a frame of samples cannot be played");

	ma_audio_buffer_config Config = ma_audio_buffer_config_init(ma_format_f32,
		static_cast<ma_uint32>(ChannelCount),
		static_cast<ma_uint64>(Samples->size() / static_cast<std::size_t>(ChannelCount)),
		Samples->data(),
		nullptr);
	// Without its rate, miniaudio takes a buffer to be at the rate of the engine, and plays it faster or slower.
	Config.sampleRate = static_cast<ma_uint32>(SampleRate);
	ma_result Result = ma_audio_buffer_init(&Config, &Buffer);
	WW_CHECKF(Result == MA_SUCCESS, "A sound could not be played: {}", ma_result_description(Result));

	// Without a pitch, which the engine never changes, a sound at the engine's rate goes through no resampler, which
	// would begin it a sample late and lose its last.
	Result = ma_sound_init_from_data_source(&Engine.Engine, &Buffer, MA_SOUND_FLAG_NO_PITCH, nullptr, &Sound);
	WW_CHECKF(Result == MA_SUCCESS, "A sound could not be played: {}", ma_result_description(Result));
	// The place is given from the listener, in its own axes, which is exact where miniaudio's own sums with a
	// listener's place are not.
	ma_sound_set_positioning(&Sound, ma_positioning_relative);
	++Engine.SoundCount;
}

FPlayingSound::~FPlayingSound()
{
	// The sound first: once miniaudio has taken it out, which waits for a device's thread to be done with it, nothing
	// reads the buffer or the samples.
	ma_sound_uninit(&Sound);
	ma_audio_buffer_uninit(&Buffer);
	--Engine.SoundCount;
}

void FPlayingSound::SetVolume(float Volume)
{
	ma_sound_set_volume(&Sound, Volume);
}

void FPlayingSound::SetPosition(const FVector3f& Position)
{
	ma_sound_set_position(&Sound, Position.x, Position.y, Position.z);
}

void FPlayingSound::SetLooping(bool bShouldLoop)
{
	ma_sound_set_looping(&Sound, bShouldLoop ? MA_TRUE : MA_FALSE);
}

void FPlayingSound::Start()
{
	const ma_result Result = ma_sound_start(&Sound);
	WW_CHECKF(Result == MA_SUCCESS, "A sound could not be started: {}", ma_result_description(Result));
}
