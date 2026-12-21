#pragma once

#include "CoreMinimal.h"

/**
 * Whose the keys are that come to the windows of the viewport panel, its own and its toolbar's, as of the frame that
 * was laid out before: the editor's, which Dear ImGui moves the mark of the keyboard with, or a game's, which the panel
 * gives them to (D-132), and Dear ImGui then has none of.
 */
enum class EViewportKeyboard : uint8
{
	Editor,
	Game,
};
