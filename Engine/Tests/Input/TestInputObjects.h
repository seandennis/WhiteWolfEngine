#pragma once

#include "CoreMinimal.h"

#include "Input/Key.h"
#include "Input/MouseButton.h"
#include "Object/ObjectMacros.h"

#include <vector>

/** An object with properties of a key and of a mouse button, as a script would have, for the tests of their names. */
WCLASS()
class WTestInputObject : public WObject
{
	WW_DECLARE_CLASS(WTestInputObject, WObject)

public:
	/** No key yet, as a property of a key that nothing has chosen holds. */
	WPROPERTY()
	EKey Key = EKey::Unknown;

	WPROPERTY()
	std::vector<EKey> Keys;

	WPROPERTY()
	EMouseButton Button = EMouseButton::Left;
};
