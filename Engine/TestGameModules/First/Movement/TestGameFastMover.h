#pragma once

#include "CoreMinimal.h"

#include "Movement/TestGameMover.h"
#include "Object/ObjectMacros.h"

/** A script of the game module First that derives from another of its classes: a WTestGameMover with a longer step. */
WCLASS()
class WTestGameFastMover : public WTestGameMover
{
	WW_DECLARE_CLASS(WTestGameFastMover, WTestGameMover)

public:
	WTestGameFastMover();
};
