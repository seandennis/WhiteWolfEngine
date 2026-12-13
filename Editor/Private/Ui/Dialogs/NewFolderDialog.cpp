#include "Ui/Dialogs/NewFolderDialog.h"

#include "Commands/CommandResult.h"
#include "Core/FileHelper.h"
#include "Editor.h"
#include "Json/JsonValue.h"
#include "Ui/Dialogs/UiDialog.h"
#include "Ui/ImGuiLibrary.h"
#include "Ui/UiCommands.h"
#include "Ui/UiFrame.h"
#include "Ui/UiItems.h"
#include "Ui/UiKeyboardFocus.h"
#include "Ui/UiRequests.h"

#include <filesystem>
#include <format>
#include <string_view>
#include <system_error>

namespace
{
	constexpr const char* Title = "New Folder";

	/** What a new folder is called if that name is free. */
	constexpr std::string_view SuggestedName = "NewFolder";

	/** Returns the suggested path of a folder in another, with a number from 2 on to tell it from the ones before. */
	std::string MakeSuggestion(const std::string& Parent, int32 Number)
	{
		const std::string Suffix = Number > 1 ? std::to_string(Number) : std::string();
		return Parent.empty() ? std::format("{}{}", SuggestedName, Suffix)
							  : std::format("{}/{}{}", Parent, SuggestedName, Suffix);
	}

	/** Returns true if no file or folder of the project has a path, as the file system finds it. */
	bool IsFree(const FEditor& Editor, const std::string& Path)
	{
		std::error_code ErrorCode;
		return !std::filesystem::exists(Editor.ResolveFilePath(FFileHelper::PathFromUtf8(Path)), ErrorCode);
	}
}

void FNewFolderDialog::Open(const FEditor& Editor, const std::string& Parent)
{
	bWantsToOpen = true;
	bFocusField = true;
	Error.clear();

	// The first name that is free in the project. Without a project the command will say what is missing.
	PathText = MakeSuggestion(Parent, 1);
	if (Editor.GetProject() == nullptr)
	{
		return;
	}
	for (int32 Number = 2; !IsFree(Editor, PathText); ++Number)
	{
		PathText = MakeSuggestion(Parent, Number);
	}
}

void FNewFolderDialog::Draw(FUiFrame& Frame)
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

	ImGui::TextUnformatted("The folder to make in the project's content:");
	if (bFocusField)
	{
		Frame.KeyboardFocus.Ask(Title);
		bFocusField = false;
	}
	ImGui::SetNextItemWidth(FUiDialog::GetFieldWidth());
	const bool bWasEntered =
		ImGui::InputText("##Path", &PathText, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
	Frame.Items.NameLastItem("NewFolder/Path");
	FUiDialog::ShowError(Error);

	ImGui::BeginDisabled(PathText.empty());
	const bool bWasCreateClicked = ImGui::Button("Create");
	Frame.Items.NameLastItem("NewFolder/Create");
	ImGui::EndDisabled();
	ImGui::SameLine();
	const bool bWasCancelClicked = ImGui::Button("Cancel");
	Frame.Items.NameLastItem("NewFolder/Cancel");

	const bool bWantsToCreate = (bWasCreateClicked || bWasEntered) && !PathText.empty();
	if (bWantsToCreate)
	{
		const FCommandResult Result = FUiCommands::CreateFolder(Frame.Editor, PathText);
		if (Result.HasSucceeded())
		{
			// The command names the folder that it made, which the Content Browser shows next.
			const FJsonValue* const Folder = Result.GetValue().FindMember("Folder");
			WW_CHECK(Folder != nullptr && Folder->IsString());
			Frame.Requests.ContentToSelect = Folder->GetString();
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
