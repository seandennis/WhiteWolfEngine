#include "Audio/AudioSourceComponent.h"

#include "Audio/AudioAdvance.h"
#include "Audio/AudioEngine.h"
#include "Audio/Sound.h"
#include "Audio/TestAudio.h"
#include "Object/Class.h"
#include "Object/ObjectGlobals.h"
#include "Object/WeakObjectPtr.h"
#include "Reflection/Function.h"
#include "Reflection/FunctionFlags.h"
#include "Reflection/Property.h"
#include "Reflection/PropertyFlags.h"
#include "Scene/Entity.h"
#include "Scene/PlayServices.h"
#include "Scene/Scene.h"
#include "Scene/TestSceneObjects.h"
#include "TestSupport/ScopedLogCapture.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <format>
#include <initializer_list>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace
{
	/** Returns samples that are all the same. */
	std::vector<float> Steady(std::size_t Count, float Sample)
	{
		return std::vector<float>(Count, Sample);
	}

	/** Returns a part of samples, from First, Count of them. */
	std::vector<float> Part(const std::vector<float>& Samples, std::size_t First, std::size_t Count)
	{
		const auto Begin = Samples.begin() + static_cast<std::ptrdiff_t>(First);
		return std::vector<float>(Begin, Begin + static_cast<std::ptrdiff_t>(Count));
	}

	/** How the tests of the pace of a game's sound let time pass for its engine. */
	enum class ETestMixPace : uint8
	{
		ByFrames,
		SlowerByTheTest,
		Never,
		NoEngine,
	};

	/**
	 * Plays the same game at a pace of mixing, and returns whether its two sources play after each of its six frames,
	 * as "TF": one of 2500 samples, and one of 1000 that loops until looping is turned off before the third frame.
	 */
	std::vector<std::string> WatchSources(ETestMixPace Pace)
	{
		std::unique_ptr<FAudioEngine> Engine;
		if (Pace != ETestMixPace::NoEngine)
		{
			Engine = FAudioEngine::CreateOffline(
				Pace == ETestMixPace::ByFrames ? EAudioAdvance::ByGameFrames : EAudioAdvance::ByOwner);
		}
		const FScopedTestScene Scene;
		AddTestListener(*Scene.Get());
		WAudioSourceComponent* const Short = AddTestSource(*Scene.Get(), MakeSteadyTestSound(2500));
		WAudioSourceComponent* const Looping = AddTestSource(*Scene.Get(), MakeSteadyTestSound(1000));
		Looping->bLoop = true;
		FPlayServices Services;
		Services.Audio = Engine.get();
		Scene->BeginPlay(TestAudioFrameSeconds, Services);

		std::vector<std::string> Watched;
		for (int32 Frame = 1; Frame <= 6; ++Frame)
		{
			if (Frame == 3)
			{
				Looping->bLoop = false;
			}
			Scene->StepFrame();
			if (Pace == ETestMixPace::SlowerByTheTest)
			{
				Engine->AdvanceOffline(300);
			}
			Watched.push_back(std::format("{}{}", Short->IsPlaying() ? 'T' : 'F', Looping->IsPlaying() ? 'T' : 'F'));
		}
		return Watched;
	}
}

TEST_SUITE("WAudioSourceComponent")
{
	TEST_CASE("A sound that plays on begin is heard from the first sample of the first frame, sample for sample")
	{
		const FAudioTest Test;
		const std::vector<float> Ramp = MakeTestRamp(2000);
		Test.AddListener();
		const WAudioSourceComponent* const Source = Test.AddSource(MakeTestSound(Ramp));

		Test.BeginPlay();
		CHECK(Source->IsPlaying());
		Test.StepFrame();

		// At the listener a sound of one channel is heard whole in both, and miniaudio changes no sample of it.
		CHECK(Test.GetLeft() == Part(Ramp, 0, 800));
		CHECK(Test.GetRight() == Part(Ramp, 0, 800));
		Test.StepFrame();
		CHECK(Test.GetLeft() == Part(Ramp, 800, 800));
		CHECK(Test.GetRight() == Part(Ramp, 800, 800));
		CHECK(Test.Engine->GetSoundCount() == 1);
		CHECK(GetAudioWarnings(Test.Capture).empty());
	}

	TEST_CASE("A volume of one half halves the sound from the frame in which it is set")
	{
		const FAudioTest Test;
		Test.AddListener();
		WAudioSourceComponent* const Source = Test.AddSource(MakeSteadyTestSound(4000));
		Test.BeginPlay();
		Test.StepFrame();
		CHECK(Test.GetLeft() == Steady(800, 0.5f));

		Source->Volume = 0.5f;
		Test.StepFrame();

		CHECK(Test.GetLeft() == Steady(800, 0.25f));
		CHECK(Test.GetRight() == Steady(800, 0.25f));
	}

	TEST_CASE("A volume set in a tick is heard from the first sample of that frame")
	{
		const FAudioTest Test;
		Test.AddListener();
		WAudioSourceComponent* const Source = Test.AddSource(MakeSteadyTestSound(4000));
		WEntity* const Player = Test.Scene->CreateEntity("Player");
		REQUIRE(Player != nullptr);
		REQUIRE(Player->AddComponent<WTestPlayComponent>() != nullptr);
		FTestComponentStats::Get().OnTick = [Source](WTestComponent& Component)
		{
			if (Component.GetScene()->GetPlayedFrameCount() == 2)
			{
				Source->Volume = 0.5f;
			}
		};
		Test.BeginPlay();
		Test.StepFrame();
		CHECK(Test.GetLeft() == Steady(800, 0.5f));

		Test.StepFrame();

		CHECK(Test.GetLeft() == Steady(800, 0.25f));
		CHECK(Test.GetRight() == Steady(800, 0.25f));
	}

	TEST_CASE("A volume that is not a number of zero or more makes the sound silent, and is warned of once")
	{
		const FAudioTest Test;
		Test.AddListener();
		WAudioSourceComponent* const Source = Test.AddSource(MakeSteadyTestSound(4000));
		Source->Volume = -1.0f;
		Test.BeginPlay();

		Test.StepFrame();
		CHECK(Test.GetLeft() == Steady(800, 0.0f));
		Source->Volume = std::numeric_limits<float>::quiet_NaN();
		Test.StepFrame();
		CHECK(Test.GetLeft() == Steady(800, 0.0f));
		CHECK(Source->IsPlaying());
		Source->Volume = 1.0f;
		Test.StepFrame();
		CHECK(Test.GetLeft() == Steady(800, 0.5f));

		CHECK(GetAudioWarnings(Test.Capture) ==
			std::vector<std::string>{
				std::format("Entity 'Bell', WAudioSourceComponent {}: the volume -1 is not a finite "
							"number of zero or more, so its sound is silent.",
					Source->GetId())});
	}

	TEST_CASE("A sound at 24 kHz is heard for twice as many samples of the engine as it has")
	{
		const FAudioTest Test;
		Test.AddListener();
		const WAudioSourceComponent* const Source =
			Test.AddSource(MakeTestSound(Steady(1200, 0.5f), FAudioEngine::SampleRate / 2));
		Test.BeginPlay();

		int32 HeardCount = 0;
		std::vector<bool> Playing;
		for (int32 Frame = 0; Frame < 4; ++Frame)
		{
			Test.StepFrame();
			HeardCount += CountHeardTestSamples(Test.GetLeft());
			Playing.push_back(Source->IsPlaying());
		}

		// A sound at another rate than the engine's goes through miniaudio's resampler, which may lose a sample or two
		// at its ends; its length in the frames is exact.
		CHECK(HeardCount >= 2398);
		CHECK(HeardCount <= 2400);
		CHECK(Playing == std::vector<bool>{true, true, false, false});
	}

	TEST_CASE("A sound shorter than a sample of the engine lasts one, also where its looping is turned off")
	{
		const FAudioTest Test;
		Test.AddListener();
		// A frame at the highest rate that a sound can have is an eighth of a sample of the engine.
		const WAudioSourceComponent* const Once = Test.AddSource(MakeTestSound({0.5f}, WSound::MaxSampleRate));
		WAudioSourceComponent* const Looping = Test.AddSource(MakeTestSound({0.5f}, WSound::MaxSampleRate));
		Looping->bLoop = true;
		Test.BeginPlay();
		CHECK(Once->IsPlaying());

		Test.StepFrame();
		CHECK_FALSE(Once->IsPlaying());
		CHECK(Looping->IsPlaying());
		Looping->bLoop = false;
		Test.StepFrame();
		CHECK_FALSE(Looping->IsPlaying());
		CHECK(GetAudioWarnings(Test.Capture).empty());
	}

	TEST_CASE("A sound that does not loop ends in the frame in which its length has passed, and is silent from there")
	{
		const FAudioTest Test;
		Test.AddListener();
		const WAudioSourceComponent* const Source = Test.AddSource(MakeSteadyTestSound(2000));
		Test.BeginPlay();

		Test.StepFrame();
		Test.StepFrame();
		CHECK(Source->IsPlaying());
		CHECK(Test.GetLeft() == Steady(800, 0.5f));
		Test.StepFrame();

		CHECK_FALSE(Source->IsPlaying());
		std::vector<float> Expected = Steady(800, 0.0f);
		std::fill_n(Expected.begin(), 400, 0.5f);
		CHECK(Test.GetLeft() == Expected);
		CHECK(Test.Engine->GetSoundCount() == 0);
		Test.StepFrame();
		CHECK(Test.GetLeft() == Steady(800, 0.0f));
	}

	TEST_CASE("A looping sound begins again from its first sample at its end, and plays until it is stopped")
	{
		const FAudioTest Test;
		const std::vector<float> Ramp = MakeTestRamp(2000);
		Test.AddListener();
		WAudioSourceComponent* const Source = Test.AddSource(MakeTestSound(Ramp));
		Source->bLoop = true;
		Test.BeginPlay();

		Test.StepFrame();
		Test.StepFrame();
		Test.StepFrame();

		std::vector<float> Expected = Part(Ramp, 1600, 400);
		const std::vector<float> Again = Part(Ramp, 0, 400);
		Expected.insert(Expected.end(), Again.begin(), Again.end());
		CHECK(Test.GetLeft() == Expected);
		// Ten frames later, four passes later, the frame is heard as it was.
		for (int32 Frame = 0; Frame < 10; ++Frame)
		{
			Test.StepFrame();
		}
		CHECK(Source->IsPlaying());
		CHECK(Test.GetLeft() == Expected);
	}

	TEST_CASE("Turning looping off lets the pass that is heard play to its end, and no other after it")
	{
		const FAudioTest Test;
		Test.AddListener();
		WAudioSourceComponent* const Source = Test.AddSource(MakeSteadyTestSound(2000));
		Source->bLoop = true;
		Test.BeginPlay();
		Test.StepFrame();
		Test.StepFrame();
		Test.StepFrame();

		// The second pass began at sample 2000 of the game, and so ends at 4000, the end of the fifth frame.
		Source->bLoop = false;
		Test.StepFrame();
		CHECK(Source->IsPlaying());
		Test.StepFrame();
		CHECK_FALSE(Source->IsPlaying());
		CHECK(Test.GetLeft() == Steady(800, 0.5f));
		Test.StepFrame();
		CHECK(Test.GetLeft() == Steady(800, 0.0f));
	}

	TEST_CASE("Turning looping on while a sound plays lets it begin again from its first sample at its end")
	{
		const FAudioTest Test;
		const std::vector<float> Ramp = MakeTestRamp(1000);
		Test.AddListener();
		WAudioSourceComponent* const Source = Test.AddSource(MakeTestSound(Ramp));
		Test.BeginPlay();
		Test.StepFrame();

		Source->bLoop = true;
		Test.StepFrame();

		std::vector<float> Expected = Part(Ramp, 800, 200);
		const std::vector<float> Again = Part(Ramp, 0, 600);
		Expected.insert(Expected.end(), Again.begin(), Again.end());
		CHECK(Test.GetLeft() == Expected);
		Test.StepFrame();
		CHECK(Source->IsPlaying());
		CHECK(Test.GetLeft()[400] == Ramp[0]);
	}

	TEST_CASE("Stop silences a sound at once, and Play begins it again from its first sample")
	{
		const FAudioTest Test;
		const std::vector<float> Ramp = MakeTestRamp(3000);
		Test.AddListener();
		WAudioSourceComponent* const Source = Test.AddSource(MakeTestSound(Ramp));
		Test.BeginPlay();
		Test.StepFrame();

		Source->Stop();
		CHECK_FALSE(Source->IsPlaying());
		CHECK(Test.Engine->GetSoundCount() == 0);
		Test.StepFrame();
		CHECK(Test.GetLeft() == Steady(800, 0.0f));

		Source->Play();
		CHECK(Source->IsPlaying());
		Test.StepFrame();
		CHECK(Test.GetLeft() == Part(Ramp, 0, 800));

		// Played while it plays, the sound begins again too.
		Source->Play();
		Test.StepFrame();
		CHECK(Test.GetLeft() == Part(Ramp, 0, 800));
		CHECK(Test.Engine->GetSoundCount() == 1);
	}

	TEST_CASE("A sound played in a tick is heard from the first sample of that frame")
	{
		const FAudioTest Test;
		const std::vector<float> Ramp = MakeTestRamp(2000);
		Test.AddListener();
		WAudioSourceComponent* const Source = Test.AddSource(MakeTestSound(Ramp));
		Source->bPlayOnBegin = false;
		WEntity* const Player = Test.Scene->CreateEntity("Player");
		REQUIRE(Player != nullptr);
		REQUIRE(Player->AddComponent<WTestPlayComponent>() != nullptr);
		FTestComponentStats::Get().OnTick = [Source](WTestComponent& Component)
		{
			if (Component.GetScene()->GetPlayedFrameCount() == 2)
			{
				Source->Play();
			}
		};
		Test.BeginPlay();

		Test.StepFrame();
		CHECK_FALSE(Source->IsPlaying());
		CHECK(Test.GetLeft() == Steady(800, 0.0f));
		Test.StepFrame();

		CHECK(Source->IsPlaying());
		CHECK(Test.GetLeft() == Part(Ramp, 0, 800));
		// Begun at sample 800 of the game, it ends at 2800, in the fourth frame, which ends at 3200.
		Test.StepFrame();
		CHECK(Source->IsPlaying());
		Test.StepFrame();
		CHECK_FALSE(Source->IsPlaying());
		std::vector<float> Expected = Steady(800, 0.0f);
		std::copy_n(Ramp.begin() + 1600, 400, Expected.begin());
		CHECK(Test.GetLeft() == Expected);
	}

	TEST_CASE("Samples that a sound is given while it plays are heard when it is played next")
	{
		const FAudioTest Test;
		const std::vector<float> Ramp = MakeTestRamp(3000);
		Test.AddListener();
		WAudioSourceComponent* const Source = Test.AddSource(MakeTestSound(Ramp));
		Test.BeginPlay();
		Test.StepFrame();

		std::string Error;
		REQUIRE(Source->Sound->SetSamples(1, FAudioEngine::SampleRate, Steady(500, 0.75f), Error));
		Test.StepFrame();
		CHECK(Test.GetLeft() == Part(Ramp, 800, 800));
		CHECK(Source->IsPlaying());

		Source->Play();
		Test.StepFrame();
		std::vector<float> Expected = Steady(800, 0.0f);
		std::fill_n(Expected.begin(), 500, 0.75f);
		CHECK(Test.GetLeft() == Expected);
		CHECK_FALSE(Source->IsPlaying());
	}

	TEST_CASE("Whether a source plays is the same in every frame, whatever pace its engine mixes at, or none")
	{
		const FScopedSceneTest SceneTest;

		const std::vector<std::string> ByFrames = WatchSources(ETestMixPace::ByFrames);

		CHECK(ByFrames == std::vector<std::string>{"TT", "TT", "TF", "FF", "FF", "FF"});
		CHECK(WatchSources(ETestMixPace::SlowerByTheTest) == ByFrames);
		CHECK(WatchSources(ETestMixPace::Never) == ByFrames);
		CHECK(WatchSources(ETestMixPace::NoEngine) == ByFrames);
	}

	TEST_CASE("An engine that mixes a frame after its step hears a sound shorter than the frame whole")
	{
		// An engine that the test advances stands for one with a device, which mixes a frame after its step.
		const FAudioTest Test(EAudioAdvance::ByOwner);
		const std::vector<float> Ramp = MakeTestRamp(100);
		Test.AddListener();
		const WAudioSourceComponent* const Source = Test.AddSource(MakeTestSound(Ramp));
		Test.BeginPlay();

		Test.StepFrame();
		CHECK_FALSE(Source->IsPlaying());
		Test.Engine->AdvanceOffline(TestAudioFrameSamples);

		std::vector<float> Expected = Steady(800, 0.0f);
		std::ranges::copy(Ramp, Expected.begin());
		CHECK(Test.GetLeft() == Expected);
		CHECK(Test.GetRight() == Expected);
		CHECK(GetAudioWarnings(Test.Capture).empty());
	}

	TEST_CASE("An engine that mixes a frame after its step hears a sound to its last sample, and then lets it go")
	{
		const FAudioTest Test(EAudioAdvance::ByOwner);
		const std::vector<float> Ramp = MakeTestRamp(1600);
		Test.AddListener();
		const WAudioSourceComponent* const Source = Test.AddSource(MakeTestSound(Ramp));
		Test.BeginPlay();

		Test.StepFrame();
		Test.Engine->AdvanceOffline(TestAudioFrameSamples);
		CHECK(Test.GetLeft() == Part(Ramp, 0, 800));
		Test.StepFrame();
		CHECK_FALSE(Source->IsPlaying());
		Test.Engine->AdvanceOffline(TestAudioFrameSamples);
		CHECK(Test.GetLeft() == Part(Ramp, 800, 800));

		// The game counted its end at sample 1600 and lets go of it half a second later, at 25600, the end of frame 32.
		for (int32 Frame = 3; Frame <= 31; ++Frame)
		{
			Test.StepFrame();
			Test.Engine->AdvanceOffline(TestAudioFrameSamples);
		}
		CHECK(Test.GetLeft() == Steady(800, 0.0f));
		CHECK(Test.Engine->GetSoundCount() == 1);
		Test.StepFrame();
		CHECK(Test.Engine->GetSoundCount() == 0);
	}

	TEST_CASE("Frames stepped together before their engine mixes them lose nothing of a sound that ends in them")
	{
		const FAudioTest Test(EAudioAdvance::ByOwner);
		const std::vector<float> Ramp = MakeTestRamp(1600);
		Test.AddListener();
		Test.AddSource(MakeTestSound(Ramp));
		Test.BeginPlay();

		// As the editor's window plays several frames at once to catch up with the time, which its device mixes after.
		Test.StepFrame();
		Test.StepFrame();
		Test.StepFrame();
		Test.Engine->AdvanceOffline(3 * TestAudioFrameSamples);

		std::vector<float> Expected = Steady(2400, 0.0f);
		std::ranges::copy(Ramp, Expected.begin());
		CHECK(Test.GetLeft() == Expected);
	}

	TEST_CASE("A sound that ends while its engine is paused is let go of at once, and not heard once it is resumed")
	{
		const FAudioTest Test(EAudioAdvance::ByOwner);
		Test.AddListener();
		Test.AddSource(MakeSteadyTestSound(1600));
		// Ended in the first frame, before the engine is paused, and kept for the engine to mix its end.
		Test.AddSource(MakeSteadyTestSound(100));
		Test.BeginPlay();
		Test.StepFrame();
		Test.Engine->AdvanceOffline(TestAudioFrameSamples);
		CHECK(Test.Engine->GetSoundCount() == 2);

		// As a play session pauses an engine with a device, and Step Frame plays a frame meanwhile.
		Test.Engine->Pause();
		Test.StepFrame();
		CHECK(Test.Engine->GetSoundCount() == 0);
		Test.Engine->Resume();
		Test.Engine->AdvanceOffline(TestAudioFrameSamples);
		CHECK(Test.GetLeft() == Steady(800, 0.0f));
	}

	TEST_CASE("Stop, and the end of a source's play, silence its sound at once in an engine that mixes by itself")
	{
		const FAudioTest Test(EAudioAdvance::ByOwner);
		Test.AddListener();
		WAudioSourceComponent* const Stopped = Test.AddSource(MakeSteadyTestSound(1600, 0.5f));
		WAudioSourceComponent* const Destroyed = Test.AddSource(MakeSteadyTestSound(1600, 0.25f));
		Test.BeginPlay();
		Test.StepFrame();
		Test.Engine->AdvanceOffline(TestAudioFrameSamples);
		CHECK(Test.GetLeft() == Steady(800, 0.75f));

		Stopped->Stop();
		Destroyed->GetOwner()->Destroy();
		CHECK(Test.Engine->GetSoundCount() == 0);
		Test.StepFrame();
		Test.Engine->AdvanceOffline(TestAudioFrameSamples);
		CHECK(Test.GetLeft() == Steady(800, 0.0f));
	}

	TEST_CASE("A sound that has looped is let go of at once at the end of its pass, whoever mixes its engine")
	{
		const FAudioTest Test(EAudioAdvance::ByOwner);
		Test.AddListener();
		WAudioSourceComponent* const Source = Test.AddSource(MakeSteadyTestSound(1000));
		Source->bLoop = true;
		Test.BeginPlay();
		Test.StepFrame();
		Test.Engine->AdvanceOffline(TestAudioFrameSamples);
		Test.StepFrame();
		Test.Engine->AdvanceOffline(TestAudioFrameSamples);

		// The second pass began at sample 1000 and ends at 2000, in the third frame, by when miniaudio may have begun a
		// third, which is not to be heard.
		Source->bLoop = false;
		Test.StepFrame();

		CHECK_FALSE(Source->IsPlaying());
		CHECK(Test.Engine->GetSoundCount() == 0);
	}

	TEST_CASE("A game that ends, or is collected, lets go of the sounds whose end its engine has yet to mix")
	{
		const FAudioTest Test(EAudioAdvance::ByOwner);
		Test.AddListener();
		Test.AddSource(MakeSteadyTestSound(100));
		Test.BeginPlay();
		Test.StepFrame();
		REQUIRE(Test.Engine->GetSoundCount() == 1);
		Test.Scene->EndPlay();
		CHECK(Test.Engine->GetSoundCount() == 0);

		WScene* const Scene = NewObject<WScene>();
		Scene->AddToRoot();
		AddTestListener(*Scene);
		AddTestSource(*Scene, MakeSteadyTestSound(100));
		Scene->BeginPlay(TestAudioFrameSeconds, Test.MakeServices());
		Scene->StepFrame();
		// A check, not a requirement: a failure must not leave the scene in the root set.
		CHECK(Test.Engine->GetSoundCount() == 1);
		const TWeakObjectPtr<WScene> Played = Scene;
		Scene->RemoveFromRoot();
		CollectGarbage();

		CHECK_FALSE(Played.IsValid());
		CHECK(Test.Engine->GetSoundCount() == 0);
	}

	TEST_CASE("A source destroyed during a game lets go of its sound, and the end of the game lets go of every sound")
	{
		const FAudioTest Test;
		Test.AddListener();
		const WAudioSourceComponent* const Kept = Test.AddSource(MakeSteadyTestSound(48000, 0.5f));
		WAudioSourceComponent* const Destroyed = Test.AddSource(MakeSteadyTestSound(48000, 0.25f));
		Test.BeginPlay();
		Test.StepFrame();
		CHECK(Test.GetLeft() == Steady(800, 0.75f));
		CHECK(Test.Engine->GetSoundCount() == 2);

		Destroyed->GetOwner()->Destroy();
		CHECK(Test.Engine->GetSoundCount() == 1);
		Test.StepFrame();
		CHECK(Test.GetLeft() == Steady(800, 0.5f));
		CHECK(Kept->IsPlaying());

		Test.Scene->EndPlay();
		CHECK(Test.Engine->GetSoundCount() == 0);
		CHECK_FALSE(Kept->IsPlaying());
	}

	TEST_CASE("A scene that is collected while it plays lets go of its sounds, and leaves the engine as it was")
	{
		const FAudioTest Test;
		WScene* const Scene = NewObject<WScene>();
		Scene->AddToRoot();
		AddTestListener(*Scene);
		AddTestSource(*Scene, MakeSteadyTestSound(48000));
		Scene->BeginPlay(TestAudioFrameSeconds, Test.MakeServices());
		Scene->StepFrame();
		// A check, not a requirement: a failure must not leave the scene in the root set.
		CHECK(Test.Engine->GetSoundCount() == 1);
		const TWeakObjectPtr<WScene> Played = Scene;

		Scene->RemoveFromRoot();
		CollectGarbage();

		CHECK_FALSE(Played.IsValid());
		CHECK(Test.Engine->GetSoundCount() == 0);
		// No game has the engine now, and so another may.
		Test.BeginPlay();
		Test.StepFrame();
		CHECK(Test.GetLeft() == Steady(800, 0.0f));
	}

	TEST_CASE("A game that is given no audio engine plays its sources silently, keeps their time, and warns of nothing")
	{
		const FScopedLogCapture Capture;
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		const WAudioSourceComponent* const Source = AddTestSource(*Scene.Get(), MakeSteadyTestSound(1000));
		const WAudioSourceComponent* const Soundless = AddTestSource(*Scene.Get(), nullptr);
		Scene->BeginPlay();

		CHECK(Source->IsPlaying());
		Scene->StepFrame();
		CHECK(Source->IsPlaying());
		Scene->StepFrame();

		CHECK_FALSE(Source->IsPlaying());
		CHECK_FALSE(Soundless->IsPlaying());
		CHECK(GetAudioWarnings(Capture).empty());
	}

	TEST_CASE("A source without a sound, or with a sound without samples, plays nothing and is warned of once")
	{
		const FAudioTest Test;
		Test.AddListener();
		WAudioSourceComponent* const Soundless = Test.AddSource(nullptr);
		WAudioSourceComponent* const Empty = Test.AddSource(NewObject<WSound>());
		Test.BeginPlay();

		Test.StepFrame();
		Soundless->Play();
		Empty->Play();
		Test.StepFrame();

		CHECK_FALSE(Soundless->IsPlaying());
		CHECK_FALSE(Empty->IsPlaying());
		CHECK(Test.Engine->GetSoundCount() == 0);
		CHECK(Test.GetLeft() == Steady(800, 0.0f));
		CHECK(GetAudioWarnings(Test.Capture) ==
			std::vector<std::string>{
				std::format("Entity 'Bell', WAudioSourceComponent {}: there is no sound to play.", Soundless->GetId()),
				std::format(
					"Entity 'Bell', WAudioSourceComponent {}: the sound has no samples to play.", Empty->GetId())});
	}

	TEST_CASE("Play and Stop do nothing outside a game, where IsPlaying is false")
	{
		const FAudioTest Test;
		Test.AddListener();
		WAudioSourceComponent* const Source = Test.AddSource(MakeSteadyTestSound(48000));
		Source->bPlayOnBegin = false;

		Source->Play();
		CHECK_FALSE(Source->IsPlaying());
		Test.BeginPlay();
		CHECK_FALSE(Source->IsPlaying());
		Source->Play();
		Test.StepFrame();
		CHECK(Source->IsPlaying());
		Test.Scene->EndPlay();

		CHECK_FALSE(Source->IsPlaying());
		Source->Play();
		Source->Stop();
		CHECK_FALSE(Source->IsPlaying());
		CHECK(Test.Engine->GetSoundCount() == 0);
	}

	TEST_CASE("A source added during a game plays when it begins, at the start of the next frame")
	{
		const FAudioTest Test;
		const std::vector<float> Ramp = MakeTestRamp(2000);
		Test.AddListener();
		Test.BeginPlay();
		Test.StepFrame();

		const WAudioSourceComponent* const Source = Test.AddSource(MakeTestSound(Ramp));
		CHECK_FALSE(Source->IsPlaying());
		Test.StepFrame();

		CHECK(Source->IsPlaying());
		CHECK(Test.GetLeft() == Part(Ramp, 0, 800));
		// Begun at sample 800 of the game, it ends at 2800, in the fourth frame.
		Test.StepFrame();
		CHECK(Source->IsPlaying());
		Test.StepFrame();
		CHECK_FALSE(Source->IsPlaying());
	}

	TEST_CASE("The sound, volume and looping of a source are for scripts, as are Play, Stop and IsPlaying")
	{
		const WClass* const Class = WAudioSourceComponent::StaticClass();
		REQUIRE(Class->GetOwnProperties().size() == 4);

		for (const std::string_view Name : {"Sound", "Volume", "bLoop", "bPlayOnBegin"})
		{
			CAPTURE(Name);
			const FProperty* const Property = Class->FindProperty(Name);
			REQUIRE(Property != nullptr);
			CHECK(Property->GetCategory() == "Audio");
			CHECK(Property->HasAnyFlags(EPropertyFlags::BlueprintReadWrite));
			CHECK_FALSE(Property->HasAnyFlags(EPropertyFlags::BlueprintReadOnly | EPropertyFlags::Transient));
		}

		for (const std::string_view Name : {"Play", "Stop"})
		{
			CAPTURE(Name);
			const FFunction* const Function = Class->FindFunction(Name);
			REQUIRE(Function != nullptr);
			CHECK(Function->GetCategory() == "Audio");
			CHECK(Function->HasAnyFlags(EFunctionFlags::BlueprintCallable));
			CHECK_FALSE(Function->HasAnyFlags(EFunctionFlags::BlueprintPure | EFunctionFlags::Const));
			CHECK(Function->GetParameters().empty());
			CHECK(Function->GetReturnProperty() == nullptr);
		}
		const FFunction* const IsPlaying = Class->FindFunction("IsPlaying");
		REQUIRE(IsPlaying != nullptr);
		CHECK(IsPlaying->GetCategory() == "Audio");
		CHECK(IsPlaying->HasAnyFlags(EFunctionFlags::BlueprintPure));
		CHECK(IsPlaying->HasAnyFlags(EFunctionFlags::Const));
		CHECK_FALSE(IsPlaying->HasAnyFlags(EFunctionFlags::BlueprintCallable));
		CHECK(IsPlaying->GetParameters().empty());
		REQUIRE(IsPlaying->GetReturnProperty() != nullptr);
		CHECK(IsPlaying->GetReturnProperty()->GetTypeName() == "bool");
	}

	TEST_CASE("A new source plays its sound once, at full volume, when it begins")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;

		const WAudioSourceComponent* const Source = Scene->CreateEntity("Bell")->AddComponent<WAudioSourceComponent>();

		REQUIRE(Source != nullptr);
		CHECK(Source->Sound.Get() == nullptr);
		CHECK(Source->Volume == 1.0f);
		CHECK_FALSE(Source->bLoop);
		CHECK(Source->bPlayOnBegin);
	}
}
