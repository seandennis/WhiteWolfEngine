#include "Ui/PropertyChangeStep.h"

#include "Editor.h"
#include "Ui/PropertyChange.h"
#include "Ui/UiCommands.h"

#include <format>

void FPropertyChangeStep::Begin(FEditor& Editor, const FPropertyChange& Change, std::string_view Label)
{
	// What the widget that the user still holds changes goes into the step that the widget began, and so does what
	// it changes in the frame in which it is let go of: a drag that is given up with Escape puts back the number it
	// began with, and the step then changes nothing. Anything else begins a step: another widget, or the same one
	// after an undo has ended its step.
	const ImGuiContext& Context = *ImGui::GetCurrentContext();
	const bool bIsFromChangingWidget = Change.HeldItemId != 0
		? Change.HeldItemId == ChangingItemId
		: ChangingItemId != 0 && Context.ActiveIdPreviousFrame == ChangingItemId;
	const bool bContinuesChange = bIsChanging && Editor.IsStepOpen() && bIsFromChangingWidget;
	if (!bContinuesChange)
	{
		FUiCommands::BeginChange(Editor, std::format("{} {}", Change.bIsReset ? "Reset" : "Set", Label));
		bIsChanging = true;
		ChangingItemId = Change.HeldItemId;
	}
}

void FPropertyChangeStep::EndFinished(FEditor& Editor)
{
	if (!bIsChanging)
	{
		return;
	}

	// Held means that the user has not let go of the widget and that it was laid out in this frame. The library
	// goes on calling a widget active for a frame after it has gone, which is a frame too long for a step to
	// stay open: whatever was done in that frame would become part of it.
	const ImGuiContext& Context = *ImGui::GetCurrentContext();
	const bool bIsStillHeld =
		ChangingItemId != 0 && Context.ActiveId == ChangingItemId && Context.ActiveIdIsAlive == ChangingItemId;
	if (!bIsStillHeld)
	{
		FUiCommands::EndChange(Editor);
		bIsChanging = false;
		ChangingItemId = 0;
	}
}
