#pragma once

#include "CoreMinimal.h"

#include "Object/ObjectMacros.h"
#include "Scripting/Script.h"

/** A script of the game module First with a reflected function. */
WCLASS()
class WTestGameCounter : public WScript
{
	WW_DECLARE_CLASS(WTestGameCounter, WScript)

public:
	/** The number that AddToCount adds to. */
	WPROPERTY(BlueprintReadWrite, Category = "Test")
	int32 Count = 0;

	/**
	 * Adds a number to Count.
	 *
	 * @return The new value of Count.
	 */
	WFUNCTION(BlueprintCallable, Category = "Test")
	int32 AddToCount(int32 Amount);
};
