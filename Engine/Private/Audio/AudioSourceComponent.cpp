#include "Audio/AudioSourceComponent.h"

#include "Audio/AudioWorld.h"
#include "Scene/Scene.h"

void WAudioSourceComponent::Play()
{
	if (FAudioWorld* const AudioOfGame = FindAudioWorld())
	{
		AudioOfGame->Play(*this);
	}
}

void WAudioSourceComponent::Stop()
{
	if (FAudioWorld* const AudioOfGame = FindAudioWorld())
	{
		AudioOfGame->Stop(*this);
	}
}

bool WAudioSourceComponent::IsPlaying() const
{
	const FAudioWorld* const AudioOfGame = FindAudioWorld();
	return AudioOfGame != nullptr && AudioOfGame->IsPlaying(*this);
}

void WAudioSourceComponent::BeginPlay()
{
	Super::BeginPlay();

	if (bPlayOnBegin)
	{
		Play();
	}
}

void WAudioSourceComponent::EndPlay(EEndPlayReason Reason)
{
	// The component no longer counts as in the game here, and a game that ends no longer plays: the scene's audio is
	// asked for directly.
	const WScene* const OwningScene = GetScene();
	if (FAudioWorld* const AudioOfGame = OwningScene != nullptr ? OwningScene->GetAudioWorld() : nullptr)
	{
		AudioOfGame->Stop(*this);
	}

	Super::EndPlay(Reason);
}

FAudioWorld* WAudioSourceComponent::FindAudioWorld() const
{
	const WScene* const OwningScene = GetScene();
	const bool bTakesPart = HasBegunPlay() && OwningScene != nullptr && OwningScene->IsPlaying();
	return bTakesPart ? OwningScene->GetAudioWorld() : nullptr;
}
