#pragma once

#include "CoreMinimal.h"

#include "Object/ObjectMacros.h"
#include "Scripting/Script.h"

/** A script of the game module First with a reflected function that scripts call, and one that they do not. */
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

	/**
	 * Sets Count back to 0. It is neither BlueprintCallable nor BlueprintPure, where every reflected function of the
	 * engine is one of the two, so that a test can hold that a list of what scripts call leaves such a function out.
	 */
	WFUNCTION(Category = "Test")
	void ResetCount();
};
