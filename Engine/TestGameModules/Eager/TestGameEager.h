#pragma once

#include "CoreMinimal.h"

#include "Object/ObjectMacros.h"
#include "Scripting/Script.h"

/**
 * The one class of the game module Eager. The source file of the class gives the log two sinks and a handler of fatal
 * errors while the system loads the library, which a script must never do: the module is there for the tests of what
 * the engine does with one that does.
 */
WCLASS()
class WTestGameEager : public WScript
{
	WW_DECLARE_CLASS(WTestGameEager, WScript)
};
