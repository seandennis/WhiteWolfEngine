#pragma once

#include "CoreMinimal.h"

#include "Object/ObjectMacros.h"
#include "Object/ObjectPtr.h"
#include "Scene/Component.h"
#include "Scene/EndPlayReason.h"

class FAudioWorld;
class WSound;

/**
 * Plays a sound at the place of its entity in a game (D-129), as the audio listener of the game hears it
 * (WAudioListenerComponent): as loud as Volume says up to a metre away, and beyond that the less the farther it is,
 * in the channel of the side that it is on.
 *
 * A sound plays from its first sample to its last, from the frame in which it is played, or the next if it is played
 * after that frame's sound (FAudioWorld says which), and again from the first while bLoop is set. A sound that is
 * played while it plays begins again. The volume, the looping and the place of a sound that plays are read in every
 * frame, so that a sound follows its entity, and a change of Volume is heard from the first sample of the frame whose
 * sound comes after it: the current frame for a change in a tick or a callback, the next for one between frames. What
 * plays is the samples that the sound had when it was played: samples that the sound is given later are heard when it
 * is played next. IsPlaying follows the frames of the game alone, so that it is the same whether the game is heard or
 * not.
 *
 * Outside a game, and in a game that has not begun for the component, Play and Stop do nothing and IsPlaying is false.
 * The sound ends with the component's play.
 */
WCLASS()
class ENGINE_API WAudioSourceComponent : public WComponent
{
	WW_DECLARE_CLASS(WAudioSourceComponent, WComponent)

public:
	/** The sound to play: a WAV or FLAC file of the content directory, or none, for a source that plays nothing. */
	WPROPERTY(BlueprintReadWrite, Category = "Audio")
	TObjectPtr<WSound> Sound;

	/**
	 * How loud the sound is: 1 as its samples are, 0 silent, and above 1 louder. One that is not finite or is below
	 * zero is silent, and warned of once in a game.
	 */
	WPROPERTY(BlueprintReadWrite, Category = "Audio")
	float Volume = 1.0f;

	/**
	 * Whether the sound begins again from its first sample when it reaches its last. Turned off while the sound plays,
	 * the sound plays to the end of the pass that is heard and ends there.
	 */
	WPROPERTY(BlueprintReadWrite, Category = "Audio")
	bool bLoop = false;

	/** Whether the sound is played when the component begins play. */
	WPROPERTY(BlueprintReadWrite, Category = "Audio")
	bool bPlayOnBegin = true;

	/**
	 * Plays the sound from its first sample: from the start of the current frame if the frame's sound is still to
	 * come, and otherwise from the start of the next. A sound that plays begins again. Without a sound, or with one
	 * that has no samples, nothing plays, and a game that is heard warns once.
	 */
	WFUNCTION(BlueprintCallable, Category = "Audio")
	void Play();

	/** Stops the sound at once, if it plays. */
	WFUNCTION(BlueprintCallable, Category = "Audio")
	void Stop();

	/**
	 * Returns true from Play until the sound has played to its end, in the frame in which it ends, or is stopped. A
	 * sound that loops plays until it is stopped.
	 */
	WFUNCTION(BlueprintPure, Category = "Audio")
	bool IsPlaying() const;

protected:
	/** Plays the sound if bPlayOnBegin is set. */
	void BeginPlay() override;

	/** Lets go of the sound, if it plays. */
	void EndPlay(EEndPlayReason Reason) override;

private:
	/** Returns the audio of the game, while the component takes part in a game that goes on, or null. */
	FAudioWorld* FindAudioWorld() const;
};
