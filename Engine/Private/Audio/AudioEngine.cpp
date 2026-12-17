#include "Audio/AudioEngine.h"

#include "Audio/AudioEngineImplementation.h"
#include "Audio/MiniaudioLibrary.h"

#include <array>
#include <cstddef>
#include <format>
#include <memory>
#include <span>
#include <string>
#include <utility>

constinit FLogCategory LogAudio("LogAudio", ELogVerbosity::Log);

namespace
{
	/**
	 * The ways to a sound device of the system, the best first. Never miniaudio's null backend, which plays into
	 * nothing, and never JACK, which is a server that a person starts for music and not the system's own way.
	 */
#if defined(_WIN32)
	constexpr std::array<ma_backend, 3> SystemBackends{ma_backend_wasapi, ma_backend_dsound, ma_backend_winmm};
#else
	constexpr std::array<ma_backend, 2> SystemBackends{ma_backend_pulseaudio, ma_backend_alsa};
#endif

	/** Returns the ways to a device that may be tried. */
	std::span<const ma_backend> FindBackends(EAudioDeviceBackends Backends)
	{
		switch (Backends)
		{
			case EAudioDeviceBackends::System:
				return SystemBackends;
			case EAudioDeviceBackends::None:
				// An empty list that is not null: miniaudio takes null for its own list, which ends with the null
				// backend, and so would open a device that plays into nothing.
				return std::span<const ma_backend>(SystemBackends.data(), 0);
			default:
				WW_CHECKF(false, "The backends {} of sound devices are not known", static_cast<int32>(Backends));
				return {};
		}
	}

	/**
	 * Returns the configuration of miniaudio's engine that every audio engine has, in which a sound that moves slides
	 * to its new loudness in each channel over miniaudio's 8 ms.
	 */
	ma_engine_config MakeEngineConfig()
	{
		ma_engine_config Config = ma_engine_config_init();
		Config.channels = static_cast<ma_uint32>(FAudioEngine::ChannelCount);
		Config.sampleRate = static_cast<ma_uint32>(FAudioEngine::SampleRate);
		return Config;
	}

	/** What the device's thread calls for the next samples to play: they are mixed by the engine. */
	void MixForDevice(ma_device* Device, void* Output, [[maybe_unused]] const void* Input, ma_uint32 FrameCount)
	{
		ma_engine_read_pcm_frames(static_cast<ma_engine*>(Device->pUserData), Output, FrameCount, nullptr);
	}
}

std::unique_ptr<FAudioEngine> FAudioEngine::CreateOffline(EAudioAdvance Advance)
{
	std::unique_ptr<FImplementation> Created = std::make_unique<FImplementation>();
	Created->Advance = Advance;

	// Without a device, miniaudio starts no thread and asks nothing of the system: it mixes when it is read.
	ma_engine_config Config = MakeEngineConfig();
	Config.noDevice = MA_TRUE;
	// A sound that moves has its new loudness in each channel from its second sample on, so that a test can check it in
	// the frame in which the sound moved: miniaudio's slide over 8 ms comes exactly to its end only where the engine is
	// read in pieces at least that long, so how a sound moves within a frame would depend on the frames before.
	Config.gainSmoothTimeInFrames = 1;
	const ma_result Result = ma_engine_init(&Config, &Created->Engine);
	WW_CHECKF(
		Result == MA_SUCCESS, "An audio engine without a device could not be made: {}", ma_result_description(Result));
	return std::make_unique<FAudioEngine>(std::move(Created));
}

std::unique_ptr<FAudioEngine> FAudioEngine::CreateWithDevice(EAudioDeviceBackends Backends, std::string& OutError)
{
	std::unique_ptr<FImplementation> Created = std::make_unique<FImplementation>();

	// The device is opened here rather than by miniaudio's engine, so that only the backends given are tried: the
	// engine's own list of them ends with the null backend.
	ma_device_config DeviceConfig = ma_device_config_init(ma_device_type_playback);
	DeviceConfig.playback.format = ma_format_f32;
	DeviceConfig.playback.channels = static_cast<ma_uint32>(ChannelCount);
	DeviceConfig.sampleRate = static_cast<ma_uint32>(SampleRate);
	DeviceConfig.dataCallback = MixForDevice;
	DeviceConfig.pUserData = &Created->Engine;
	// As miniaudio's engine sets up a device of its own: the engine writes every sample of what it is asked for. Unlike
	// it, the device clips what it plays to full scale, as the engine does not: sounds that add up beyond it, or a
	// volume far above one, never hand the system more than full scale.
	DeviceConfig.noPreSilencedOutputBuffer = MA_TRUE;

	const std::span<const ma_backend> Ways = FindBackends(Backends);
	ma_result Result =
		ma_device_init_ex(Ways.data(), static_cast<ma_uint32>(Ways.size()), nullptr, &DeviceConfig, &Created->Device);
	if (Result != MA_SUCCESS)
	{
		OutError = std::format("no sound device could be opened ({})", ma_result_description(Result));
		return nullptr;
	}

	// The engine starts the device once it is ready to be read from. It keeps miniaudio's slide of the loudness over
	// 8 ms, without which a sound that a game moves would be heard to step in loudness sixty times a second.
	ma_engine_config Config = MakeEngineConfig();
	Config.pDevice = &Created->Device;
	Result = ma_engine_init(&Config, &Created->Engine);
	if (Result != MA_SUCCESS)
	{
		ma_device_uninit(&Created->Device);
		OutError = std::format("the sound device could not be played to ({})", ma_result_description(Result));
		return nullptr;
	}
	Created->bHasDevice = true;
	return std::make_unique<FAudioEngine>(std::move(Created));
}

FAudioEngine::FAudioEngine(std::unique_ptr<FImplementation> InImplementation)
	: Implementation(std::move(InImplementation))
{
}

FAudioEngine::~FAudioEngine()
{
	// miniaudio's engine stops a device that it did not open and does not close it: the device goes after it.
	ma_engine_uninit(&Implementation->Engine);
	if (Implementation->bHasDevice)
	{
		ma_device_uninit(&Implementation->Device);
	}
}

bool FAudioEngine::HasDevice() const
{
	return Implementation->bHasDevice;
}

bool FAudioEngine::IsAdvancedByGameFrames() const
{
	return !Implementation->bHasDevice && Implementation->Advance == EAudioAdvance::ByGameFrames;
}

void FAudioEngine::AdvanceOffline(int64 SampleCount)
{
	WW_CHECKF(!Implementation->bHasDevice,
		"An audio engine with a sound device cannot be told to mix: time lets it go on by itself");
	WW_CHECKF(SampleCount >= 0 && SampleCount <= MaxAdvanceSampleCount,
		"An audio engine cannot mix {} samples at once: from 0 to {}",
		SampleCount,
		MaxAdvanceSampleCount);

	Implementation->RecentMix.clear();
	if (Implementation->bIsPaused || SampleCount == 0)
	{
		return;
	}

	Implementation->RecentMix.resize(static_cast<std::size_t>(SampleCount * ChannelCount));
	// miniaudio writes silence wherever it mixes nothing: where nothing plays, it reads no sample and leaves the whole
	// of what it was asked for silent, which is the mix.
	const ma_result Result = ma_engine_read_pcm_frames(
		&Implementation->Engine, Implementation->RecentMix.data(), static_cast<ma_uint64>(SampleCount), nullptr);
	if (Result != MA_SUCCESS)
	{
		WW_LOG(LogAudio,
			Warning,
			"The audio engine could not mix {} samples, of which what it did not mix is silent: {}",
			SampleCount,
			ma_result_description(Result));
	}
	Implementation->MixedSampleCount += SampleCount;
}

std::span<const float> FAudioEngine::GetRecentMix() const
{
	return Implementation->RecentMix;
}

int64 FAudioEngine::GetMixedSampleCount() const
{
	return Implementation->MixedSampleCount;
}

int32 FAudioEngine::GetSoundCount() const
{
	return Implementation->SoundCount;
}

void FAudioEngine::Pause()
{
	if (Implementation->bIsPaused)
	{
		return;
	}
	Implementation->bIsPaused = true;
	if (Implementation->bHasDevice)
	{
		const ma_result Result = ma_device_stop(&Implementation->Device);
		if (Result != MA_SUCCESS)
		{
			WW_LOG(LogAudio, Warning, "The sound device did not stop: {}", ma_result_description(Result));
		}
	}
}

void FAudioEngine::Resume()
{
	if (!Implementation->bIsPaused)
	{
		return;
	}
	Implementation->bIsPaused = false;
	if (Implementation->bHasDevice)
	{
		const ma_result Result = ma_device_start(&Implementation->Device);
		if (Result != MA_SUCCESS)
		{
			WW_LOG(LogAudio, Warning, "The sound device did not start again: {}", ma_result_description(Result));
		}
	}
}

bool FAudioEngine::IsPaused() const
{
	return Implementation->bIsPaused;
}
