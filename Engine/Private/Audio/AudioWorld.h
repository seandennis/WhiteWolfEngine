#pragma once

#include "CoreMinimal.h"

#include "Audio/AudioEngine.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Object/WeakObjectPtr.h"

#include <map>
#include <memory>
#include <optional>
#include <string_view>
#include <unordered_set>
#include <vector>

class FPlayingSound;
class WAudioListenerComponent;
class WAudioSourceComponent;
class WComponent;
class WScene;

/**
 * The sound of one game (D-129): what a scene that plays keeps from its BeginPlay to its EndPlay, between its audio
 * sources (WAudioSourceComponent) and the audio engine that the game was given (FPlayServices::Audio), which nothing
 * else of the game speaks to.
 *
 * Time is counted in samples of the engine, at FAudioEngine::SampleRate, from the beginning of the game: a frame ends
 * at the sample nearest to the game time that it brings the game to (WScene::GetPlayedSeconds), so that frames of any
 * length add up to the time of the game without drifting from it. A sound that is played begins at the first sample of
 * the frame in whose step it starts: the frame in which Play was called, if that was before the step, as in a tick or a
 * collision callback, and the next frame otherwise. Its length is the number of its frames taken to the engine's rate,
 * and it ends in the step of the frame in which that many samples have passed since it began, or, for a sound that was
 * looping, since the pass in which looping was turned off began. Whether a source plays (IsPlaying) follows from that
 * alone, so that it is the same with an engine or without one, with a device or without, and however the engine is
 * advanced.
 *
 * Its step comes last in every frame (WScene::StepFrame), after the physics, and does four things in order:
 *  1. starts the sounds that were played since the last step;
 *  2. gives every sound the volume, the looping and the place from the listener that its source has now: the listener
 *     is the first audio listener in the order of the scene that has begun play, and without one every sound is
 *     silent;
 *  3. lets the frame's samples be mixed, if the engine is one that the frames of the game advance;
 *  4. lets go of the sounds that have ended.
 *
 * An engine that the frames advance has mixed the end of a sound when the step lets go of it. One that mixes by
 * itself, as one with a device does, mixes a frame after its step, so a sound that ends then has samples still to be
 * heard: unless it has looped, it is kept in the engine, at the volume and the place that it was given last, and let
 * go of HeardToEndSampleCount samples of the game later. Such a sound no longer plays as the game sees it. While the
 * engine is paused, a sound that ends is let go of at once, and so are those that are kept, so that what the game
 * stepped through is not heard once the engine is resumed. A sound that has looped is let go of at once, because
 * miniaudio may have begun its next pass already, which is not to be heard.
 *
 * A game without an engine, or whose frames are longer than MaxHeardFrameSeconds, keeps the time of its sounds as any
 * other and plays none of them. Such a game warns of nothing; one that is heard warns once in the game, to LogAudio,
 * of a source without a sound to play, of a volume that is not finite and at least zero, of a source whose place from
 * the listener is not finite, of every audio listener but the one that listens, and of sounds that play without a
 * listener. Such a source is silent and plays all the same.
 */
class FAudioWorld
{
public:
	/** The longest frame in which a game is heard: a second. A game whose frames are longer plays no sound. */
	static constexpr double MaxHeardFrameSeconds = 1.0;

	/**
	 * How many samples of the game a sound that has ended is kept in an engine that mixes by itself, for the engine to
	 * mix its end: half a second. Such an engine runs behind the game by a frame, by the frames that the editor's
	 * window plays at once to catch up with the time, five at most, and by a device's period, which come to far less.
	 * The sound is silent once its samples are used up, so keeping it longer than needed costs nothing that is heard.
	 */
	static constexpr int64 HeardToEndSampleCount = FAudioEngine::SampleRate / 2;

	/**
	 * Begins the sound of a game. A fatal error if the engine is one that the frames of a game advance and another game
	 * plays with it now, which would advance it too.
	 *
	 * @param InEngine The engine that the game was given, which outlives the audio world, or null for a game without.
	 * @param Scene The scene whose game this is, for the warning of frames that are too long to be heard.
	 * @param FrameSeconds The game time that a frame of the game stands for, finite and above zero.
	 */
	FAudioWorld(FAudioEngine* InEngine, const WScene& Scene, double FrameSeconds);

	/**
	 * Lets go of every sound of the game, also of those whose end the engine has yet to mix. It touches no object, so
	 * that a scene that is collected can free it.
	 */
	~FAudioWorld();

	FAudioWorld(const FAudioWorld&) = delete;
	FAudioWorld& operator=(const FAudioWorld&) = delete;

	/**
	 * Plays the sound of a source that has begun play, from its first sample, in the step of the frame (the class
	 * comment says which): a sound that the source plays already is let go of at once and begins again. A source
	 * without a sound, or whose sound has no samples, plays nothing, and in a game that is heard warns once.
	 */
	void Play(WAudioSourceComponent& Source);

	/** Lets go of the sound of a source at once, if it plays one. */
	void Stop(const WAudioSourceComponent& Source);

	/** Returns true from Play until the sound of the source ends or is stopped. */
	bool IsPlaying(const WAudioSourceComponent& Source) const;

	/**
	 * Plays the sound of one frame of a scene: the four things that the class comment names.
	 *
	 * @param Scene The scene whose game this is, after its physics stepped in the frame.
	 */
	void Step(const WScene& Scene);

	/**
	 * Returns how many samples of the engine a game time is, to the nearest, and 2^62 for any more: a game that has
	 * played that long, longer than three million years, hears no more and ends no sound that begins after it.
	 */
	static int64 ToSampleCount(double Seconds);

private:
	/** The sound of one source, from Play until it ends or is stopped. */
	struct FPlayback
	{
		/** The source, whose identifier the playback is kept by. */
		TWeakObjectPtr<WAudioSourceComponent> Source;

		/** The samples of the sound, as the source's sound had them when it was played. */
		std::shared_ptr<const std::vector<float>> Samples;

		/** How many channels the samples have, and how many of their frames come in a second. */
		int32 ChannelCount = 0;
		int32 SampleRate = 0;

		/** How long the sound is, in samples of the engine: at least one. */
		int64 Length = 1;

		/** The sample of the engine that the sound begins at, from the step in which it starts. */
		std::optional<int64> StartSample;

		/**
		 * Where the pass of the sound began that ends it: the start of the sound, or of the pass in which looping was
		 * turned off.
		 */
		int64 PassStart = 0;

		/** Whether the sound loops, as its source said in the last step. */
		bool bIsLooping = false;

		/** Whether the sound looped in any step, so that miniaudio may have begun another pass of it. */
		bool bHasLooped = false;

		/** The sound in the engine, from the step in which it starts, for a game that is heard. */
		std::unique_ptr<FPlayingSound> Sound;
	};

	/** A sound that has ended as the game counts it, which an engine that mixes by itself has yet to mix the end of. */
	struct FEndingSound
	{
		/** The sample of the game from which the sound is let go of. */
		int64 ReleaseSample = 0;

		/** The sound in the engine, at the volume and the place that it was given last. */
		std::unique_ptr<FPlayingSound> Sound;
	};

	/** Returns the listener of a scene, and warns once of every other audio listener that has begun play. */
	const WAudioListenerComponent* FindListener(const WScene& Scene);

	/** Step 2 for one playback: gives its sound the volume and the place that its source has now. */
	void PlaceSound(FPlayback& Playback,
		const WAudioSourceComponent& Source,
		const std::optional<FTransform>& Listener,
		const WScene& Scene);

	/** Returns the volume of a source, or 0, with a warning once, for one that is not finite and at least zero. */
	float ReadVolume(const WAudioSourceComponent& Source);

	/**
	 * Returns where a source is from the listener, along the listener's axes, worked out in double precision, or
	 * nothing, with a warning once, where that is not finite.
	 */
	std::optional<FVector3f> FindPlaceFromListener(const WAudioSourceComponent& Source, const FTransform& Listener);

	/** Returns where the pass of a playback began that the last sample heard of it belongs to, or its start. */
	int64 FindPassStart(const FPlayback& Playback) const;

	/** Logs a warning about a component to LogAudio once in the game, after its entity's name, class and identifier. */
	static void WarnOnce(std::unordered_set<int64>& Warned, const WComponent& Component, std::string_view Text);

	/** The engine of the game, or null for a game that is not heard. */
	FAudioEngine* Engine = nullptr;

	/** The playbacks of the game, by the identifiers of their sources, so that they are gone through in one order. */
	std::map<int64, FPlayback> Playbacks;

	/** The sounds that have ended and whose end the engine has yet to mix, in the order in which they ended. */
	std::vector<FEndingSound> EndingSounds;

	/** The sample of the engine at which the last step's frame ended: the start of the next frame. */
	int64 PreviousFrameEnd = 0;

	/** The sources that were warned about as without a sound to play. */
	std::unordered_set<int64> SoundlessSources;

	/** The sources that were warned about for their volume. */
	std::unordered_set<int64> UnusableVolumes;

	/** The sources that were warned about as at no finite place from the listener. */
	std::unordered_set<int64> UnplacedSources;

	/** The audio listeners that were warned about as not the one that listens. */
	std::unordered_set<int64> IgnoredListeners;

	/** True once the game has warned that its sounds play without a listener. */
	bool bHasWarnedOfNoListener = false;
};
