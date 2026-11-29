#pragma once

#include "CoreMinimal.h"

class FCommandRegistry;

/**
 * The commands that say from where and how the viewport shows the scene, and that take its picture:
 * Viewport.GetCamera, Viewport.SetCamera, Viewport.Focus, Viewport.GetViewMode, Viewport.SetViewMode and
 * Viewport.Capture.
 */
class FViewportCommands
{
public:
	/** Adds the commands to a registry. */
	static void Register(FCommandRegistry& Registry);
};
