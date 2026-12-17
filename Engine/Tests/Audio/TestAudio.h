#pragma once

#include "CoreMinimal.h"

#include "Audio/AudioAdvance.h"
#include "Audio/AudioEngine.h"
#include "Audio/AudioListenerComponent.h"
#include "Audio/AudioSourceComponent.h"
#include "Audio/Sound.h"
#include "Logging/LogMessage.h"
#include "Math/Quat.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Object/ObjectGlobals.h"
#include "Scene/Entity.h"
#include "Scene/PlayServices.h"
#include "Scene/Scene.h"
#include "Scene/TestSceneObjects.h"
#include "TestSupport/ScopedLogCapture.h"

#include <doctest/doctest.h>

#include <cstddef>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

// What the tests of the sound of games share (D-129): sounds made of samples that a test chooses, and a scene that
// plays with an audio engine without a device, whose mix a test reads back.

/** The length of a frame in the tests of audio: a sixtieth of a second, which the engine mixes as 800 samples. */
inline constexpr double TestAudioFrameSeconds = 1.0 / 60.0;

/** How many samples of the engine a frame of the tests of audio is. */
inline constexpr int32 TestAudioFrameSamples = 800;

/** Returns a sound of the given samples, which nothing keeps alive yet, and which the test expects to be valid. */
inline WSound* MakeTestSound(std::vector<float> Samples, int32 SampleRate = FAudioEngine::SampleRate)
{
	WSound* const Sound = NewObject<WSound>();
	std::string Error;
	const bool bIsSet = Sound->SetSamples(1, SampleRate, std::move(Samples), Error);
	INFO("Error: ", Error);
	REQUIRE(bIsSet);
	return Sound;
}

/** Returns a sound of one channel, at the engine's rate, whose every sample is the same. */
inline WSound* MakeSteadyTestSound(int32 FrameCount, float Sample = 0.5f)
{
	return MakeTestSound(std::vector<float>(static_cast<std::size_t>(FrameCount), Sample));
}

/**
 * Returns the samples of a sound that rises by a step in every sample, 1/4096 the first, so that a sample that comes
 * out one place late or early shows. Every one is exact in single precision, and so is half of it.
 */
inline std::vector<float> MakeTestRamp(int32 FrameCount)
{
	std::vector<float> Samples;
	for (int32 Frame = 0; Frame < FrameCount; ++Frame)
	{
		Samples.push_back(static_cast<float>(Frame + 1) / 4096.0f);
	}
	return Samples;
}

/** Returns one channel of a mix: 0 for the left, 1 for the right. */
inline std::vector<float> GetTestChannel(std::span<const float> Mix, int32 Channel)
{
	std::vector<float> Samples;
	for (std::size_t Index = static_cast<std::size_t>(Channel); Index < Mix.size(); Index += FAudioEngine::ChannelCount)
	{
		Samples.push_back(Mix[Index]);
	}
	return Samples;
}

/** Returns how many samples of a channel are louder than a hundredth: those in which a test sound is heard. */
inline int32 CountHeardTestSamples(const std::vector<float>& Samples)
{
	int32 Count = 0;
	for (const float Sample : Samples)
	{
		if (Sample > 0.01f || Sample < -0.01f)
		{
			++Count;
		}
	}
	return Count;
}

/** Returns the texts of the warnings that were logged to LogAudio, in order. */
inline std::vector<std::string> GetAudioWarnings(const FScopedLogCapture& Capture)
{
	std::vector<std::string> Texts;
	for (const FLogMessage& Message : Capture.GetMessages())
	{
		if (Message.Category == "LogAudio" && Message.Verbosity == ELogVerbosity::Warning)
		{
			Texts.push_back(Message.Text);
		}
	}
	return Texts;
}

/** Puts an entity at another place, relative to its parent. */
inline void PutTestEntityAt(WEntity& Entity, const FVector& Location)
{
	FTransform Transform = Entity.GetRelativeTransform();
	Transform.Location = Location;
	Entity.SetRelativeTransform(Transform);
}

/** Adds an entity called Ears at a place, turned as it is given, with an audio listener. */
inline WAudioListenerComponent* AddTestListener(
	WScene& Scene, const FVector& Location = FVector(0.0), const FQuat& Rotation = FQuat(1.0f, 0.0f, 0.0f, 0.0f))
{
	WEntity* const Entity = Scene.CreateEntity("Ears");
	REQUIRE(Entity != nullptr);
	FTransform Transform = Entity->GetRelativeTransform();
	Transform.Location = Location;
	Transform.Rotation = Rotation;
	Entity->SetRelativeTransform(Transform);
	WAudioListenerComponent* const Listener = Entity->AddComponent<WAudioListenerComponent>();
	REQUIRE(Listener != nullptr);
	return Listener;
}

/** Adds an entity called Bell at a place, with an audio source of a sound, which plays it when it begins. */
inline WAudioSourceComponent* AddTestSource(WScene& Scene, WSound* Sound, const FVector& Location = FVector(0.0))
{
	WEntity* const Entity = Scene.CreateEntity("Bell");
	REQUIRE(Entity != nullptr);
	PutTestEntityAt(*Entity, Location);
	WAudioSourceComponent* const Source = Entity->AddComponent<WAudioSourceComponent>();
	REQUIRE(Source != nullptr);
	Source->Sound = Sound;
	return Source;
}

/**
 * A test of the sound of a game: the log, a scene emptied for the test, and an audio engine without a device, made
 * before the scene so that it outlives the game. A scene that a test makes beside it is declared after it, for the same
 * reason.
 */
struct FAudioTest
{
	/** @param Advance What lets time pass for the engine: by default the frames of the game that it is given. */
	explicit FAudioTest(EAudioAdvance Advance = EAudioAdvance::ByGameFrames)
		: Engine(FAudioEngine::CreateOffline(Advance))
	{
	}

	const FScopedLogCapture Capture;
	const FScopedSceneTest SceneTest;
	const std::unique_ptr<FAudioEngine> Engine;
	const FScopedTestScene Scene;

	/** Adds an audio listener to the scene; see AddTestListener. */
	WAudioListenerComponent* AddListener(
		const FVector& Location = FVector(0.0), const FQuat& Rotation = FQuat(1.0f, 0.0f, 0.0f, 0.0f)) const
	{
		return AddTestListener(*Scene.Get(), Location, Rotation);
	}

	/** Adds an audio source to the scene; see AddTestSource. */
	WAudioSourceComponent* AddSource(WSound* Sound, const FVector& Location = FVector(0.0)) const
	{
		return AddTestSource(*Scene.Get(), Sound, Location);
	}

	/** Returns what a game is given to be heard through the test's engine. */
	FPlayServices MakeServices() const
	{
		FPlayServices Services;
		Services.Audio = Engine.get();
		return Services;
	}

	/** Begins the game of the scene, heard through the test's engine, in frames of a sixtieth of a second. */
	void BeginPlay(double FrameSeconds = TestAudioFrameSeconds) const
	{
		Scene->BeginPlay(FrameSeconds, MakeServices());
	}

	/** Plays a frame of the game, and returns its mix. */
	std::span<const float> StepFrame() const
	{
		Scene->StepFrame();
		return Engine->GetRecentMix();
	}

	/** Returns the left channel of the last frame's mix. */
	std::vector<float> GetLeft() const
	{
		return GetTestChannel(Engine->GetRecentMix(), 0);
	}

	/** Returns the right channel of the last frame's mix. */
	std::vector<float> GetRight() const
	{
		return GetTestChannel(Engine->GetRecentMix(), 1);
	}
};
