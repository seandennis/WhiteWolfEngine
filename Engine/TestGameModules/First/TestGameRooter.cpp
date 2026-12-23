#include "TestGameRooter.h"

#include "Object/ObjectGlobals.h"

void WTestGameRooter::BeginPlay()
{
	Super::BeginPlay();

	if (bRootsAnObject)
	{
		RootedObject = NewObject<WTestGameRootedObject>();
		RootedObject->AddToRoot();
	}
}
