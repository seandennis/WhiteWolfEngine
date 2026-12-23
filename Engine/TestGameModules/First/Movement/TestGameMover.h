#pragma once

#include "CoreMinimal.h"

#include "Object/ObjectMacros.h"
#include "Scripting/Script.h"

/**
 * A script of the game module First that moves its entity in each frame of a game. The module Second has a class of
 * the same name with another StepLength and a property more, as a script has after somebody went on writing it (D-136).
 */
WCLASS()
class WHITEWOLFGAME_API WTestGameMover : public WScript
{
	WW_DECLARE_CLASS(WTestGameMover, WScript)

public:
	/** How far the entity moves along +X in each frame, in metres from its parent. */
	WPROPERTY(BlueprintReadWrite, Category = "Test")
	double StepLength = 1.0;

protected:
	void Tick(double DeltaSeconds) override;
};
