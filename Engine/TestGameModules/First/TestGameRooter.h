#pragma once

#include "CoreMinimal.h"

#include "Object/ObjectMacros.h"
#include "Object/ObjectPtr.h"
#include "Scripting/Script.h"
#include "TestGameRootedObject.h"

/**
 * A script of the game module First that can do what a script must not: put an object into the root set and leave it
 * there after the game, so that the module's classes still have an object once every scene is gone.
 */
WCLASS()
class WTestGameRooter : public WScript
{
	WW_DECLARE_CLASS(WTestGameRooter, WScript)

public:
	/** Whether the script makes an object and roots it when it begins play. */
	WPROPERTY(BlueprintReadWrite, Category = "Test")
	bool bRootsAnObject = false;

	/** The object that the script has rooted, or null. Whoever has it made takes it out of the root set again. */
	WPROPERTY(Transient)
	TObjectPtr<WTestGameRootedObject> RootedObject;

protected:
	void BeginPlay() override;
};
