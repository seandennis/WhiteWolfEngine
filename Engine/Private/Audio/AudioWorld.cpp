#include "Audio/AudioWorld.h"

#include "Audio/AudioEngine.h"
#include "Audio/AudioEngineImplementation.h"
#include "Audio/AudioListenerComponent.h"
#include "Audio/AudioSourceComponent.h"
#include "Audio/PlayingSound.h"
#include "Audio/Sound.h"
#include "Math/Quat.h"
#include "Object/Class.h"
#include "Scene/Component.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <format>
#include <string>
#include <utility>

namespace
{
	/** The most samples that a game time is counted as: 2^62, to which the length of any sound can still be added. */
	constexpr int64 MaxSampleCount = int64{1} << 62;

	bool IsFinite(const FVector3f& Vector)
	{
		return std::isfinite(Vector.x) && std::isfinite(Vector.y) && std::isfinite(Vector.z);
	}

	/**
	 * Returns how a warning names a component: "Entity 'Bell', WAudioSourceComponent 7", or
	 * "WAudioSourceComponent 7, which belongs to no entity".
	 */
	std::string DescribeComponent(const WComponent& Component)
	{
		const std::string& ClassName = Component.GetClass()->GetName();
		const WEntity* const Owner = Component.GetOwner();
		if (Owner == nullptr)
		{
			return std::format("{} {}, which belongs to no entity", ClassName, Component.GetId());
		}
		return std::format("Entity '{}', {} {}", Owner->GetName(), ClassName, Component.GetId());
	}
}

FAudioWorld::FAudioWorld(FAudioEngine* InEngine, const WScene& Scene, double FrameSeconds)
{
	if (InEngine == nullptr)
	{
		return;
	}
	if (FrameSeconds > MaxHeardFrameSeconds)
	{
		// A frame is mixed as a whole, and a game of such frames is not one that a person plays and listens to.
		WW_LOG(LogAudio,
			Warning,
			"Scene '{}': its frames of {} seconds are longer than the {} second that a game is heard in at most, "
			"so the game plays no sound.",
			Scene.GetName(),
			FrameSeconds,
			MaxHeardFrameSeconds);
		return;
	}

	FAudioEngine::FImplementation& EngineParts = *InEngine->Implementation;
	WW_CHECKF(!InEngine->IsAdvancedByGameFrames() || EngineParts.GameCount == 0,
		"Scene '{}' cannot play with an audio engine that the frames of another game advance already",
		Scene.GetName());
	++EngineParts.GameCount;
	Engine = InEngine;
}

FAudioWorld::~FAudioWorld()
{
	// The sounds go while the engine still counts the game as its own.
	Playbacks.clear();
	EndingSounds.clear();
	if (Engine != nullptr)
	{
		--Engine->Implementation->GameCount;
	}
}

void FAudioWorld::Play(WAudioSourceComponent& Source)
{
	// A sound that plays already is let go of at once, so that it begins again from its first sample.
	Playbacks.erase(Source.GetId());

	const WSound* const Sound = Source.Sound.Get();
	std::shared_ptr<const std::vector<float>> Samples = Sound != nullptr ? Sound->GetSharedSamples() : nullptr;
	if (Samples == nullptr)
	{
		if (Engine != nullptr)
		{
			WarnOnce(SoundlessSources,
				Source,
				Sound == nullptr ? "there is no sound to play" : "the sound has no samples to play");
		}
		return;
	}

	FPlayback Playback;
	Playback.Source = &Source;
	Playback.ChannelCount = Sound->GetChannelCount();
	Playback.SampleRate = Sound->GetSampleRate();
	const std::size_t FrameCount = Samples->size() / static_cast<std::size_t>(Playback.ChannelCount);
	const double EngineSamples =
		static_cast<double>(FrameCount) * FAudioEngine::SampleRate / static_cast<double>(Playback.SampleRate);
	// A few frames at a high rate can come to less than a sample of the engine, which is still something to play.
	Playback.Length = std::max<int64>(1, std::llround(EngineSamples));
	Playback.Samples = std::move(Samples);
	Playbacks.emplace(Source.GetId(), std::move(Playback));
}

void FAudioWorld::Stop(const WAudioSourceComponent& Source)
{
	Playbacks.erase(Source.GetId());
}

bool FAudioWorld::IsPlaying(const WAudioSourceComponent& Source) const
{
	return Playbacks.contains(Source.GetId());
}

void FAudioWorld::Step(const WScene& Scene)
{
	const int64 FrameEnd = ToSampleCount(Scene.GetPlayedSeconds());

	// Only a game that is heard looks for its listener, and so warns of its listeners.
	std::optional<FTransform> Listener;
	if (Engine != nullptr)
	{
		if (const WAudioListenerComponent* const Found = FindListener(Scene))
		{
			Listener = Found->GetOwner()->GetWorldTransform();
		}
	}

	// Steps 1 and 2.
	for (std::pair<const int64, FPlayback>& Entry : Playbacks)
	{
		FPlayback& Playback = Entry.second;
		const WAudioSourceComponent* const Source = Playback.Source.Get();
		// A source lets go of its sound as it ends play, which it does before it is destroyed or leaves its entity.
		WW_CHECKF(Source != nullptr, "The audio of a game kept a sound of the source {}, which left it", Entry.first);

		const bool bStarts = !Playback.StartSample.has_value();
		if (bStarts)
		{
			Playback.StartSample = PreviousFrameEnd;
			Playback.PassStart = PreviousFrameEnd;
			Playback.bIsLooping = Source->bLoop;
			if (Engine != nullptr)
			{
				Playback.Sound = std::make_unique<FPlayingSound>(
					*Engine, Playback.Samples, Playback.ChannelCount, Playback.SampleRate);
				Playback.Sound->SetLooping(Playback.bIsLooping);
			}
		}
		else if (Source->bLoop != Playback.bIsLooping)
		{
			if (!Source->bLoop)
			{
				// The pass that is being heard is played to its end, and none after it.
				Playback.PassStart = FindPassStart(Playback);
			}
			Playback.bIsLooping = Source->bLoop;
			if (Playback.Sound != nullptr)
			{
				Playback.Sound->SetLooping(Playback.bIsLooping);
			}
		}
		Playback.bHasLooped = Playback.bHasLooped || Playback.bIsLooping;

		if (Playback.Sound != nullptr)
		{
			// Before the start, so that the first samples are heard where the sound is, at the volume that it has.
			PlaceSound(Playback, *Source, Listener, Scene);
			if (bStarts)
			{
				Playback.Sound->Start();
			}
		}
	}

	// Step 3: the samples of the frame, which begins where the last one ended.
	if (Engine != nullptr && Engine->IsAdvancedByGameFrames())
	{
		Engine->AdvanceOffline(FrameEnd - PreviousFrameEnd);
	}

	// Step 4: by the samples that the frames have counted, never by what the engine says, which a device mixes ahead
	// of what it plays and behind the game. An engine that mixes by itself has yet to mix the end of a sound that ends
	// now, and a paused one would mix it after the game has gone on.
	const bool bKeepsEndings = Engine != nullptr && !Engine->IsAdvancedByGameFrames() && !Engine->IsPaused();
	std::erase_if(EndingSounds,
		[FrameEnd, bKeepsEndings](const FEndingSound& Ending)
		{ return !bKeepsEndings || FrameEnd >= Ending.ReleaseSample; });
	for (auto Entry = Playbacks.begin(); Entry != Playbacks.end();)
	{
		FPlayback& Playback = Entry->second;
		if (Playback.bIsLooping || FrameEnd < Playback.PassStart + Playback.Length)
		{
			++Entry;
			continue;
		}
		if (bKeepsEndings && !Playback.bHasLooped && Playback.Sound != nullptr)
		{
			EndingSounds.push_back(FEndingSound{FrameEnd + HeardToEndSampleCount, std::move(Playback.Sound)});
		}
		Entry = Playbacks.erase(Entry);
	}
	PreviousFrameEnd = FrameEnd;
}

int64 FAudioWorld::ToSampleCount(double Seconds)
{
	const double Samples = Seconds * FAudioEngine::SampleRate;
	if (!(Samples < static_cast<double>(MaxSampleCount)))
	{
		return MaxSampleCount;
	}
	return std::llround(Samples);
}

const WAudioListenerComponent* FAudioWorld::FindListener(const WScene& Scene)
{
	const WAudioListenerComponent* Found = nullptr;
	for (const WAudioListenerComponent* const Listener : Scene.GetComponents<WAudioListenerComponent>())
	{
		if (!Listener->HasBegunPlay())
		{
			continue;
		}
		if (Found == nullptr)
		{
			Found = Listener;
		}
		else
		{
			WarnOnce(IgnoredListeners,
				*Listener,
				"another audio listener comes before it in the scene, so it does not listen");
		}
	}
	return Found;
}

void FAudioWorld::PlaceSound(FPlayback& Playback,
	const WAudioSourceComponent& Source,
	const std::optional<FTransform>& Listener,
	const WScene& Scene)
{
	if (!Listener.has_value())
	{
		if (!bHasWarnedOfNoListener)
		{
			bHasWarnedOfNoListener = true;
			WW_LOG(LogAudio,
				Warning,
				"Scene '{}': no audio listener has begun play, so the sounds of the game are silent.",
				Scene.GetName());
		}
		Playback.Sound->SetVolume(0.0f);
		return;
	}

	const float Volume = ReadVolume(Source);
	const std::optional<FVector3f> Place = FindPlaceFromListener(Source, *Listener);
	if (!Place.has_value())
	{
		Playback.Sound->SetVolume(0.0f);
		return;
	}
	Playback.Sound->SetPosition(*Place);
	Playback.Sound->SetVolume(Volume);
}

float FAudioWorld::ReadVolume(const WAudioSourceComponent& Source)
{
	const float Volume = Source.Volume;
	if (std::isfinite(Volume) && Volume >= 0.0f)
	{
		return Volume;
	}
	WarnOnce(UnusableVolumes,
		Source,
		std::format("the volume {} is not a finite number of zero or more, so its sound is silent", Volume));
	return 0.0f;
}

std::optional<FVector3f> FAudioWorld::FindPlaceFromListener(
	const WAudioSourceComponent& Source, const FTransform& Listener)
{
	// In double precision until the place is measured from the listener, so that a sound is heard as exactly far from
	// the origin of the world as near it. The listener's scale does not change how far away a sound is.
	const FVector Offset = Source.GetOwner()->GetWorldLocation() - Listener.Location;
	const glm::dquat ToListener = glm::conjugate(glm::normalize(glm::dquat(Listener.Rotation)));
	const FVector3f Place(ToListener * Offset);
	if (IsFinite(Place))
	{
		return Place;
	}
	WarnOnce(UnplacedSources, Source, "its place from the audio listener is not finite, so its sound is silent");
	return std::nullopt;
}

int64 FAudioWorld::FindPassStart(const FPlayback& Playback) const
{
	// The last sample heard is the one before the frame that begins now; before any is heard, the pass is the first.
	const int64 Start = *Playback.StartSample;
	const int64 HeardCount = PreviousFrameEnd - Start;
	const int64 PassCount = std::max<int64>(1, (HeardCount + Playback.Length - 1) / Playback.Length);
	return Start + (PassCount - 1) * Playback.Length;
}

void FAudioWorld::WarnOnce(std::unordered_set<int64>& Warned, const WComponent& Component, std::string_view Text)
{
	if (Warned.insert(Component.GetId()).second)
	{
		WW_LOG(LogAudio, Warning, "{}: {}.", DescribeComponent(Component), Text);
	}
}
