#pragma once

#include "CoreMinimal.h"

#include "Editor.h"
#include "Math/Vector.h"
#include "Viewport/ViewportCamera.h"

#include <cmath>

// The points of view that the tests of the viewport look at a scene from, chosen so that what is where in the picture
// can be worked out in the head.

/**
 * Looks from ten metres along Z straight at the origin, level: X is then to the right in the picture, Y up, and Z
 * points at the camera.
 */
inline void LookFromFront(FEditor& Editor)
{
	FViewportCamera Camera = Editor.GetViewportCamera();
	Camera.Location = FVector(0.0, 0.0, 10.0);
	Camera.Yaw = 0.0f;
	Camera.Pitch = 0.0f;
	Camera.FocusDistance = 10.0;
	Editor.SetViewportCamera(Camera);
}

/**
 * Looks down at the origin from five metres above it and five in front of it, along Z: the middle of the picture
 * is the origin, the focus point.
 */
inline void LookDownAtOrigin(FEditor& Editor)
{
	FViewportCamera Camera = Editor.GetViewportCamera();
	Camera.Location = FVector(0.0, 5.0, 5.0);
	Camera.Yaw = 0.0f;
	Camera.Pitch = -45.0f;
	Camera.FocusDistance = 5.0 * std::sqrt(2.0);
	Editor.SetViewportCamera(Camera);
}
