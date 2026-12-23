#pragma once

#include "CoreMinimal.h"

/** How many objects there are of one class, not of the classes that derive from it (WClass::CountObjectsOfClasses). */
struct FClassObjectCount
{
	/**
	 * Every object of the class that is allocated, those that are destroyed and that no collection has freed yet too.
	 */
	int32 ObjectCount = 0;

	/** How many of these are in the root set (WObject::AddToRoot), in which no destroyed object is. */
	int32 RootedObjectCount = 0;
};
