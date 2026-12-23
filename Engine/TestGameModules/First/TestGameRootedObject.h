#pragma once

#include "CoreMinimal.h"

#include "Object/Object.h"
#include "Object/ObjectMacros.h"

/** An object of the game module First that is no component: what a WTestGameRooter puts into the root set. */
WCLASS()
class WTestGameRootedObject : public WObject
{
	WW_DECLARE_CLASS(WTestGameRootedObject, WObject)
};
