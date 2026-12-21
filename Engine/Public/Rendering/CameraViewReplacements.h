#pragma once

#include "CoreMinimal.h"

#include "Core/EnumClassFlags.h"

/**
 * The values of a camera component's view that WCameraComponent::MakeView replaces, because FCameraView::IsValid would
 * refuse them as they are (D-133): each is a flag, and a view may replace several.
 */
enum class ECameraViewReplacements : uint8
{
	None = 0,

	/** The place of the camera's entity in the world is not finite: the view is from (0, 0, 0). */
	Location = 1 << 0,

	/** The rotation of the camera's entity in the world is not finite or has no length: the view has none. */
	Rotation = 1 << 1,

	/** The vertical field of view is not between FCameraView::MinFieldOfView and MaxFieldOfView. */
	VerticalFieldOfView = 1 << 2,

	/** The near plane is not finite and above zero. */
	NearPlane = 1 << 3,

	/** The exposure is not finite and above zero. */
	Exposure = 1 << 4,
};

WW_ENUM_CLASS_FLAGS(ECameraViewReplacements)
