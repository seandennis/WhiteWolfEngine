#include "Input/TestInputObjects.h"

#include "Scene/Scene.h"

#include <string>

WTestInputReaderComponent::WTestInputReaderComponent()
{
	bCanEverTick = true;
}

FTestInputReading WTestInputReaderComponent::Read(const std::string& When) const
{
	const WScene* const Scene = GetScene();
	FTestInputReading Reading;
	Reading.When = When;
	Reading.Frame = Scene->GetPlayedFrameCount();
	Reading.bIsKeyDown = Scene->IsKeyDown(Key);
	Reading.bWasKeyPressed = Scene->WasKeyPressed(Key);
	Reading.bWasKeyReleased = Scene->WasKeyReleased(Key);
	Reading.bIsButtonDown = Scene->IsMouseButtonDown(Button);
	Reading.bWasButtonPressed = Scene->WasMouseButtonPressed(Button);
	Reading.bWasButtonReleased = Scene->WasMouseButtonReleased(Button);
	Scene->GetMouseMovement(Reading.MovementX, Reading.MovementY);
	Reading.Scroll = Scene->GetScroll();
	return Reading;
}

void WTestInputReaderComponent::Tick(double DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Readings.push_back(Read("Tick"));
}

void WTestInputReaderComponent::EndPlay(EEndPlayReason Reason)
{
	Readings.push_back(Read("Ended"));
	Super::EndPlay(Reason);
}

void WTestInputReaderComponent::OnWorldOriginShifted(const FVector& Shift)
{
	Super::OnWorldOriginShifted(Shift);
	Readings.push_back(Read("Shifted"));
}
