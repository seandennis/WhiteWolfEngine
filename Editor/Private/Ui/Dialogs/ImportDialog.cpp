#include "Ui/Dialogs/ImportDialog.h"

#include "Commands/CommandResult.h"
#include "Json/JsonValue.h"
#include "Ui/Dialogs/UiDialog.h"
#include "Ui/ImGuiLibrary.h"
#include "Ui/UiCommands.h"
#include "Ui/UiFrame.h"
#include "Ui/UiItems.h"
#include "Ui/UiKeyboardFocus.h"
#include "Ui/UiRequests.h"

namespace
{
	constexpr const char* Title = "Import";
}

void FImportDialog::Open(const std::string& Folder)
{
	bWantsToOpen = true;
	bFocusField = true;
	Error.clear();
	SourceText.clear();
	FolderText = Folder;
}

void FImportDialog::Draw(FUiFrame& Frame)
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

	ImGui::TextUnformatted("The file to import, anywhere on this machine:");
	if (bFocusField)
	{
		Frame.KeyboardFocus.Ask(Title);
		bFocusField = false;
	}
	ImGui::SetNextItemWidth(FUiDialog::GetFieldWidth());
	const bool bWasSourceEntered = ImGui::InputText("##Source", &SourceText, ImGuiInputTextFlags_EnterReturnsTrue);
	Frame.Items.NameLastItem("Import/Source");

	// What is in the field for the folder is selected when the field is first clicked into, so that typing replaces it.
	ImGui::TextUnformatted("The folder of the project's content to put it in, empty for the top:");
	ImGui::SetNextItemWidth(FUiDialog::GetFieldWidth());
	const bool bWasFolderEntered = ImGui::InputText(
		"##Folder", &FolderText, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
	Frame.Items.NameLastItem("Import/Folder");
	FUiDialog::ShowError(Error);

	ImGui::BeginDisabled(SourceText.empty());
	const bool bWasImportClicked = ImGui::Button("Import");
	Frame.Items.NameLastItem("Import/Import");
	ImGui::EndDisabled();
	ImGui::SameLine();
	const bool bWasCancelClicked = ImGui::Button("Cancel");
	Frame.Items.NameLastItem("Import/Cancel");

	const bool bWantsToImport = (bWasImportClicked || bWasSourceEntered || bWasFolderEntered) && !SourceText.empty();
	if (bWantsToImport)
	{
		const FCommandResult Result = FUiCommands::ImportFile(Frame.Editor, SourceText, FolderText);
		if (Result.HasSucceeded())
		{
			// The command names the file in the project, which the Content Browser shows next.
			const FJsonValue* const File = Result.GetValue().FindMember("File");
			WW_CHECK(File != nullptr && File->IsString());
			Frame.Requests.ContentToSelect = File->GetString();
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
