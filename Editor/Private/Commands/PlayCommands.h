#pragma once

#include "CoreMinimal.h"

class FCommandRegistry;

/**
 * The commands that play the game in a copy of the scene being edited (FEditor::StartPlay): Play.Start, Play.Step,
 * Play.Pause, Play.Resume, Play.Stop and Play.GetState, and those that give the game its input as a player would
 * (FEditor::GetPlayInput, D-132): Play.SetKey and Play.SetMouseButton, which last until changed or until the game
 * stops, and Play.MoveMouse and Play.ScrollMouse, which the next frame played sees.
 */
class FPlayCommands
{
public:
	/** Adds the commands to a registry. */
	static void Register(FCommandRegistry& Registry);
};
