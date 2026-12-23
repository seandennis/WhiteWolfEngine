#pragma once

#include "CoreMinimal.h"

#include "Object/ObjectMacros.h"
#include "Scripting/Script.h"

/**
 * The script WTestGameMover of the game module First after somebody went on writing it: its StepLength has another
 * value in a new object, and it has one property more (D-136).
 */
WCLASS()
class WHITEWOLFGAME_API WTestGameMover : public WScript
{
	WW_DECLARE_CLASS(WTestGameMover, WScript)

public:
	/** How far the entity moves in each frame, in metres from its parent. */
	WPROPERTY(BlueprintReadWrite, Category = "Test")
	double StepLength = 2.0;

	/** Whether the entity moves along +Y, and not along +X. */
	WPROPERTY(BlueprintReadWrite, Category = "Test")
	bool bMovesUp = false;

protected:
	void Tick(double DeltaSeconds) override;
};
