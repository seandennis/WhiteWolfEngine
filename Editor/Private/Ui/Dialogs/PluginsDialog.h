#pragma once

#include "CoreMinimal.h"

#include <string>

struct FUiFrame;

/**
 * The window that enables and disables the plugins of the open project (D-120). It has a row for each plugin that the
 * build has, with its version, its description, what it depends on and a box that says whether the project enables
 * it, and a row for each plugin that the project enables and the build lacks, which says so and has no box. Ticking a
 * box gives Plugin.Enable, which enables the plugin with what it depends on, and unticking one gives Plugin.Disable,
 * which is refused for a plugin that another enabled plugin depends on; the window then shows the command's sentence.
 * It stays open after a change, and Close and Escape close it.
 *
 * The window reads the plugins and the project in every frame and keeps no copy of them, so a box shows what the
 * project enables, also after a command that was refused.
 */
class FPluginsDialog
{
public:
	/** Has the window open when it is next laid out, without the sentence of a change that was refused before. */
	void Open();

	/** Lays the window out if it is open, and gives the command of a box that the user ticked or unticked. */
	void Draw(FUiFrame& Frame);

private:
	/** True from Open until the window has been laid out. */
	bool bWantsToOpen = false;

	/** Why the last box that the user ticked or unticked changed nothing; empty if it did, or none was. */
	std::string Error;
};
