#pragma once

#include "CoreMinimal.h"

#include "Object/ObjectMacros.h"
#include "Scene/Component.h"

/** A component with a whole number of every type that a property can have, each 5 to begin with. */
WCLASS()
class WEditorTestWholeNumbersComponent : public WComponent
{
	WW_DECLARE_CLASS(WEditorTestWholeNumbersComponent, WComponent)

public:
	WPROPERTY()
	int8 SignedByte = 5;

	WPROPERTY()
	int16 SignedShort = 5;

	WPROPERTY()
	int32 SignedWord = 5;

	WPROPERTY()
	int64 SignedLong = 5;

	WPROPERTY()
	uint8 UnsignedByte = 5;

	WPROPERTY()
	uint16 UnsignedShort = 5;

	WPROPERTY()
	uint32 UnsignedWord = 5;

	WPROPERTY()
	uint64 UnsignedLong = 5;
};
