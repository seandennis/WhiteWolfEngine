#include "Audio/AudioListenerComponent.h"

#include "Audio/AudioSourceComponent.h"
#include "Audio/TestAudio.h"
#include "Math/Quat.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/TestSceneObjects.h"

#include <doctest/doctest.h>
#include <glm/gtc/quaternion.hpp>
#include <glm/trigonometric.hpp>

#include <cmath>
#include <cstddef>
#include <format>
#include <string>
#include <vector>

namespace
{
	/** The gain of miniaudio's panning in the channel on the far side of a sound: a fifth. */
	constexpr float FarSideGain = 0.2f;

	/** Returns samples that are all the same. */
	std::vector<float> Steady(std::size_t Count, float Sample)
	{
		return std::vector<float>(Count, Sample);
	}

	/** Returns the samples of a channel from the second on: those after the one in which a new gain comes in. */
	std::vector<float> FromSecond(const std::vector<float>& Samples)
	{
		return std::vector<float>(Samples.begin() + 1, Samples.end());
	}

	/**
	 * Returns how many samples are not Expected to within a millionth of it. For the first sample of every part of a
	 * frame that it processes, miniaudio works the gain out again as the gain before plus the change to the gain, in
	 * single precision, which can leave the sample off in its last bits where the gain is not a power of two.
	 */
	int32 CountOtherSamples(const std::vector<float>& Samples, float Expected)
	{
		int32 Count = 0;
		for (const float Sample : Samples)
		{
			if (!(std::abs(Sample - Expected) <= 1.0e-6f * Expected))
			{
				++Count;
			}
		}
		return Count;
	}

	/**
	 * Plays a game in which a listener and a sound a metre to its right are both at a place, and returns the mix of
	 * its second frame, both channels.
	 */
	std::vector<float> MixBesideListener(const FVector& Place)
	{
		const FAudioTest Test;
		Test.AddListener(Place);
		Test.AddSource(MakeSteadyTestSound(48000), Place + FVector(1.0, 0.0, 0.0));
		Test.BeginPlay();
		Test.StepFrame();
		Test.StepFrame();
		CHECK(GetAudioWarnings(Test.Capture).empty());
		return std::vector<float>(Test.Engine->GetRecentMix().begin(), Test.Engine->GetRecentMix().end());
	}
}

TEST_SUITE("WAudioListenerComponent")
{
	TEST_CASE("A sound to the right of the listener is louder on the right, from the frame after it is put there")
	{
		const FAudioTest Test;
		Test.AddListener();
		WAudioSourceComponent* const Source = Test.AddSource(MakeSteadyTestSound(48000));
		Test.BeginPlay();
		Test.StepFrame();
		CHECK(Test.GetLeft() == Steady(800, 0.5f));

		PutTestEntityAt(*Source->GetOwner(), FVector(1.0, 0.0, 0.0));
		Test.StepFrame();

		// miniaudio's panning: the whole in the channel of the side that the sound is on and a fifth in the other, from
		// the second sample of the frame in which it moved.
		CHECK(Test.GetLeft()[0] == 0.5f);
		CHECK(CountOtherSamples(FromSecond(Test.GetLeft()), 0.5f * FarSideGain) == 0);
		CHECK(FromSecond(Test.GetRight()) == Steady(799, 0.5f));
		Test.StepFrame();
		CHECK(CountOtherSamples(Test.GetLeft(), 0.5f * FarSideGain) == 0);
		CHECK(Test.GetRight() == Steady(800, 0.5f));
	}

	TEST_CASE("A sound twice as far away is half as loud, and the listener's scale changes nothing")
	{
		const FAudioTest Test;
		const WAudioListenerComponent* const Listener = Test.AddListener();
		FTransform Transform = Listener->GetOwner()->GetRelativeTransform();
		Transform.Scale = FVector3f(4.0f);
		Listener->GetOwner()->SetRelativeTransform(Transform);
		Test.AddSource(MakeSteadyTestSound(48000), FVector(2.0, 0.0, 0.0));
		Test.BeginPlay();

		Test.StepFrame();

		// The inverse distance rule, beyond a metre: a metre more is half as loud. miniaudio's own sums with the place
		// of a listener would be a part in ten thousand off (D-129).
		CHECK(CountOtherSamples(Test.GetLeft(), 0.5f * 0.5f * FarSideGain) == 0);
		CHECK(Test.GetRight() == Steady(800, 0.5f * 0.5f));
	}

	TEST_CASE("A game is heard the same at the world origin, a thousand kilometres from it and ten billion")
	{
		const std::vector<float> AtOrigin = MixBesideListener(FVector(0.0));

		CHECK(CountOtherSamples(GetTestChannel(AtOrigin, 0), 0.5f * FarSideGain) == 0);
		CHECK(GetTestChannel(AtOrigin, 1) == Steady(800, 0.5f));
		// Sample for sample the same, as the place from the listener is.
		CHECK(MixBesideListener(FVector(1.0e6, 0.0, -1.0e6)) == AtOrigin);
		CHECK(MixBesideListener(FVector(1.0e13, 1.0e13, 1.0e13)) == AtOrigin);
	}

	TEST_CASE("A listener turned to face along +X hears a sound that lies along -Z on its left")
	{
		const FAudioTest Test;
		Test.AddListener(FVector(0.0), glm::angleAxis(glm::radians(-90.0f), FVector3f(0.0f, 1.0f, 0.0f)));
		Test.AddSource(MakeSteadyTestSound(48000), FVector(0.0, 0.0, -1.0));
		Test.BeginPlay();

		Test.StepFrame();

		// Turned by a rotation in single precision, which is not exactly a quarter of a turn.
		const std::vector<float> Left = Test.GetLeft();
		const std::vector<float> Right = Test.GetRight();
		REQUIRE(Left.size() == 800);
		for (std::size_t Index = 0; Index < Left.size(); Index += 100)
		{
			CAPTURE(Index);
			CHECK(Left[Index] == doctest::Approx(0.5).epsilon(1.0e-5));
			CHECK(Right[Index] == doctest::Approx(0.5 * FarSideGain).epsilon(1.0e-4));
		}
	}

	TEST_CASE("Without a listener the sounds of a game are silent, which is warned of once, and play all the same")
	{
		const FAudioTest Test;
		const WAudioSourceComponent* const Source = Test.AddSource(MakeSteadyTestSound(48000));
		Test.BeginPlay();

		Test.StepFrame();
		Test.StepFrame();

		CHECK(Source->IsPlaying());
		CHECK(Test.GetLeft() == Steady(800, 0.0f));
		CHECK(Test.GetRight() == Steady(800, 0.0f));
		CHECK(GetAudioWarnings(Test.Capture) ==
			std::vector<std::string>{
				std::format("Scene '{}': no audio listener has begun play, so the sounds of the game are silent.",
					Test.Scene->GetName())});
	}

	TEST_CASE("With two listeners the first in the order of the scene listens, and the other is warned of once")
	{
		const FAudioTest Test;
		Test.AddListener();
		const WAudioListenerComponent* const Second =
			Test.AddListener(FVector(5.0, 0.0, 0.0), glm::angleAxis(glm::radians(180.0f), FVector3f(0.0f, 1.0f, 0.0f)));
		Test.AddSource(MakeSteadyTestSound(48000), FVector(1.0, 0.0, 0.0));
		Test.BeginPlay();

		Test.StepFrame();
		Test.StepFrame();

		CHECK(CountOtherSamples(Test.GetLeft(), 0.5f * FarSideGain) == 0);
		CHECK(Test.GetRight() == Steady(800, 0.5f));
		CHECK(GetAudioWarnings(Test.Capture) ==
			std::vector<std::string>{std::format("Entity 'Ears', WAudioListenerComponent {}: another audio listener "
												 "comes before it in the scene, so it does not listen.",
				Second->GetId())});
	}

	TEST_CASE("A listener added during a game listens from the frame in which it begins")
	{
		const FAudioTest Test;
		Test.AddSource(MakeSteadyTestSound(48000));
		Test.BeginPlay();
		Test.StepFrame();
		CHECK(Test.GetLeft() == Steady(800, 0.0f));

		Test.AddListener();
		Test.StepFrame();

		CHECK(Test.GetLeft() == Steady(800, 0.5f));
	}

	TEST_CASE("A listener added in a tick does not listen in that frame, as it begins play in the next")
	{
		const FAudioTest Test;
		Test.AddSource(MakeSteadyTestSound(48000));
		WEntity* const Player = Test.Scene->CreateEntity("Player");
		REQUIRE(Player != nullptr);
		REQUIRE(Player->AddComponent<WTestPlayComponent>() != nullptr);
		FTestComponentStats::Get().OnTick = [&Test](WTestComponent& Component)
		{
			if (Component.GetScene()->GetPlayedFrameCount() == 1)
			{
				Test.AddListener();
			}
		};
		Test.BeginPlay();

		// The listener is there in the first frame, and has begun play in the second.
		Test.StepFrame();
		CHECK(Test.GetLeft() == Steady(800, 0.0f));
		Test.StepFrame();
		CHECK(Test.GetLeft() == Steady(800, 0.5f));
		const std::vector<std::string> Warnings = GetAudioWarnings(Test.Capture);
		CHECK(Warnings ==
			std::vector<std::string>{
				std::format("Scene '{}': no audio listener has begun play, so the sounds of the game are silent.",
					Test.Scene->GetName())});
	}

	TEST_CASE("A sound whose place from the listener cannot be told in single precision is silent, and warned of once")
	{
		const FAudioTest Test;
		Test.AddListener();
		const WAudioSourceComponent* const Source =
			Test.AddSource(MakeSteadyTestSound(48000), FVector(1.0e300, 0.0, 0.0));
		Test.BeginPlay();

		Test.StepFrame();
		Test.StepFrame();

		CHECK(Source->IsPlaying());
		CHECK(Test.GetLeft() == Steady(800, 0.0f));
		CHECK(GetAudioWarnings(Test.Capture) ==
			std::vector<std::string>{std::format("Entity 'Bell', WAudioSourceComponent {}: its place from the audio "
												 "listener is not finite, so its sound is silent.",
				Source->GetId())});
	}
}
