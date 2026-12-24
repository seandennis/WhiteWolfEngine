#pragma once

#include "CoreMinimal.h"

#include <string>

class WSound;

/**
 * What the editor says of a sound beside its waveform: how long it is, its channels and its rate. The tab of a sound
 * shows it as words, and Asset.GetProperties returns it as numbers (D-128).
 */
class FSoundFacts
{
public:
	/** Returns how long a sound is in seconds, its frames over the frames of a second: 0 for one without samples. */
	EDITOR_API static double GetSeconds(const WSound& Sound);

	/**
	 * Returns what a sound is as one line, for example "2.5 seconds, 2 channels, 48000 Hz": its length with at most
	 * three decimals and none that say nothing, "less than 0.001 seconds" where that would show no length at all, and
	 * "no samples" for a sound without any.
	 */
	EDITOR_API static std::string Describe(const WSound& Sound);
};
