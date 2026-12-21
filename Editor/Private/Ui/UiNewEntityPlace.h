#pragma once

#include "CoreMinimal.h"

/** Where the Add menu puts what it makes (FUiNewEntity::Place). */
enum class EUiNewEntityPlace : uint8
{
	/** At what the viewport's camera looks at, to the centimetre, turned as the line of the menu says. */
	FocusPoint,

	/**
	 * Where the viewport's camera is, exactly, and turned as it is turned: a camera put there first sees what the
	 * viewport shows.
	 */
	ViewportCamera,
};
