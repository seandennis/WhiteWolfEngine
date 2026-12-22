#include "Ui/Dialogs/NewMaterialDialog.h"

#include "Commands/CommandResult.h"
#include "Core/FileHelper.h"
#include "Editor.h"
#include "Json/JsonValue.h"
#include "Rendering/MaterialSerializer.h"
#include "Ui/Dialogs/UiDialog.h"
#include "Ui/Dialogs/UiSuggestedFile.h"
#include "Ui/ImGuiLibrary.h"
#include "Ui/UiCommands.h"
#include "Ui/UiFrame.h"
#include "Ui/UiItems.h"
#include "Ui/UiKeyboardFocus.h"
#include "Ui/UiRequests.h"

#include <format>
#include <string>
#include <string_view>

namespace
{
	constexpr const char* Title = "New Material";

	/** Where a new material is suggested to go, and what it is called if that name is free. */
	constexpr std::string_view SuggestedFolder = "Materials";
	constexpr std::string_view SuggestedName = "NewMaterial";

	/** Returns the name of a file with the ending of material files, which it is given if it does not have it. */
	std::string WithMaterialEnding(const std::string& FileName)
	{
		return FMaterialSerializer::IsMaterialFile(FFileHelper::PathFromUtf8(FileName))
			? FileName
			: FileName + std::string(FMaterialSerializer::FileExtension);
	}

	/**
	 * Returns the suggested name of a material file in a folder, "" for the top of the content, with a number from 2
	 * on to tell it from the ones before.
	 */
	std::string MakeSuggestion(std::string_view Folder, int32 Number)
	{
		const std::string Suffix = Number > 1 ? std::to_string(Number) : std::string();
		const std::string FileName = std::format("{}{}{}", SuggestedName, Suffix, FMaterialSerializer::FileExtension);
		return Folder.empty() ? FileName : std::format("{}/{}", Folder, FileName);
	}

}

void FNewMaterialDialog::Open(const FEditor& Editor)
{
	OpenInFolder(Editor,
		Editor.GetProject() == nullptr ? std::string(SuggestedFolder)
									   : FUiSuggestedFile::FindFolder(Editor, SuggestedFolder));
}

void FNewMaterialDialog::OpenInFolder(const FEditor& Editor, const std::string& Folder)
{
	bWantsToOpen = true;
	bFocusField = true;
	Error.clear();

	// The first name that is free in the project. Without a project the command will say what is missing.
	PathText = MakeSuggestion(Folder, 1);
	if (Editor.GetProject() == nullptr)
	{
		return;
	}
	for (int32 Number = 2; !FUiSuggestedFile::IsFree(Editor, PathText); ++Number)
	{
		PathText = MakeSuggestion(Folder, Number);
	}
}

void FNewMaterialDialog::Draw(FUiFrame& Frame)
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

	ImGui::TextUnformatted("The file in the project's content to keep the material in:");
	if (bFocusField)
	{
		Frame.KeyboardFocus.Ask(Title);
		bFocusField = false;
	}
	ImGui::SetNextItemWidth(FUiDialog::GetFieldWidth());
	const bool bWasEntered =
		ImGui::InputText("##Path", &PathText, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
	Frame.Items.NameLastItem("NewMaterial/Path");
	FUiDialog::ShowError(Error);

	ImGui::BeginDisabled(PathText.empty());
	const bool bWasCreateClicked = ImGui::Button("Create");
	Frame.Items.NameLastItem("NewMaterial/Create");
	ImGui::EndDisabled();
	ImGui::SameLine();
	const bool bWasCancelClicked = ImGui::Button("Cancel");
	Frame.Items.NameLastItem("NewMaterial/Cancel");

	const bool bWantsToCreate = (bWasCreateClicked || bWasEntered) && !PathText.empty();
	if (bWantsToCreate)
	{
		const FCommandResult Result = FUiCommands::CreateMaterial(Frame.Editor, WithMaterialEnding(PathText));
		if (Result.HasSucceeded())
		{
			// The command names the material's file, which the Content Browser shows next.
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
