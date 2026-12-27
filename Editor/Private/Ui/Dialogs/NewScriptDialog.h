#pragma once

#include "CoreMinimal.h"

#include <string>

struct FUiFrame;

/**
 * The window in which a C++ script of the project is made: a field for the name of its class, which opens empty, and
 * Create and Cancel. It has to be answered before anything else is done.
 *
 * Making it writes two files in the project's Source directory (Script.Create), and the window closes. If it cannot be
 * made, as where the name is none that a class can have or is taken, the window stays and says why.
 */
class FNewScriptDialog
{
public:
	/** Has the window open when it is next laid out, with nothing in its field. */
	void Open();

	/** Lays the window out if it is open, and makes the script if the user asks for it. */
	void Draw(FUiFrame& Frame);

private:
	/** True from Open until the window has been laid out. */
	bool bWantsToOpen = false;

	/** True until the field has been given the keyboard, which takes a frame after the window has opened. */
	bool bFocusField = false;

	/** What is in the field. */
	std::string NameText;

	/** Why the last attempt to make the script failed; empty if none has. */
	std::string Error;
};
