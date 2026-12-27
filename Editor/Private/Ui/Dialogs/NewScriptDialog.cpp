#include "Ui/Dialogs/NewScriptDialog.h"

#include "Commands/CommandResult.h"
#include "Ui/Dialogs/UiDialog.h"
#include "Ui/ImGuiLibrary.h"
#include "Ui/UiCommands.h"
#include "Ui/UiFrame.h"
#include "Ui/UiItems.h"
#include "Ui/UiKeyboardFocus.h"

namespace
{
	constexpr const char* Title = "New Script";
}

void FNewScriptDialog::Open()
{
	bWantsToOpen = true;
	bFocusField = true;
	NameText.clear();
	Error.clear();
}

void FNewScriptDialog::Draw(FUiFrame& Frame)
{
	if (bWantsToOpen)
	{
		ImGui::OpenPopup(Title);
		bWantsToOpen = false;
	}
	if (!FUiDialog::Begin(Frame, Title))
	{
		return;
	}

	ImGui::TextUnformatted("The name of the script, as \"Mover\" for the class WMover:");
	if (bFocusField)
	{
		Frame.KeyboardFocus.Ask(Title);
		bFocusField = false;
	}
	ImGui::SetNextItemWidth(FUiDialog::GetFieldWidth());
	const bool bWasEntered =
		ImGui::InputText("##Name", &NameText, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
	Frame.Items.NameLastItem("NewScript/Name");
	ImGui::TextDisabled("Its two files, a .h and a .cpp, are made in the project's Source directory.");
	if (!Error.empty())
	{
		FUiDialog::ShowError(Error);
		Frame.Items.NameLastItem("NewScript/Error");
	}

	ImGui::BeginDisabled(NameText.empty());
	const bool bWasCreateClicked = ImGui::Button("Create");
	Frame.Items.NameLastItem("NewScript/Create");
	ImGui::EndDisabled();
	ImGui::SameLine();
	const bool bWasCancelClicked = ImGui::Button("Cancel");
	Frame.Items.NameLastItem("NewScript/Cancel");

	const bool bWantsToCreate = (bWasCreateClicked || bWasEntered) && !NameText.empty();
	if (bWantsToCreate)
	{
		const FCommandResult Result = FUiCommands::CreateScript(Frame.Editor, NameText);
		if (Result.HasSucceeded())
		{
			FUiDialog::Close(Frame, Title);
		}
		else
		{
			Error = Result.GetError();
		}
	}
	else if (bWasCancelClicked || FUiDialog::IsAnswerKeyPressed(ImGuiKey_Escape))
	{
		FUiDialog::Close(Frame, Title);
	}
	ImGui::EndPopup();
}
