#pragma once

#include "CoreMinimal.h"

#include "Object/ObjectMacros.h"
#include "Scripting/Script.h"

/** A script of the game module Second that the module First does not have, as one that somebody has added. */
WCLASS()
class WTestGameNew : public WScript
{
	WW_DECLARE_CLASS(WTestGameNew, WScript)

public:
	/** A number that the tests read and change through reflection. */
	WPROPERTY(BlueprintReadWrite, Category = "Test")
	int32 Number = 7;
};
