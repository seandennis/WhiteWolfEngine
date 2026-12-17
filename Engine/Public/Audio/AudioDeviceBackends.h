#pragma once

#include "CoreMinimal.h"

/** The ways to a sound device that an audio engine may open one through (FAudioEngine::CreateWithDevice, D-129). */
enum class EAudioDeviceBackends : uint8
{
	/**
	 * The system's own, the best first: on Windows WASAPI, then DirectSound, then waveOut; on Linux PulseAudio, then
	 * ALSA. Never a way that plays into nothing, so that an engine with a device is heard or not made at all.
	 */
	System,

	/**
	 * None at all: opening a device fails as it does on a machine without sound, and touches nothing of the system.
	 * For the tests of what happens then.
	 */
	None,
};
