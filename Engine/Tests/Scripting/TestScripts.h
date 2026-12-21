#pragma once

#include "CoreMinimal.h"

#include "Input/Key.h"
#include "Object/ObjectMacros.h"
#include "Scripting/Script.h"

#include <functional>

/**
 * A script for the tests of scripts (D-134): it counts its ticks, has a key that a person would choose, and does in
 * each tick what a test gives it, through the scripting API, as a script written for a game would.
 */
WCLASS()
class WTestScript : public WScript
{
	WW_DECLARE_CLASS(WTestScript, WScript)

public:
	/** How many times the script has ticked. */
	WPROPERTY()
	int32 TickCount = 0;

	/** A key that a person chooses; Unknown for none. */
	WPROPERTY()
	EKey JumpKey = EKey::Space;

	/** What the script does in each tick, after counting it, or nothing. Not saved: a test sets it on the object. */
	std::function<void(WTestScript& Script)> OnTick;

protected:
	void Tick(double DeltaSeconds) override;
};

/** A script that has nothing to do in every frame, and turns ticking off in its constructor. */
WCLASS()
class WTestQuietScript : public WScript
{
	WW_DECLARE_CLASS(WTestQuietScript, WScript)

public:
	WTestQuietScript();

	/** How many times the script has ticked, which is never. */
	WPROPERTY()
	int32 TickCount = 0;

protected:
	void Tick(double DeltaSeconds) override;
};
