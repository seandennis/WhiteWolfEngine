#pragma once

#include "CoreMinimal.h"

#include "Input/Key.h"
#include "Input/MouseButton.h"
#include "Object/ObjectMacros.h"
#include "Scene/Component.h"

#include <string>
#include <vector>

/** An object with properties of a key and of a mouse button, as a script would have, for the tests of their names. */
WCLASS()
class WTestInputObject : public WObject
{
	WW_DECLARE_CLASS(WTestInputObject, WObject)

public:
	/** No key yet, as a property of a key that nothing has chosen holds. */
	WPROPERTY()
	EKey Key = EKey::Unknown;

	WPROPERTY()
	std::vector<EKey> Keys;

	WPROPERTY()
	EMouseButton Button = EMouseButton::Left;
};

/** What a WTestInputReaderComponent read of the input of its game at one time. */
struct FTestInputReading
{
	/** "Tick", "Ended" for what it read in EndPlay, or "Shifted" for what it read in OnWorldOriginShifted. */
	std::string When;

	/** The frame of the game that it was read in (WScene::GetPlayedFrameCount). */
	int64 Frame = 0;

	bool bIsKeyDown = false;
	bool bWasKeyPressed = false;
	bool bWasKeyReleased = false;
	bool bIsButtonDown = false;
	bool bWasButtonPressed = false;
	bool bWasButtonReleased = false;
	double MovementX = 0.0;
	double MovementY = 0.0;
	double Scroll = 0.0;

	bool operator==(const FTestInputReading& Other) const = default;
};

/**
 * A component that ticks and writes down what its scene says of the input of the game in each frame (WScene::IsKeyDown
 * and the others of its category Input), for its key and its button, and what it says when the component ends play and
 * when it is told that the scene is measured from another sector.
 */
WCLASS()
class WTestInputReaderComponent : public WComponent
{
	WW_DECLARE_CLASS(WTestInputReaderComponent, WComponent)

public:
	WTestInputReaderComponent();

	/** The key that the component reads. */
	WPROPERTY()
	EKey Key = EKey::Space;

	/** The mouse button that the component reads. */
	WPROPERTY()
	EMouseButton Button = EMouseButton::Left;

	/** What the component read, in the order it read it. Not saved. */
	std::vector<FTestInputReading> Readings;

	/** Returns what its scene says of the input now, as read at a time called When. */
	FTestInputReading Read(const std::string& When) const;

protected:
	void Tick(double DeltaSeconds) override;
	void EndPlay(EEndPlayReason Reason) override;
	void OnWorldOriginShifted(const FVector& Shift) override;
};
