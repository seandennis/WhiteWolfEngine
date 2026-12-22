#include "Ui/Dialogs/CreatePrefabDialog.h"

#include "Assets/AssetManager.h"
#include "Assets/AssetPath.h"
#include "Commands/CommandResult.h"
#include "Core/FileHelper.h"
#include "Editor.h"
#include "Json/JsonValue.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "Ui/Dialogs/UiDialog.h"
#include "Ui/Dialogs/UiSuggestedFile.h"
#include "Ui/ImGuiLibrary.h"
#include "Ui/UiCommands.h"
#include "Ui/UiExistingFile.h"
#include "Ui/UiFrame.h"
#include "Ui/UiItems.h"
#include "Ui/UiKeyboardFocus.h"
#include "Ui/UiRequests.h"

#include <algorithm>
#include <format>
#include <optional>
#include <string>
#include <string_view>

namespace
{
	constexpr const char* Title = "Create Prefab";

	/** Where a new prefab is suggested to go, and what it is called where the entity's name cannot name its file. */
	constexpr std::string_view SuggestedFolder = "Prefabs";
	constexpr std::string_view FallbackName = "NewPrefab";

	/**
	 * The characters that no name of a file of Windows holds, beside those below the space: "/" would also put the file
	 * into a folder, which the entity's name does not mean.
	 */
	constexpr std::string_view CharactersOutOfFileNames = "<>:\"/\\|?*";

	/** Returns the name of a file with the ending of prefab files, which it is given if it does not have it. */
	std::string WithPrefabEnding(const std::string& FileName)
	{
		return FSceneSerializer::IsPrefabFile(FFileHelper::PathFromUtf8(FileName))
			? FileName
			: FileName + std::string(FSceneSerializer::PrefabFileExtension);
	}

	/**
	 * Returns the suggested file of a prefab in a folder, with a number from 2 on after its name to tell it from the
	 * ones before.
	 */
	std::string MakeSuggestion(std::string_view Folder, std::string_view Name, int32 Number)
	{
		const std::string Suffix = Number > 1 ? std::to_string(Number) : std::string();
		return std::format("{}/{}{}{}", Folder, Name, Suffix, FSceneSerializer::PrefabFileExtension);
	}

	/** Returns true if a name could be the name of a file by itself, in no folder: it has no character that is not. */
	bool CanNameFile(std::string_view Name)
	{
		const bool bHasControlCharacter =
			std::ranges::any_of(Name, [](char Character) { return static_cast<unsigned char>(Character) < ' '; });
		return !Name.empty() && !bHasControlCharacter && Name.find_first_of(CharactersOutOfFileNames) == Name.npos;
	}

	/**
	 * Returns true if Asset.CreatePrefab takes a path, as far as it looks at the path before it writes: an asset path
	 * without a key, free of the names of devices (D-098) and spelt as the project spells what of it is there.
	 */
	bool IsTakenByCommand(const std::string& File)
	{
		std::string Error;
		const std::optional<FAssetPath> Path = FAssetPath::Parse(File, Error);
		return Path.has_value() && Path->Key.empty() &&
			FFileHelper::IsFreeOfDeviceNames(FAssetManager::GetPathOfAssetFile(Path->File), Error) &&
			FAssetManager::HasFileSystemSpelling(Path->File, Error);
	}
}

void FCreatePrefabDialog::Open(const FEditor& Editor, int64 EntityId)
{
	bWantsToOpen = true;
	bFocusField = true;
	RootEntityId = EntityId;
	// Nothing is written over unless the user ticks the box anew: what was ticked for one file is not for the next.
	bReplaceFile = false;
	Error.clear();

	// Without a project the command will say what is missing.
	if (Editor.GetProject() == nullptr)
	{
		PathText = MakeSuggestion(SuggestedFolder, FallbackName, 1);
		return;
	}

	// The entity's name where it names a file that the command takes, in the folder of prefabs as the project spells
	// it, and otherwise a name of the window's own.
	const std::string Folder = FUiSuggestedFile::FindFolder(Editor, SuggestedFolder);
	const WEntity* const Entity = Editor.GetScene().FindEntityById(EntityId);
	std::string Name(FallbackName);
	if (Entity != nullptr && CanNameFile(Entity->GetName()) &&
		IsTakenByCommand(MakeSuggestion(Folder, Entity->GetName(), 1)))
	{
		Name = Entity->GetName();
	}
	PathText = MakeSuggestion(Folder, Name, 1);

	// A folder whose names the command refuses for every file in it leaves the window's own name as it is, which the
	// command then says why it does not take.
	if (!IsTakenByCommand(PathText))
	{
		return;
	}

	// The first name that is free in the project. Of the names after the first, only those of devices are refused, as
	// "COM2" is, of which there are a few: the folder and the name are the same for every number.
	for (int32 Number = 2; !FUiSuggestedFile::IsFree(Editor, PathText) || !IsTakenByCommand(PathText); ++Number)
	{
		PathText = MakeSuggestion(Folder, Name, Number);
	}
}

void FCreatePrefabDialog::Draw(FUiFrame& Frame)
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

	ImGui::TextUnformatted("The file in the project's content to keep the prefab in:");
	if (bFocusField)
	{
		Frame.KeyboardFocus.Ask(Title);
		bFocusField = false;
	}
	ImGui::SetNextItemWidth(FUiDialog::GetFieldWidth());
	const bool bWasEntered =
		ImGui::InputText("##Path", &PathText, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
	Frame.Items.NameLastItem("CreatePrefab/Path");
	// The box is the question whether a prefab that is there is to be written over, which cannot be undone.
	ImGui::Checkbox("Replace the file if it is there", &bReplaceFile);
	Frame.Items.NameLastItem("CreatePrefab/Replace");
	if (!Error.empty())
	{
		FUiDialog::ShowError(Error);
		Frame.Items.NameLastItem("CreatePrefab/Error");
	}

	ImGui::BeginDisabled(PathText.empty());
	const bool bWasCreateClicked = ImGui::Button("Create");
	Frame.Items.NameLastItem("CreatePrefab/Create");
	ImGui::EndDisabled();
	ImGui::SameLine();
	const bool bWasCancelClicked = ImGui::Button("Cancel");
	Frame.Items.NameLastItem("CreatePrefab/Cancel");

	const bool bWantsToCreate = (bWasCreateClicked || bWasEntered) && !PathText.empty();
	if (bWantsToCreate)
	{
		const EUiExistingFile ExistingFile = bReplaceFile ? EUiExistingFile::Replace : EUiExistingFile::Keep;
		const FCommandResult Result =
			FUiCommands::CreatePrefab(Frame.Editor, RootEntityId, WithPrefabEnding(PathText), ExistingFile);
		if (Result.HasSucceeded())
		{
			// The command names the prefab's file, which the Content Browser shows next.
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
