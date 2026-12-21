#include "Scene/PlaySession.h"

#include "Audio/AudioEngine.h"
#include "Scene/PlayServices.h"

#include <cmath>

FPlaySession::FPlaySession(WScene& InScene, double FrameSeconds, const FPlayServices& Services)
	: Scene(&InScene)
	, Audio(Services.Audio)
{
	// Whoever plays through a session feeds the session's input, which the game is given in place of one of its own.
	WW_CHECKF(Services.Input == nullptr,
		"A play session cannot be given an input: its game reads the session's own, which GetInput returns to be fed");
	FPlayServices GameServices = Services;
	GameServices.Input = &Input;

	// The scene checks what it is asked to play. It is rooted only once its game has begun, so that a game that cannot
	// begin leaves nothing in the root set.
	InScene.BeginPlay(FrameSeconds, GameServices);
	InScene.AddToRoot();
}

FPlaySession::~FPlaySession()
{
	// Destroying a scene that plays ends its game first, and takes the scene out of the root set.
	if (WScene* const PlayedScene = Scene.Get())
	{
		PlayedScene->Destroy();
	}
	// After the game, whose sounds are gone, so that a device that goes on plays nothing of them.
	ResumeAudio();
}

WScene& FPlaySession::GetScene() const
{
	WScene* const PlayedScene = Scene.Get();
	WW_CHECKF(PlayedScene != nullptr, "The scene of a game was destroyed by something other than the game");
	return *PlayedScene;
}

void FPlaySession::Pause()
{
	bIsPaused = true;
	// An engine that the frames of the game advance mixes the frames that Step plays meanwhile, and nothing else, so
	// that what is heard keeps step with the game. One that something else advances, as time does a device, is paused,
	// so that it plays nothing while the game waits. An engine that something else paused is left to it.
	if (Audio != nullptr && !Audio->IsAdvancedByGameFrames() && !Audio->IsPaused())
	{
		Audio->Pause();
		bHasPausedAudio = true;
	}
}

void FPlaySession::Resume()
{
	if (bIsPaused)
	{
		// The part of a frame that was due when the game was paused is not owed to it afterwards.
		bIsPaused = false;
		PendingFrames = 0.0;
		ResumeAudio();
	}
}

void FPlaySession::Step(int32 FrameCount)
{
	WW_CHECKF(FrameCount >= 1, "A game cannot be played for {} frames: at least one is played", FrameCount);

	WScene& PlayedScene = GetScene();
	for (int32 Frame = 0; Frame < FrameCount; ++Frame)
	{
		PlayedScene.StepFrame();
	}
}

int32 FPlaySession::Advance(double ElapsedSeconds)
{
	const bool bIsTime = std::isfinite(ElapsedSeconds) && ElapsedSeconds > 0.0;
	if (bIsPaused || !bIsTime)
	{
		return 0;
	}

	// Time is kept in frames, so that time that is exactly a frame long is exactly one frame, however long the game
	// goes on: seconds that were added up would drift from the frames.
	PendingFrames += ElapsedSeconds / GetScene().GetFrameSeconds();
	const double DueFrames = std::floor(PendingFrames);
	if (DueFrames > MaxFramesPerAdvance)
	{
		PendingFrames = 0.0;
		Step(MaxFramesPerAdvance);
		return MaxFramesPerAdvance;
	}

	PendingFrames -= DueFrames;
	const int32 FrameCount = static_cast<int32>(DueFrames);
	if (FrameCount > 0)
	{
		Step(FrameCount);
	}
	return FrameCount;
}

void FPlaySession::ResumeAudio()
{
	if (bHasPausedAudio)
	{
		bHasPausedAudio = false;
		Audio->Resume();
	}
}
