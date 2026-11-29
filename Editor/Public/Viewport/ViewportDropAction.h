#pragma once

#include "CoreMinimal.h"

/** What letting go of a tile of the Content Browser does on the viewport's picture (FViewportDrop). */
enum class EViewportDropAction : uint8
{
	/** Nothing, for the reason that the drop says. */
	None,

	/** The asset is put down by Asset.Place: at the drop's place, resting on the surface there where there is one. */
	Place,

	/** The material goes to a static mesh component, through Object.SetProperty. */
	SetMaterial,

	/** The environment goes to a sky light component, through Object.SetProperty. */
	SetEnvironment
};
