#include "Commands/EntityCommands.h"

#include "Commands/CommandEffect.h"
#include "Commands/CommandRegistry.h"
#include "Commands/CommandTargets.h"
#include "Editor.h"
#include "Json/JsonValue.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "Scene/TransformRule.h"

#include <format>
#include <string>
#include <utility>
#include <vector>

namespace
{
	FCommandResult CreateEntity(FEditor& Editor, const FCommandArguments& Arguments)
	{
		WEntity* Parent = nullptr;
		if (Arguments.Has("Parent"))
		{
			std::string Error;
			Parent = FCommandTargets::FindEntity(Editor, Arguments.GetInteger("Parent"), Error);
			if (Parent == nullptr)
			{
				return FCommandResult::Failure(std::move(Error));
			}
		}

		const WEntity* const Entity = Editor.GetScene().CreateEntity(Arguments.GetString("Name"), Parent);
		if (Entity == nullptr)
		{
			return FCommandResult::Failure("The scene refused to create the entity; the log says why.");
		}

		FJsonValue Value = FJsonValue::MakeObject();
		Value.SetMember("Id", Entity->GetId());
		return FCommandResult::Success(std::move(Value));
	}

	FCommandResult DeleteEntity(FEditor& Editor, const FCommandArguments& Arguments)
	{
		std::string Error;
		WEntity* const Entity = FCommandTargets::FindEntity(Editor, Arguments.GetInteger("Entity"), Error);
		if (Entity == nullptr)
		{
			return FCommandResult::Failure(std::move(Error));
		}

		Entity->Destroy();
		return FCommandResult::Success();
	}

	FCommandResult DuplicateEntity(FEditor& Editor, const FCommandArguments& Arguments)
	{
		std::string Error;
		const WEntity* const Entity = FCommandTargets::FindEntity(Editor, Arguments.GetInteger("Entity"), Error);
		if (Entity == nullptr)
		{
			return FCommandResult::Failure(std::move(Error));
		}

		const WEntity* const Copy = FSceneSerializer::DuplicateEntity(*Entity);
		if (Copy == nullptr)
		{
			return FCommandResult::Failure("The scene refused to copy the entity; the log says why.");
		}

		FJsonValue Value = FJsonValue::MakeObject();
		Value.SetMember("Id", Copy->GetId());
		return FCommandResult::Success(std::move(Value));
	}

	FCommandResult CopyEntities(FEditor& Editor, const FCommandArguments& Arguments)
	{
		std::vector<int64> EntityIds;
		std::string Error;
		if (!FCommandTargets::ReadEntityIds(Editor, Arguments.GetJson("Entities"), EntityIds, Error))
		{
			return FCommandResult::Failure(std::move(Error));
		}

		FJsonValue Document = FSceneSerializer::SaveEntitiesToJson(Editor.GetScene(), EntityIds);
		// The editor knows the document again when it is pasted, and then finds what it names outside itself.
		Editor.NoteCopiedEntities(Document);
		return FCommandResult::Success(std::move(Document));
	}

	FCommandResult PasteEntities(FEditor& Editor, const FCommandArguments& Arguments)
	{
		const FJsonValue& Document = Arguments.GetJson("Document");

		std::vector<WEntity*> Copies;
		std::string Error;
		std::vector<std::string> Warnings;
		const bool bWasPasted = FSceneSerializer::LoadEntitiesFromJson(
			Document, Editor.GetScene(), Editor.FindSharedIdLimit(Document), Copies, Error, &Warnings);
		if (!bWasPasted)
		{
			return FCommandResult::Failure(std::format("The entities were not pasted: {}.", Error));
		}

		FJsonValue CopyList = FJsonValue::MakeArray();
		for (const WEntity* const Copy : Copies)
		{
			CopyList.AddElement(Copy->GetId());
		}
		FJsonValue WarningList = FJsonValue::MakeArray();
		for (std::string& Warning : Warnings)
		{
			WarningList.AddElement(std::move(Warning));
		}
		FJsonValue Value = FJsonValue::MakeObject();
		Value.SetMember("Entities", std::move(CopyList));
		Value.SetMember("Warnings", std::move(WarningList));
		return FCommandResult::Success(std::move(Value));
	}

	FCommandResult RenameEntity(FEditor& Editor, const FCommandArguments& Arguments)
	{
		std::string Error;
		WEntity* const Entity = FCommandTargets::FindEntity(Editor, Arguments.GetInteger("Entity"), Error);
		if (Entity == nullptr)
		{
			return FCommandResult::Failure(std::move(Error));
		}

		Entity->SetName(Arguments.GetString("Name"));
		return FCommandResult::Success();
	}

	FCommandResult SetEntityParent(FEditor& Editor, const FCommandArguments& Arguments)
	{
		std::string Error;
		WEntity* const Entity = FCommandTargets::FindEntity(Editor, Arguments.GetInteger("Entity"), Error);
		if (Entity == nullptr)
		{
			return FCommandResult::Failure(std::move(Error));
		}

		WEntity* NewParent = nullptr;
		if (Arguments.Has("Parent"))
		{
			NewParent = FCommandTargets::FindEntity(Editor, Arguments.GetInteger("Parent"), Error);
			if (NewParent == nullptr)
			{
				return FCommandResult::Failure(std::move(Error));
			}
			if (NewParent == Entity || NewParent->IsDescendantOf(Entity))
			{
				return FCommandResult::Failure(
					std::format("The entity {} cannot become a child of the entity {}, which is the entity itself or "
								"one of its descendants.",
						Entity->GetId(),
						NewParent->GetId()));
			}
		}

		const bool bKeepWorldTransform =
			!Arguments.Has("KeepWorldTransform") || Arguments.GetBoolean("KeepWorldTransform");
		const ETransformRule TransformRule =
			bKeepWorldTransform ? ETransformRule::KeepWorld : ETransformRule::KeepRelative;
		if (!Entity->SetParent(NewParent, TransformRule))
		{
			return FCommandResult::Failure("The scene refused to give the entity that parent; the log says why.");
		}
		return FCommandResult::Success();
	}
}

void FEntityCommands::Register(FCommandRegistry& Registry)
{
	Registry.Register(
		{"Entity.Copy",
			"Returns entities as a document that Entity.Paste makes copies from, here or in another scene: each of "
			"the given entities with its components and with everything below it. Changes nothing in the scene. The "
			"editor remembers the document that it returned last, until another scene is opened: see Entity.Paste.",
			{FCommandParameter::Required("Entities",
				ECommandArgumentType::Json,
				"An array of the identifiers of the entities to copy. An entity that is below another of them is "
				"copied once, where it is. An empty array gives a document without entities.")},
			ECommandEffect::LeavesScene},
		CopyEntities);

	Registry.Register(
		{"Entity.Create",
			"Creates an entity in the scene, or during a game in the game's copy. Returns its identifier.",
			{FCommandParameter::Required(
				 "Name", ECommandArgumentType::String, "The entity's name. Names need not be unique."),
				FCommandParameter::Optional("Parent",
					ECommandArgumentType::Integer,
					"The identifier of the entity to attach it to. At the root of the scene if left out.")}},
		CreateEntity);

	Registry.Register(
		{"Entity.Delete",
			"Destroys an entity together with its components and all its descendants.",
			{FCommandParameter::Required("Entity", ECommandArgumentType::Integer, "The identifier of the entity.")}},
		DeleteEntity);

	Registry.Register(
		{"Entity.Duplicate",
			"Makes a copy of an entity, with copies of its components and of all its descendants and their "
			"components. The copy has the same name and transform and becomes the last child of the same parent. "
			"Where a copy refers to something that was copied with it, it refers to that copy; any other reference is "
			"to the same object as the original's. Returns the identifier of the copy.",
			{FCommandParameter::Required("Entity", ECommandArgumentType::Integer, "The identifier of the entity.")}},
		DuplicateEntity);

	Registry.Register(
		{"Entity.Paste",
			"Creates the entities of a document that Entity.Copy returned, with their components: copies, each with "
			"a new identifier, the name and the properties of its original. Where a copy refers to something that is "
			"in the document, it refers to that one's copy. If the document is the one that Entity.Copy returned last, "
			"unchanged, in the scene that is still open, a copy whose original had a parent outside the document "
			"becomes the last child of that parent, and refers to what its original referred to outside the document, "
			"as far as those still exist. Any other document is taken to be from another scene: such a copy is put at "
			"the root of the scene, where its original was in the world, and what it referred to outside the document "
			"is left empty. Returns \"Entities\", the identifiers of the copies that are not below another copy, and "
			"\"Warnings\", a sentence for each problem that did not keep the document from being read: a value that "
			"could not be read, a reference that was left empty, a key that is not known, a component whose class is "
			"not available. A copy that does not find the parent of its original is put at the root without a "
			"warning. A warning names a copy by its new identifier, and says \"of the document\" where it names an "
			"entity or component by the identifier that the document has for it.",
			{FCommandParameter::Required("Document",
				ECommandArgumentType::Json,
				"The document, as Entity.Copy returned it. One that cannot be read as a whole is refused, and "
				"nothing is created.")}},
		PasteEntities);

	Registry.Register(
		{"Entity.Rename",
			"Gives an entity another name.",
			{FCommandParameter::Required("Entity", ECommandArgumentType::Integer, "The identifier of the entity."),
				FCommandParameter::Required("Name", ECommandArgumentType::String, "The new name.")}},
		RenameEntity);

	Registry.Register(
		{"Entity.SetParent",
			"Gives an entity another parent, or none. The entity becomes the last child of its new parent.",
			{FCommandParameter::Required("Entity", ECommandArgumentType::Integer, "The identifier of the entity."),
				FCommandParameter::Optional("Parent",
					ECommandArgumentType::Integer,
					"The identifier of the new parent. The entity moves to the root of the scene if left out."),
				FCommandParameter::Optional("KeepWorldTransform",
					ECommandArgumentType::Boolean,
					"True, the default, to leave the entity where it is in the world. False to keep its transform "
					"relative to its parent, so that it moves in the world.")}},
		SetEntityParent);
}
