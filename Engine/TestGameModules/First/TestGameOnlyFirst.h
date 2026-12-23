#pragma once

#include "CoreMinimal.h"

#include "Object/ObjectMacros.h"
#include "Scripting/Script.h"

#include <string>

/**
 * A script of the game module First that the module Second does not have, as one that somebody has deleted: what
 * becomes of its components, and of their data, once Second is loaded in place of First.
 */
WCLASS()
class WTestGameOnlyFirst : public WScript
{
	WW_DECLARE_CLASS(WTestGameOnlyFirst, WScript)

public:
	/** Data that is to outlast the class. */
	WPROPERTY(BlueprintReadWrite, Category = "Test")
	std::string Note;
};
