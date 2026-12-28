#include "Ui/UiCommands.h"

#include "Commands/CommandResult.h"
#include "Editor.h"
#include "Json/JsonFormat.h"
#include "Json/JsonReader.h"
#include "Json/JsonValue.h"
#include "Json/JsonWriter.h"
#include "Math/Transform.h"
#include "Object/Class.h"
#include "Object/ObjectGlobals.h"
#include "Reflection/PropertyValueTraits.h"
#include "Scene/Component.h"
#include "Scene/Entity.h"
#include "Scene/MissingComponent.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "Ui/UiAsset.h"
#include "Ui/UiClipboard.h"
#include "Ui/UiNewEntity.h"
#include "Ui/UiNewEntityPlace.h"
#include "Ui/UiText.h"
#include "Viewport/ViewportCamera.h"
#include "Viewport/ViewportDrop.h"

#include <algorithm>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace
{
	/**
	 * One thing that the user did, as a step of the history: begun where this is created and ended where it goes
	 * out of scope, whatever number of commands are given in between.
	 *
	 * A step that is still open belongs to something the user was in the middle of, such as dragging a number
	 * (FUiCommands::BeginChange). Doing something else ends that first, because steps do not nest.
	 */
	class FUserStep
	{
	public:
		FUserStep(FEditor& InEditor, std::string StepName)
			: Editor(InEditor)
		{
			Editor.EndStep();
			Editor.BeginStep(std::move(StepName));
		}

		~FUserStep()
		{
			Editor.EndStep();
		}

		FUserStep(const FUserStep&) = delete;
		FUserStep& operator=(const FUserStep&) = delete;

	private:
		FEditor& Editor;
	};

	/** Returns the arguments of a command that acts on one entity. */
	FJsonValue MakeEntityArguments(int64 EntityId)
	{
		FJsonValue Arguments = FJsonValue::MakeObject();
		Arguments.SetMember("Entity", EntityId);
		return Arguments;
	}

	/** Returns the arguments of a command that acts on a list of entities. */
	FJsonValue MakeEntitiesArguments(const std::vector<int64>& EntityIds)
	{
		FJsonValue Entities = FJsonValue::MakeArray();
		for (const int64 EntityId : EntityIds)
		{
			Entities.AddElement(EntityId);
		}

		FJsonValue Arguments = FJsonValue::MakeObject();
		Arguments.SetMember("Entities", std::move(Entities));
		return Arguments;
	}

	/**
	 * Returns the document of entities that a clipboard holds, or nothing if it holds anything else: no text, text
	 * that is no JSON, or JSON that does not say that it is a document of entities.
	 */
	std::optional<FJsonValue> ReadEntitiesDocument(const FUiClipboard& Clipboard)
	{
		FJsonValue Document;
		std::string Error;
		const bool bIsJson = FJsonReader::Parse(Clipboard.GetText(), Document, Error);
		if (!bIsJson || !FSceneSerializer::IsEntitiesDocument(Document))
		{
			return std::nullopt;
		}
		return Document;
	}

	/** The properties that the user interface sets by name: where an entity is, and what a mesh component shows. */
	constexpr std::string_view EntityTransformProperty = "RelativeTransform";
	constexpr std::string_view MeshProperty = "Mesh";

	/** Returns the arguments of Object.SetProperty. */
	FJsonValue MakePropertyArguments(int64 ObjectId, std::string_view PropertyName, const FJsonValue& Value)
	{
		FJsonValue Arguments = FJsonValue::MakeObject();
		Arguments.SetMember("Object", ObjectId);
		Arguments.SetMember("Property", PropertyName);
		Arguments.SetMember("Value", Value);
		return Arguments;
	}

	/**
	 * Gives the editor a command whose arguments the code itself has written, not the user: a refusal means that
	 * the code is wrong, and is a fatal error.
	 *
	 * @return What the command returned.
	 */
	FJsonValue ExecuteOwnCommand(FEditor& Editor, std::string_view Name, const FJsonValue& Arguments)
	{
		const FCommandResult Result = Editor.ExecuteCommand(Name, Arguments);
		WW_CHECKF(Result.HasSucceeded(),
			"The editor refused the command {}, which the user interface wrote itself: {}",
			Name,
			Result.GetError());
		return Result.GetValue();
	}
}

std::vector<int64> FUiCommands::GetTopmostEntities(const FEditor& Editor, const std::vector<int64>& EntityIds)
{
	const WScene& Scene = Editor.GetScene();
	std::vector<int64> Topmost;
	for (const int64 EntityId : EntityIds)
	{
		const WEntity* const Entity = Scene.FindEntityById(EntityId);
		if (Entity == nullptr)
		{
			continue;
		}

		const bool bIsBelowAnother = std::ranges::any_of(EntityIds,
			[&Scene, Entity](int64 OtherId) { return Entity->IsDescendantOf(Scene.FindEntityById(OtherId)); });
		if (!bIsBelowAnother)
		{
			Topmost.push_back(EntityId);
		}
	}
	return Topmost;
}

FCommandResult FUiCommands::NewProject(FEditor& Editor, const std::string& Directory, const std::string& Name)
{
	FJsonValue Arguments = FJsonValue::MakeObject();
	Arguments.SetMember("Directory", Directory);
	Arguments.SetMember("Name", Name);
	return Editor.ExecuteCommand("Project.New", Arguments);
}

FCommandResult FUiCommands::OpenProject(FEditor& Editor, const std::string& Path)
{
	FJsonValue Arguments = FJsonValue::MakeObject();
	Arguments.SetMember("Path", Path);
	return Editor.ExecuteCommand("Project.Open", Arguments);
}

void FUiCommands::NewScene(FEditor& Editor)
{
	Editor.ExecuteCommand("Scene.New", FJsonValue());
}

FCommandResult FUiCommands::SaveScene(FEditor& Editor)
{
	return Editor.ExecuteCommand("Scene.Save", FJsonValue());
}

FCommandResult FUiCommands::SaveSceneAs(FEditor& Editor, const std::string& Path)
{
	FJsonValue Arguments = FJsonValue::MakeObject();
	Arguments.SetMember("Path", Path);
	return Editor.ExecuteCommand("Scene.Save", Arguments);
}

FCommandResult FUiCommands::CreateMaterial(FEditor& Editor, const std::string& Path)
{
	FJsonValue Arguments = FJsonValue::MakeObject();
	Arguments.SetMember("Path", Path);
	return Editor.ExecuteCommand("Asset.CreateMaterial", Arguments);
}

FCommandResult FUiCommands::CreatePrefab(
	FEditor& Editor, int64 EntityId, const std::string& Path, EUiExistingFile ExistingFile)
{
	FJsonValue Arguments = FJsonValue::MakeObject();
	Arguments.SetMember("Entity", EntityId);
	Arguments.SetMember("Path", Path);
	Arguments.SetMember("Overwrite", ExistingFile == EUiExistingFile::Replace);
	return Editor.ExecuteCommand("Asset.CreatePrefab", Arguments);
}

FCommandResult FUiCommands::ImportFile(FEditor& Editor, const std::string& Source, const std::string& Folder)
{
	FJsonValue Arguments = FJsonValue::MakeObject();
	Arguments.SetMember("Source", Source);
	Arguments.SetMember("Folder", Folder);
	return Editor.ExecuteCommand("Asset.Import", Arguments);
}

FCommandResult FUiCommands::CreateFolder(FEditor& Editor, const std::string& Path)
{
	FJsonValue Arguments = FJsonValue::MakeObject();
	Arguments.SetMember("Path", Path);
	return Editor.ExecuteCommand("Asset.CreateFolder", Arguments);
}

FCommandResult FUiCommands::SaveAsset(FEditor& Editor, const std::string& AssetPath)
{
	FJsonValue Arguments = FJsonValue::MakeObject();
	Arguments.SetMember("Asset", AssetPath);
	return Editor.ExecuteCommand("Asset.Save", Arguments);
}

FCommandResult FUiCommands::OpenScene(FEditor& Editor, const std::string& Path)
{
	FJsonValue Arguments = FJsonValue::MakeObject();
	Arguments.SetMember("Path", Path);
	return Editor.ExecuteCommand("Scene.Open", Arguments);
}

FCommandResult FUiCommands::EnablePlugin(FEditor& Editor, const std::string& Name)
{
	FJsonValue Arguments = FJsonValue::MakeObject();
	Arguments.SetMember("Name", Name);
	return Editor.ExecuteCommand("Plugin.Enable", Arguments);
}

FCommandResult FUiCommands::DisablePlugin(FEditor& Editor, const std::string& Name)
{
	FJsonValue Arguments = FJsonValue::MakeObject();
	Arguments.SetMember("Name", Name);
	return Editor.ExecuteCommand("Plugin.Disable", Arguments);
}

FCommandResult FUiCommands::CreateScript(FEditor& Editor, const std::string& Name)
{
	FJsonValue Arguments = FJsonValue::MakeObject();
	Arguments.SetMember("Name", Name);
	return Editor.ExecuteCommand("Script.Create", Arguments);
}

void FUiCommands::BuildScripts(FEditor& Editor)
{
	// The user interface is being drawn: the command looks at the build once, and the frames after wait for it.
	FJsonValue Arguments = FJsonValue::MakeObject();
	Arguments.SetMember("WaitSeconds", 0.0);
	Editor.ExecuteCommand("Script.Build", Arguments);
}

std::vector<std::string> FUiCommands::ListScenes(FEditor& Editor)
{
	std::vector<std::string> Scenes;
	// Without a project there are no scenes of one to list, which the command would say by failing.
	if (Editor.GetProject() == nullptr)
	{
		return Scenes;
	}

	const FCommandResult Result = Editor.ExecuteCommand("Scene.List", FJsonValue());
	if (Result.HasSucceeded())
	{
		for (const FJsonValue& Scene : Result.GetValue().GetElements())
		{
			Scenes.push_back(Scene.GetString());
		}
	}
	return Scenes;
}

std::vector<std::string> FUiCommands::ListAssetFiles(FEditor& Editor)
{
	std::vector<std::string> Files;
	const FCommandResult Result = Editor.ExecuteCommand("Asset.List", FJsonValue());
	if (Result.HasSucceeded())
	{
		for (const FJsonValue& File : Result.GetValue().GetElements())
		{
			Files.push_back(File.GetString());
		}
	}
	return Files;
}

std::optional<std::vector<FUiAsset>> FUiCommands::DescribeAssetFile(
	FEditor& Editor, const std::string& File, std::string& OutError)
{
	FJsonValue Arguments = FJsonValue::MakeObject();
	Arguments.SetMember("File", File);
	const FCommandResult Result = Editor.ExecuteCommand("Asset.Describe", Arguments);
	if (!Result.HasSucceeded())
	{
		OutError = Result.GetError();
		return std::nullopt;
	}

	std::vector<FUiAsset> Assets;
	for (const FJsonValue& Asset : Result.GetValue().FindMember("Assets")->GetElements())
	{
		Assets.push_back({Asset.FindMember("Path")->GetString(), Asset.FindMember("Class")->GetString()});
	}
	return Assets;
}

void FUiCommands::Undo(FEditor& Editor)
{
	// With nothing to undo, or while a game plays, the command would fail, and a key that is pressed once too often
	// is no failure worth a line in the log. A game is asked about first: during one, a step stays open (FEditor).
	if (Editor.IsPlaying())
	{
		return;
	}
	// What a step that is open has changed is a step of its own once it ends, and is undone too; one that has changed
	// nothing, as a press on a handle that has not moved yet, is none, and leaves nothing to undo.
	EndChange(Editor);
	if (Editor.GetHistory().CanUndo())
	{
		Editor.ExecuteCommand("Edit.Undo", FJsonValue());
	}
}

void FUiCommands::Redo(FEditor& Editor)
{
	// While a step is open, as in the middle of a drag, nothing is redone: what the step changes takes the place of
	// what could have been redone, and a redo would end the step and then fail.
	if (!Editor.IsPlaying() && !Editor.IsStepOpen() && Editor.GetHistory().CanRedo())
	{
		Editor.ExecuteCommand("Edit.Redo", FJsonValue());
	}
}

void FUiCommands::StartPlay(FEditor& Editor)
{
	// A change that the user is in the middle of is one of the scene being edited, and ends before the game begins.
	EndChange(Editor);
	ExecuteOwnCommand(Editor, "Play.Start", FJsonValue());
}

void FUiCommands::PausePlay(FEditor& Editor)
{
	ExecuteOwnCommand(Editor, "Play.Pause", FJsonValue());
}

void FUiCommands::ResumePlay(FEditor& Editor)
{
	ExecuteOwnCommand(Editor, "Play.Resume", FJsonValue());
}

void FUiCommands::StepPlay(FEditor& Editor, int32 FrameCount)
{
	FJsonValue Arguments = FJsonValue::MakeObject();
	Arguments.SetMember("Frames", FrameCount);
	ExecuteOwnCommand(Editor, "Play.Step", Arguments);
}

void FUiCommands::StopPlay(FEditor& Editor)
{
	// A change that the user is in the middle of is one of the game's copy, which goes.
	EndChange(Editor);
	ExecuteOwnCommand(Editor, "Play.Stop", FJsonValue());
}

void FUiCommands::SetSelection(FEditor& Editor, const std::vector<int64>& EntityIds)
{
	Editor.ExecuteCommand("Selection.Set", MakeEntitiesArguments(EntityIds));
}

void FUiCommands::ToggleSelection(FEditor& Editor, int64 EntityId)
{
	std::vector<int64> Selection = Editor.GetSelection();
	const auto Selected = std::ranges::find(Selection, EntityId);
	if (Selected == Selection.end())
	{
		Selection.push_back(EntityId);
	}
	else
	{
		Selection.erase(Selected);
	}
	SetSelection(Editor, Selection);
}

void FUiCommands::SetHidden(FEditor& Editor, const std::vector<int64>& EntityIds)
{
	Editor.ExecuteCommand("Viewport.SetHidden", MakeEntitiesArguments(EntityIds));
}

void FUiCommands::ToggleHidden(FEditor& Editor, int64 EntityId)
{
	std::vector<int64> Hidden = Editor.GetHiddenEntities();
	const auto Found = std::ranges::find(Hidden, EntityId);
	if (Found == Hidden.end())
	{
		Hidden.push_back(EntityId);
	}
	else
	{
		Hidden.erase(Found);
	}
	SetHidden(Editor, Hidden);
}

std::optional<int64> FUiCommands::CreateEntity(FEditor& Editor, const std::string& Name, std::optional<int64> ParentId)
{
	FJsonValue Arguments = FJsonValue::MakeObject();
	Arguments.SetMember("Name", Name);
	if (ParentId.has_value())
	{
		Arguments.SetMember("Parent", *ParentId);
	}

	const FUserStep Step(Editor, "Create Entity");
	const FCommandResult Result = Editor.ExecuteCommand("Entity.Create", Arguments);
	if (!Result.HasSucceeded())
	{
		return std::nullopt;
	}

	const int64 EntityId = Result.GetValue().FindMember("Id")->GetInteger();
	SetSelection(Editor, {EntityId});
	return EntityId;
}

void FUiCommands::RenameEntity(FEditor& Editor, int64 EntityId, const std::string& Name)
{
	FJsonValue Arguments = MakeEntityArguments(EntityId);
	Arguments.SetMember("Name", Name);

	const FUserStep Step(Editor, "Rename");
	Editor.ExecuteCommand("Entity.Rename", Arguments);
}

void FUiCommands::DeleteEntities(FEditor& Editor, const std::vector<int64>& EntityIds)
{
	const FUserStep Step(Editor, "Delete");
	for (const int64 EntityId : GetTopmostEntities(Editor, EntityIds))
	{
		Editor.ExecuteCommand("Entity.Delete", MakeEntityArguments(EntityId));
	}
}

void FUiCommands::DuplicateEntities(FEditor& Editor, const std::vector<int64>& EntityIds)
{
	const std::vector<int64> Originals = GetTopmostEntities(Editor, EntityIds);
	if (Originals.empty())
	{
		return;
	}

	const FUserStep Step(Editor, "Duplicate");
	CopyEntities(Editor, Originals);
}

std::vector<std::optional<int64>> FUiCommands::CopyEntities(FEditor& Editor, const std::vector<int64>& EntityIds)
{
	std::vector<std::optional<int64>> Copies;
	std::vector<int64> NewSelection;
	for (const int64 EntityId : EntityIds)
	{
		const FCommandResult Result = Editor.ExecuteCommand("Entity.Duplicate", MakeEntityArguments(EntityId));
		if (Result.HasSucceeded())
		{
			const int64 CopyId = Result.GetValue().FindMember("Id")->GetInteger();
			Copies.emplace_back(CopyId);
			NewSelection.push_back(CopyId);
		}
		else
		{
			Copies.emplace_back(std::nullopt);
		}
	}

	// The copies are what the user goes on to work with, as after a paste.
	SetSelection(Editor, NewSelection);
	return Copies;
}

void FUiCommands::CopyEntitiesToClipboard(FEditor& Editor, FUiClipboard& Clipboard, const std::vector<int64>& EntityIds)
{
	// With nothing to copy, the clipboard keeps what it holds, as it does in other programs.
	const std::vector<int64> Originals = GetTopmostEntities(Editor, EntityIds);
	if (Originals.empty())
	{
		return;
	}

	// As text that a person can read, which is what another program shows when it is pasted there.
	const FJsonValue Document = ExecuteOwnCommand(Editor, "Entity.Copy", MakeEntitiesArguments(Originals));
	Clipboard.SetText(FJsonWriter::Write(Document, EJsonFormat::Pretty));
}

bool FUiCommands::CanPasteEntities(const FUiClipboard& Clipboard)
{
	return ReadEntitiesDocument(Clipboard).has_value();
}

void FUiCommands::PasteEntitiesFromClipboard(FEditor& Editor, const FUiClipboard& Clipboard)
{
	// Whatever else the clipboard holds, as text that was copied in another program, is nothing to paste here, and a
	// key that is pressed for it no failure worth a line in the log.
	std::optional<FJsonValue> Document = ReadEntitiesDocument(Clipboard);
	if (!Document.has_value())
	{
		return;
	}

	FJsonValue Arguments = FJsonValue::MakeObject();
	Arguments.SetMember("Document", std::move(*Document));

	// A document that cannot be read as a whole, as one that a later version of the editor wrote, is refused: the
	// editor logs why.
	const FUserStep Step(Editor, "Paste");
	const FCommandResult Result = Editor.ExecuteCommand("Entity.Paste", Arguments);
	if (!Result.HasSucceeded())
	{
		return;
	}

	std::vector<int64> Copies;
	for (const FJsonValue& Copy : Result.GetValue().FindMember("Entities")->GetElements())
	{
		Copies.push_back(Copy.GetInteger());
	}
	// The copies are what the user goes on to work with. A document without entities leaves what is selected.
	if (!Copies.empty())
	{
		SetSelection(Editor, Copies);
	}
}

void FUiCommands::AttachEntities(FEditor& Editor, const std::vector<int64>& EntityIds, std::optional<int64> ParentId)
{
	const FUserStep Step(Editor, "Attach");
	for (const int64 EntityId : GetTopmostEntities(Editor, EntityIds))
	{
		FJsonValue Arguments = MakeEntityArguments(EntityId);
		if (ParentId.has_value())
		{
			Arguments.SetMember("Parent", *ParentId);
		}
		Editor.ExecuteCommand("Entity.SetParent", Arguments);
	}
}

bool FUiCommands::CanAttachEntities(
	const FEditor& Editor, const std::vector<int64>& EntityIds, std::optional<int64> ParentId)
{
	if (!ParentId.has_value())
	{
		return true;
	}

	const WScene& Scene = Editor.GetScene();
	const WEntity* const Parent = Scene.FindEntityById(*ParentId);
	if (Parent == nullptr)
	{
		return false;
	}
	return std::ranges::none_of(EntityIds,
		[&Scene, Parent, &ParentId](int64 EntityId)
		{ return EntityId == *ParentId || Parent->IsDescendantOf(Scene.FindEntityById(EntityId)); });
}

void FUiCommands::AddEntity(FEditor& Editor, const FUiNewEntity& NewEntity)
{
	const FUserStep Step(Editor, std::format("Add {}", NewEntity.Name));

	FJsonValue CreateArguments = FJsonValue::MakeObject();
	CreateArguments.SetMember("Name", NewEntity.Name);
	const int64 EntityId = ExecuteOwnCommand(Editor, "Entity.Create", CreateArguments).FindMember("Id")->GetInteger();

	FTransform Transform;
	const FViewportCamera& Camera = Editor.GetViewportCamera();
	if (NewEntity.Place == EUiNewEntityPlace::ViewportCamera)
	{
		// Exactly where the viewport's camera is and turned as it is, so that a camera put there sees what the
		// viewport shows.
		Transform.Location = Camera.Location;
		Transform.Rotation = Camera.GetRotation();
	}
	else
	{
		// What the user looks at is where the new thing goes: there it is in sight, wherever the camera has been
		// flown to. To the centimetre, so that its place reads as a number someone might have typed.
		Transform.Location = FViewportDrop::RoundToCentimetre(Camera.GetFocusPoint());
		Transform.Rotation = NewEntity.Rotation.ToQuat();
	}
	ExecuteOwnCommand(Editor,
		"Object.SetProperty",
		MakePropertyArguments(EntityId, EntityTransformProperty, TPropertyValueTraits<FTransform>::ToJson(Transform)));

	if (!NewEntity.ComponentClassName.empty())
	{
		FJsonValue AddArguments = MakeEntityArguments(EntityId);
		AddArguments.SetMember("Class", NewEntity.ComponentClassName);
		const int64 ComponentId =
			ExecuteOwnCommand(Editor, "Component.Add", AddArguments).FindMember("Id")->GetInteger();
		if (!NewEntity.MeshPath.empty())
		{
			ExecuteOwnCommand(Editor,
				"Object.SetProperty",
				MakePropertyArguments(ComponentId, MeshProperty, FJsonValue(NewEntity.MeshPath)));
		}
	}
	SetSelection(Editor, {EntityId});
}

void FUiCommands::FocusSelection(FEditor& Editor)
{
	// With nothing selected there is nothing to look at, which the command would say by failing.
	if (!Editor.GetSelection().empty())
	{
		Editor.ExecuteCommand("Viewport.Focus", FJsonValue());
	}
}

void FUiCommands::PlaceAsset(FEditor& Editor,
	const std::string& AssetPath,
	const std::string& EntityName,
	const FVector& Location,
	const std::optional<FVector3f>& Normal)
{
	FJsonValue Arguments = FJsonValue::MakeObject();
	Arguments.SetMember("Asset", AssetPath);
	Arguments.SetMember("Location", TPropertyValueTraits<FVector>::ToJson(Location));
	if (Normal.has_value())
	{
		Arguments.SetMember("Normal", TPropertyValueTraits<FVector3f>::ToJson(*Normal));
	}

	// The asset's file may be one that cannot be read, which only placing it finds: the editor logs why.
	const FUserStep Step(Editor, std::format("Place {}", EntityName));
	const FCommandResult Result = Editor.ExecuteCommand("Asset.Place", Arguments);
	if (Result.HasSucceeded())
	{
		SetSelection(Editor, {Result.GetValue().FindMember("Id")->GetInteger()});
	}
}

void FUiCommands::SetAssetReference(
	FEditor& Editor, int64 ComponentId, std::string_view PropertyName, const std::string& AssetPath)
{
	const FUserStep Step(Editor, std::format("Set {}", FUiText::MakePropertyLabel(PropertyName)));
	Editor.ExecuteCommand(
		"Object.SetProperty", MakePropertyArguments(ComponentId, PropertyName, FJsonValue(AssetPath)));
}

void FUiCommands::AddComponent(FEditor& Editor, int64 EntityId, const std::string& ClassName)
{
	FJsonValue Arguments = MakeEntityArguments(EntityId);
	Arguments.SetMember("Class", ClassName);

	const FUserStep Step(Editor, std::format("Add {}", FUiText::MakeClassLabel(ClassName)));
	Editor.ExecuteCommand("Component.Add", Arguments);
}

void FUiCommands::RemoveComponent(FEditor& Editor, int64 ComponentId)
{
	// The step is named after what is removed, which only the component itself knows.
	std::string StepName = "Remove Component";
	if (const WComponent* const Component = Editor.GetScene().FindComponentById(ComponentId))
	{
		const WMissingComponent* const Missing = Cast<WMissingComponent>(Component);
		const std::string& ClassName =
			Missing != nullptr ? Missing->GetMissingClassName() : Component->GetClass()->GetName();
		StepName = std::format("Remove {}", FUiText::MakeClassLabel(ClassName));
	}

	FJsonValue Arguments = FJsonValue::MakeObject();
	Arguments.SetMember("Component", ComponentId);

	const FUserStep Step(Editor, std::move(StepName));
	Editor.ExecuteCommand("Component.Remove", Arguments);
}

void FUiCommands::BeginChange(FEditor& Editor, std::string StepName)
{
	// A change that was under way is over when the user begins another.
	Editor.EndStep();
	Editor.BeginStep(std::move(StepName));
}

void FUiCommands::EndChange(FEditor& Editor)
{
	Editor.EndStep();
}

void FUiCommands::SetProperty(FEditor& Editor, int64 ObjectId, const std::string& PropertyName, const FJsonValue& Value)
{
	Editor.ExecuteCommand("Object.SetProperty", MakePropertyArguments(ObjectId, PropertyName, Value));
}

void FUiCommands::SetAssetProperty(
	FEditor& Editor, const std::string& AssetPath, const std::string& PropertyName, const FJsonValue& Value)
{
	FJsonValue Arguments = FJsonValue::MakeObject();
	Arguments.SetMember("Asset", AssetPath);
	Arguments.SetMember("Property", PropertyName);
	Arguments.SetMember("Value", Value);
	Editor.ExecuteCommand("Asset.SetProperty", Arguments);
}

void FUiCommands::SetEntityTransform(FEditor& Editor, int64 EntityId, const FTransform& Transform)
{
	Editor.ExecuteCommand("Object.SetProperty",
		MakePropertyArguments(EntityId, EntityTransformProperty, TPropertyValueTraits<FTransform>::ToJson(Transform)));
}
