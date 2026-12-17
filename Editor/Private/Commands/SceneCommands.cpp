#include "Commands/SceneCommands.h"

#include "Assets/ContentIndex.h"
#include "Commands/CommandEffect.h"
#include "Commands/CommandRegistry.h"
#include "Commands/CommandWhilePlaying.h"
#include "Core/FileHelper.h"
#include "Editor.h"
#include "Json/JsonValue.h"
#include "Object/Class.h"
#include "Object/ObjectGlobals.h"
#include "Project/Project.h"
#include "Scene/Component.h"
#include "Scene/Entity.h"
#include "Scene/MissingComponent.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"

#include <filesystem>
#include <format>
#include <string>
#include <utility>
#include <vector>

namespace
{
	/** Returns an entity with its components and, below it, its children, as Scene.GetHierarchy shows them. */
	FJsonValue DescribeEntity(const WEntity& Entity)
	{
		FJsonValue ComponentList = FJsonValue::MakeArray();
		for (const TObjectPtr<WComponent>& Component : Entity.GetComponents())
		{
			FJsonValue ComponentJson = FJsonValue::MakeObject();
			ComponentJson.SetMember("Id", Component->GetId());
			// A component whose class this build does not have is shown as what it was saved as, with the plugin that
			// it misses if the scene file names one.
			if (const WMissingComponent* const Missing = Cast<WMissingComponent>(Component.Get()))
			{
				ComponentJson.SetMember("Class", Missing->GetMissingClassName());
				if (!Missing->GetMissingPluginName().empty())
				{
					ComponentJson.SetMember("Plugin", Missing->GetMissingPluginName());
				}
				ComponentJson.SetMember("Missing", true);
			}
			else
			{
				const WClass& Class = *Component->GetClass();
				ComponentJson.SetMember("Class", Class.GetName());
				if (!Class.GetPluginName().empty())
				{
					ComponentJson.SetMember("Plugin", Class.GetPluginName());
				}
			}
			ComponentList.AddElement(std::move(ComponentJson));
		}

		FJsonValue ChildList = FJsonValue::MakeArray();
		for (const TObjectPtr<WEntity>& Child : Entity.GetChildren())
		{
			ChildList.AddElement(DescribeEntity(*Child));
		}

		FJsonValue EntityJson = FJsonValue::MakeObject();
		EntityJson.SetMember("Id", Entity.GetId());
		EntityJson.SetMember("Name", Entity.GetName());
		EntityJson.SetMember("Components", std::move(ComponentList));
		EntityJson.SetMember("Children", std::move(ChildList));
		return EntityJson;
	}

	FCommandResult NewScene(FEditor& Editor, const FCommandArguments& Arguments)
	{
		WScene* const Scene = NewObject<WScene>();
		Scene->SetName(Arguments.Has("Name") ? Arguments.GetString("Name") : std::string(FEditor::DefaultSceneName));
		Editor.SetScene(*Scene, std::filesystem::path());
		return FCommandResult::Success();
	}

	FCommandResult OpenScene(FEditor& Editor, const FCommandArguments& Arguments)
	{
		std::filesystem::path Path = Editor.ResolveFilePath(FFileHelper::PathFromUtf8(Arguments.GetString("Path")));

		std::string Error;
		std::vector<std::string> Warnings;
		WScene* const Scene = FSceneSerializer::LoadFromFile(Path, Error, &Warnings);
		if (Scene == nullptr)
		{
			return FCommandResult::Failure(std::format("The scene was not opened: {}.", Error));
		}
		Editor.SetScene(*Scene, std::move(Path));

		FJsonValue WarningList = FJsonValue::MakeArray();
		for (std::string& Warning : Warnings)
		{
			WarningList.AddElement(std::move(Warning));
		}
		FJsonValue Value = FJsonValue::MakeObject();
		Value.SetMember("Warnings", std::move(WarningList));
		return FCommandResult::Success(std::move(Value));
	}

	FCommandResult SaveScene(FEditor& Editor, const FCommandArguments& Arguments)
	{
		std::filesystem::path Path = Arguments.Has("Path")
			? Editor.ResolveFilePath(FFileHelper::PathFromUtf8(Arguments.GetString("Path")))
			: Editor.GetScenePath();
		if (Path.empty())
		{
			return FCommandResult::Failure(
				"The scene has no file yet. Give the argument \"Path\" to say where to save it.");
		}

		std::string Error;
		if (!FSceneSerializer::SaveToFile(Editor.GetScene(), Path, Error))
		{
			return FCommandResult::Failure(std::format("The scene was not saved: {}.", Error));
		}
		Editor.NoteContentChange();

		// The scene is saved, and its materials may not be: whoever saves should not take the one for the other.
		FJsonValue UnsavedAssets = FJsonValue::MakeArray();
		for (std::string& AssetPath : Editor.GetEditedAssets().GetUnsaved())
		{
			UnsavedAssets.AddElement(std::move(AssetPath));
		}
		FJsonValue Value = FJsonValue::MakeObject();
		Value.SetMember("Path", FFileHelper::PathToUtf8(Path));
		Value.SetMember("UnsavedAssets", std::move(UnsavedAssets));
		Editor.SetScenePath(std::move(Path));
		return FCommandResult::Success(std::move(Value));
	}

	FCommandResult ListScenes(FEditor& Editor, const FCommandArguments& /*Arguments*/)
	{
		const FProject* const Project = Editor.GetProject();
		if (Project == nullptr)
		{
			return FCommandResult::Failure("No project is open, and it is the scenes of a project that are listed. "
										   "Create one with Project.New or open one with Project.Open.");
		}

		// As paths that Scene.Open takes: relative to the content directory, with forward slashes.
		FJsonValue List = FJsonValue::MakeArray();
		for (std::string& File : FContentIndex::Read(Project->GetContentDirectory()).GetSceneFiles())
		{
			List.AddElement(std::move(File));
		}
		return FCommandResult::Success(std::move(List));
	}

	FCommandResult GetHierarchy(FEditor& Editor, const FCommandArguments& /*Arguments*/)
	{
		const WScene& Scene = Editor.GetScene();

		FJsonValue EntityList = FJsonValue::MakeArray();
		for (const TObjectPtr<WEntity>& Entity : Scene.GetRootEntities())
		{
			EntityList.AddElement(DescribeEntity(*Entity));
		}

		FJsonValue Value = FJsonValue::MakeObject();
		Value.SetMember("Name", Scene.GetName());
		Value.SetMember("Path", FFileHelper::PathToUtf8(Editor.GetScenePath()));
		Value.SetMember("Playing", Editor.IsPlaying());
		Value.SetMember("Entities", std::move(EntityList));
		return FCommandResult::Success(std::move(Value));
	}
}

void FSceneCommands::Register(FCommandRegistry& Registry)
{
	Registry.Register(
		{"Scene.New",
			"Replaces the scene being edited with an empty one. What was not saved of the old scene is lost, and "
			"Edit.Undo does not bring it back. Changes to materials stay, saved or not, though Edit.Undo no longer "
			"takes them back.",
			{FCommandParameter::Optional(
				"Name", ECommandArgumentType::String, "The name of the new scene. \"Untitled\" if left out.")},
			ECommandEffect::ChangesScene,
			ECommandWhilePlaying::Refused},
		NewScene);

	Registry.Register(
		{"Scene.Open",
			"Replaces the scene being edited with one loaded from a scene file. What was not saved of the old scene "
			"is lost, and Edit.Undo does not bring it back. Changes to materials stay, saved or not, though Edit.Undo "
			"no longer takes them back. Returns the warnings about values in the file that could not be loaded.",
			{FCommandParameter::Required("Path",
				ECommandArgumentType::String,
				"The scene file to load. A relative path is relative to the content directory of the project, if one "
				"is open.")},
			ECommandEffect::ChangesScene,
			ECommandWhilePlaying::Refused},
		OpenScene);

	Registry.Register(
		{"Scene.Save",
			"Saves the scene being edited to a scene file, which becomes the scene's file. Returns its path, and the "
			"asset paths of the materials whose changes are not written to their files yet (\"UnsavedAssets\"): this "
			"command saves the scene, and Asset.Save saves each of those.",
			{FCommandParameter::Optional("Path",
				ECommandArgumentType::String,
				"The file to save to, for example \"Scenes/Level1.wwscene\": Scene.List finds the files whose names "
				"end in \".wwscene\". A relative path is relative to the content directory of the project, if one is "
				"open. The file the scene was opened from or last saved to if left out.")},
			ECommandEffect::LeavesScene,
			ECommandWhilePlaying::Refused},
		SaveScene);

	Registry.Register(
		{"Scene.List",
			"Returns the scene files of the project: the files in its content directory whose names end in "
			"\".wwscene\", as paths that Scene.Open takes, in the order of the names. A link to a file is not listed, "
			"and neither is a file whose name no text can hold, which a warning in the log names.",
			{},
			ECommandEffect::LeavesScene},
		ListScenes);

	Registry.Register(
		{"Scene.GetHierarchy",
			"Returns the name and file of the scene being edited and the tree of its entities: each with its "
			"identifier, name, components (identifier and class) and children. A component of a class of a plugin "
			"names the plugin (\"Plugin\"), and one whose class is not available, as when its plugin is not enabled, "
			"says so (\"Missing\") and is kept as the scene file has it. While a game plays (\"Playing\"), the "
			"entities are those of the game's copy of the scene.",
			{},
			ECommandEffect::LeavesScene},
		GetHierarchy);
}
