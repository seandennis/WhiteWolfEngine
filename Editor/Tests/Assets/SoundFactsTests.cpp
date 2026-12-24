#include "Assets/SoundFacts.h"

#include "Audio/Sound.h"
#include "Object/ObjectGlobals.h"
#include "TestEditorObjects.h"

#include <doctest/doctest.h>

#include <cstddef>
#include <string>
#include <vector>

namespace
{
	/** Returns a sound of silence, which lives until the next collection. */
	WSound* MakeSilence(int32 FrameCount, int32 ChannelCount, int32 SampleRate)
	{
		WSound* const Sound = NewObject<WSound>();
		const std::size_t SampleCount = static_cast<std::size_t>(FrameCount) * static_cast<std::size_t>(ChannelCount);
		std::string Error;
		REQUIRE(Sound->SetSamples(ChannelCount, SampleRate, std::vector<float>(SampleCount, 0.0f), Error));
		return Sound;
	}
}

TEST_SUITE("FSoundFacts")
{
	TEST_CASE("The length of a sound is its frames over its rate")
	{
		const FScopedEditorTest EditorTest;

		CHECK(FSoundFacts::GetSeconds(*MakeSilence(24000, 1, 48000)) == 0.5);
		// A frame has a sample of every channel, and is one frame all the same.
		CHECK(FSoundFacts::GetSeconds(*MakeSilence(24000, 2, 48000)) == 0.5);
		CHECK(FSoundFacts::GetSeconds(*MakeSilence(44100, 1, 44100)) == 1.0);
		CHECK(FSoundFacts::GetSeconds(*MakeSilence(1, 1, 48000)) == 1.0 / 48000.0);
		// A new sound has neither samples nor a rate.
		CHECK(FSoundFacts::GetSeconds(*NewObject<WSound>()) == 0.0);
	}

	TEST_CASE("A sound is described by its length, its channels and its rate")
	{
		const FScopedEditorTest EditorTest;

		CHECK(FSoundFacts::Describe(*MakeSilence(24000, 2, 48000)) == "0.5 seconds, 2 channels, 48000 Hz");
		CHECK(FSoundFacts::Describe(*MakeSilence(44100, 1, 44100)) == "1 second, 1 channel, 44100 Hz");
		CHECK(FSoundFacts::Describe(*MakeSilence(10000, 1, 8000)) == "1.25 seconds, 1 channel, 8000 Hz");
		// The zeros of a whole number stay.
		CHECK(FSoundFacts::Describe(*MakeSilence(80000, 1, 8000)) == "10 seconds, 1 channel, 8000 Hz");
		// 0.9996 seconds are shown as 1, and are one second to whoever reads it.
		CHECK(FSoundFacts::Describe(*MakeSilence(9996, 1, 10000)) == "1 second, 1 channel, 10000 Hz");
		CHECK(FSoundFacts::Describe(*MakeSilence(1000, 1, 3000)) == "0.333 seconds, 1 channel, 3000 Hz");
		// Shorter than what three decimals show, a sound still has a length.
		CHECK(FSoundFacts::Describe(*MakeSilence(1, 1, 48000)) == "less than 0.001 seconds, 1 channel, 48000 Hz");
		CHECK(FSoundFacts::Describe(*NewObject<WSound>()) == "no samples");
	}
}
