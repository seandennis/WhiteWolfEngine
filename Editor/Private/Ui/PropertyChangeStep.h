#pragma once

#include "CoreMinimal.h"

#include "Ui/ImGuiLibrary.h"

#include <string_view>

class FEditor;
struct FPropertyChange;

/**
 * The step of the history that what the user does to a property goes into, with the widgets of one part of the user
 * interface (FPropertyChange): everything that a widget changes while the user holds it, as a number that is dragged
 * through many values, is one step, and so is whatever a widget changes at once.
 *
 * A part that lays out rows of properties has one. It calls Begin before it gives the command of a change, and
 * EndFinished at the end of every frame, once its widgets are laid out, also in a frame in which it lays out none: the
 * widget that began a step is then gone, and the step is over.
 */
class FPropertyChangeStep
{
public:
	/**
	 * Has the command that is given next go into the step of the widget that the user still holds, if the change is
	 * that widget's, and otherwise begins a step for it: "Set <Label>", or "Reset <Label>" for a change that puts back
	 * the value of a new object. A step that was open, this one's or another's, is ended first.
	 *
	 * @param Label What the property is called where it is shown.
	 */
	void Begin(FEditor& Editor, const FPropertyChange& Change, std::string_view Label);

	/**
	 * Ends the step that a widget began, once the user has let go of the widget or the widget is no longer laid out.
	 * Does nothing while no step of this is open.
	 */
	void EndFinished(FEditor& Editor);

private:
	/**
	 * True while a step of the history is open for what a widget is changing, and the widget that the user holds: a
	 * number that is dragged through many values changes what it is of in every frame, and all of it is one step.
	 */
	bool bIsChanging = false;
	ImGuiID ChangingItemId = 0;
};
