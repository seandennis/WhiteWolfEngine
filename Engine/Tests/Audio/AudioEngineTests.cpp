#include "Audio/AudioEngine.h"

#include "Audio/AudioAdvance.h"
#include "Audio/AudioDeviceBackends.h"
#include "Audio/AudioSourceComponent.h"
#include "Audio/TestAudio.h"
#include "Scene/PlayServices.h"
#include "Scene/Scene.h"
#include "Scene/TestSceneObjects.h"
#include "TestSupport/FatalErrorException.h"
#include "TestSupport/ScopedLogCapture.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <format>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace
{
	/** Returns true if every sample of a mix is silent. */
	bool IsSilent(std::span<const float> Mix)
	{
		return std::ranges::all_of(Mix, [](float Sample) { return Sample == 0.0f; });
	}
}

TEST_SUITE("FAudioEngine")
{
	TEST_CASE("An offline engine with nothing playing mixes silence, although miniaudio reads it no sample")
	{
		const FScopedLogCapture Capture;
		const std::unique_ptr<FAudioEngine> Engine = FAudioEngine::CreateOffline(EAudioAdvance::ByOwner);
		CHECK(Engine->GetRecentMix().empty());

		Engine->AdvanceOffline(TestAudioFrameSamples);

		CHECK(Engine->GetRecentMix().size() == TestAudioFrameSamples * FAudioEngine::ChannelCount);
		CHECK(IsSilent(Engine->GetRecentMix()));
		CHECK(Engine->GetMixedSampleCount() == TestAudioFrameSamples);
		CHECK(Engine->GetSoundCount() == 0);
		CHECK(GetAudioWarnings(Capture).empty());
	}

	TEST_CASE("An offline engine has no device, and is advanced by game frames or by its owner as it is made")
	{
		const std::unique_ptr<FAudioEngine> ByFrames = FAudioEngine::CreateOffline(EAudioAdvance::ByGameFrames);
		const std::unique_ptr<FAudioEngine> ByOwner = FAudioEngine::CreateOffline(EAudioAdvance::ByOwner);

		CHECK_FALSE(ByFrames->HasDevice());
		CHECK(ByFrames->IsAdvancedByGameFrames());
		CHECK_FALSE(ByOwner->HasDevice());
		CHECK_FALSE(ByOwner->IsAdvancedByGameFrames());
		CHECK_FALSE(ByFrames->IsPaused());
	}

	TEST_CASE("An offline engine mixes from none to a minute of samples at once, and any other count is a fatal error")
	{
		const FScopedLogCapture Capture;
		const std::unique_ptr<FAudioEngine> Engine = FAudioEngine::CreateOffline(EAudioAdvance::ByOwner);

		Engine->AdvanceOffline(FAudioEngine::MaxAdvanceSampleCount);
		CHECK(Engine->GetRecentMix().size() == FAudioEngine::MaxAdvanceSampleCount * FAudioEngine::ChannelCount);
		Engine->AdvanceOffline(0);
		CHECK(Engine->GetRecentMix().empty());
		CHECK(Engine->GetMixedSampleCount() == FAudioEngine::MaxAdvanceSampleCount);

		CHECK_THROWS_AS(Engine->AdvanceOffline(-1), FFatalErrorException);
		CHECK_THROWS_AS(Engine->AdvanceOffline(FAudioEngine::MaxAdvanceSampleCount + 1), FFatalErrorException);
		CHECK(Engine->GetMixedSampleCount() == FAudioEngine::MaxAdvanceSampleCount);
	}

	TEST_CASE("A paused engine mixes nothing, and once it is resumed its sounds go on where they were")
	{
		const FAudioTest Test(EAudioAdvance::ByOwner);
		FAudioEngine* const Engine = Test.Engine.get();
		const std::vector<float> Ramp = MakeTestRamp(3000);
		Test.AddListener();
		Test.AddSource(MakeTestSound(Ramp));
		Test.BeginPlay();
		Test.Scene->StepFrame();
		Engine->AdvanceOffline(TestAudioFrameSamples);

		Engine->Pause();
		Engine->Pause();
		Engine->AdvanceOffline(TestAudioFrameSamples);
		CHECK(Engine->IsPaused());
		CHECK(Engine->GetRecentMix().empty());
		CHECK(Engine->GetMixedSampleCount() == TestAudioFrameSamples);

		Engine->Resume();
		Engine->AdvanceOffline(TestAudioFrameSamples);
		CHECK_FALSE(Engine->IsPaused());
		CHECK(GetTestChannel(Engine->GetRecentMix(), 0) == std::vector<float>(Ramp.begin() + 800, Ramp.begin() + 1600));
		CHECK(Engine->GetMixedSampleCount() == 2 * TestAudioFrameSamples);
	}

	TEST_CASE("An engine that may try no way to a sound device is not made, and says why")
	{
		std::string Error;

		const std::unique_ptr<FAudioEngine> Engine = FAudioEngine::CreateWithDevice(EAudioDeviceBackends::None, Error);

		CHECK(Engine == nullptr);
		CHECK(Error == "no sound device could be opened (No backend)");
	}

	TEST_CASE("Frames of a sixtieth of a second mix 800 samples each, for an hour of the game")
	{
		const FAudioTest Test;
		Test.BeginPlay();

		// An hour of frames, checked together, as a check in every frame would take most of the time.
		int32 OtherFrameCount = 0;
		for (int32 Frame = 0; Frame < 216000; ++Frame)
		{
			const int64 Before = Test.Engine->GetMixedSampleCount();
			Test.Scene->StepFrame();
			if (Test.Engine->GetMixedSampleCount() - Before != TestAudioFrameSamples)
			{
				++OtherFrameCount;
			}
		}

		CHECK(OtherFrameCount == 0);
		CHECK(Test.Engine->GetMixedSampleCount() == int64{216000} * TestAudioFrameSamples);
	}

	TEST_CASE("Frames of a 144th of a second mix, over N frames, the whole number nearest to N times 48000 / 144")
	{
		const FAudioTest Test;
		Test.BeginPlay(1.0 / 144.0);

		int32 OtherFrameCount = 0;
		for (int64 Frame = 1; Frame <= 14400; ++Frame)
		{
			Test.Scene->StepFrame();
			// N × 1000 / 3, to the nearest whole number: a third rounds down and two thirds up.
			if (Test.Engine->GetMixedSampleCount() != (Frame * 1000 + 1) / 3)
			{
				++OtherFrameCount;
			}
		}

		CHECK(OtherFrameCount == 0);
		CHECK(Test.Engine->GetMixedSampleCount() == 4800000);
	}

	TEST_CASE("An engine that game frames advance is given to one game at a time, and to another is a fatal error")
	{
		const FAudioTest Test;
		const FScopedTestScene Other;
		Test.BeginPlay();

		CHECK_THROWS_AS(Other->BeginPlay(TestAudioFrameSeconds, Test.MakeServices()), FFatalErrorException);
		CHECK_FALSE(Other->IsPlaying());

		Test.Scene->EndPlay();
		Other->BeginPlay(TestAudioFrameSeconds, Test.MakeServices());
		Other->StepFrame();
		CHECK(Test.Engine->GetMixedSampleCount() == TestAudioFrameSamples);
	}

	TEST_CASE("An engine that its owner advances may be given to several games at once, and no frame mixes it")
	{
		const FAudioTest Test(EAudioAdvance::ByOwner);
		const FScopedTestScene Other;

		Test.BeginPlay();
		Other->BeginPlay(TestAudioFrameSeconds, Test.MakeServices());
		Test.Scene->StepFrame();
		Other->StepFrame();

		CHECK(Test.Scene->IsPlaying());
		CHECK(Other->IsPlaying());
		CHECK(Test.Engine->GetMixedSampleCount() == 0);
	}

	TEST_CASE("A game whose frames are longer than a second is not heard, warns once, and keeps the time of its sounds")
	{
		const FAudioTest Test;
		WAudioSourceComponent* const Source = Test.AddSource(MakeSteadyTestSound(2000));
		Test.AddListener();
		Test.BeginPlay(1.5);

		Test.Scene->StepFrame();
		Test.Scene->StepFrame();

		CHECK(Test.Engine->GetMixedSampleCount() == 0);
		CHECK(Test.Engine->GetSoundCount() == 0);
		// The sound of 2000 samples ended with the first frame, as it does in a game that is heard.
		CHECK_FALSE(Source->IsPlaying());
		CHECK(GetAudioWarnings(Test.Capture) ==
			std::vector<std::string>{std::format("Scene '{}': its frames of 1.5 seconds are longer than the 1 second "
												 "that a game is heard in at most, so the game plays no sound.",
				Test.Scene->GetName())});

		// Nor is the engine kept as the game's: another game may have it.
		const FScopedTestScene Other;
		Other->BeginPlay(TestAudioFrameSeconds, Test.MakeServices());
		CHECK(Other->IsPlaying());
	}

	TEST_CASE("A game in frames longer than a second begins with an engine that another game's frames advance")
	{
		const FAudioTest Test;
		Test.AddListener();
		Test.AddSource(MakeSteadyTestSound(48000));
		const FScopedTestScene Other;
		Test.BeginPlay();

		Other->BeginPlay(1.5, Test.MakeServices());
		Other->StepFrame();
		Test.Scene->StepFrame();

		// The engine stays the first game's, whose frames mix it, and the second is not heard.
		CHECK(Other->IsPlaying());
		CHECK(Test.Engine->GetMixedSampleCount() == TestAudioFrameSamples);
		CHECK(GetTestChannel(Test.Engine->GetRecentMix(), 0) == std::vector<float>(TestAudioFrameSamples, 0.5f));
		CHECK(GetAudioWarnings(Test.Capture) ==
			std::vector<std::string>{std::format("Scene '{}': its frames of 1.5 seconds are longer than the 1 second "
												 "that a game is heard in at most, so the game plays no sound.",
				Other->GetName())});
	}

	TEST_CASE("The time of a game beyond 2^62 samples is counted as 2^62, at which a sound begun before it has ended")
	{
		const FAudioTest Test;
		WAudioSourceComponent* const Source = Test.AddSource(MakeSteadyTestSound(2000));
		Test.BeginPlay(1.0e300);

		Test.Scene->StepFrame();
		CHECK_FALSE(Source->IsPlaying());
		Source->Play();
		Test.Scene->StepFrame();

		// From 2^62 samples on, time no longer passes for the sound of a game.
		CHECK(Source->IsPlaying());
		CHECK(Test.Engine->GetMixedSampleCount() == 0);
	}
}
