#include "Scene/SceneSerializer.h"

#include "Assets/Asset.h"
#include "Assets/AssetManager.h"
#include "Core/FileHelper.h"
#include "Json/JsonReader.h"
#include "Json/JsonValue.h"
#include "Json/JsonWriter.h"
#include "Math/Transform.h"
#include "Math/WorldSector.h"
#include "Object/Class.h"
#include "Object/ObjectGlobals.h"
#include "Plugins/PluginDescriptor.h"
#include "Reflection/ObjectProperties.h"
#include "Reflection/Property.h"
#include "Reflection/PropertyJsonContext.h"
#include "Reflection/PropertyValueTraits.h"
#include "Scene/Component.h"
#include "Scene/Entity.h"
#include "Scene/MissingComponent.h"
#include "Scene/Prefab.h"
#include "Scene/Scene.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <format>
#include <initializer_list>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace
{
	constexpr std::string_view SceneFormatName = "WhiteWolfScene";
	constexpr std::string_view EntitiesFormatName = "WhiteWolfEntities";
	constexpr std::string_view PrefabFormatName = "WhiteWolfPrefab";

	/** The first format version of scene files that has a world origin. */
	constexpr int64 WorldOriginVersion = 2;

	/** The first format version of documents of entities that says which sector their places are measured from. */
	constexpr int64 EntitiesWorldOriginVersion = 2;

	/** The first format version of scene files in which prefabs were written: no prefab is of an older one. */
	constexpr int64 FirstPrefabVersion = 2;

	/** What a scene's objects are saved with, as the sentence about a property that is not saved says it. */
	constexpr std::string_view SavedWith = "a scene";

	/** The three documents that hold entities. */
	enum class EDocumentKind
	{
		/** A whole scene, whose objects have the identifiers that the document gives them. */
		Scene,

		/** Some entities for a scene that exists, whose copies there get identifiers of their own. */
		Entities,

		/**
		 * The tree of a prefab, of one root and what is below it, numbered from 1 and with no place in a world, whose
		 * copies in a scene get identifiers of their own (D-135).
		 */
		Prefab,
	};

	/** Returns true if every component of a transform is a finite number. */
	bool IsFinite(const FTransform& Transform)
	{
		const FVector& Location = Transform.Location;
		const FQuat& Rotation = Transform.Rotation;
		const FVector3f& Scale = Transform.Scale;
		return std::isfinite(Location.x) && std::isfinite(Location.y) && std::isfinite(Location.z) &&
			std::isfinite(Rotation.w) && std::isfinite(Rotation.x) && std::isfinite(Rotation.y) &&
			std::isfinite(Rotation.z) && std::isfinite(Scale.x) && std::isfinite(Scale.y) && std::isfinite(Scale.z);
	}

	/** Puts every string that a JSON value holds, at any depth, into OutStrings, each once. */
	void GatherStrings(const FJsonValue& Json, std::vector<std::string>& OutStrings)
	{
		if (Json.IsString())
		{
			if (std::ranges::find(OutStrings, Json.GetString()) == OutStrings.end())
			{
				OutStrings.push_back(Json.GetString());
			}
		}
		else if (Json.IsArray())
		{
			for (const FJsonValue& Element : Json.GetElements())
			{
				GatherStrings(Element, OutStrings);
			}
		}
		else if (Json.IsObject())
		{
			for (const FJsonValue::FMember& Member : Json.GetMembers())
			{
				GatherStrings(Member.second, OutStrings);
			}
		}
	}

	/** Whether the parent of an entity that is written is written into the same document. */
	enum class EParentPlace
	{
		InDocument,
		OutsideDocument,
	};
}

/**
 * Writes one scene, some of its entities, or one entity with everything below it as a prefab. It is also the context
 * through which the scene's properties write their object references.
 */
class FSceneSerializer::FSaver final : private IPropertyJsonContext
{
public:
	/**
	 * @param InKind The document to write: Scene for SaveScene, Entities for SaveEntities, Prefab for SavePrefab.
	 * @param InWarnings If not null, receives the warnings that are logged, besides the log.
	 */
	FSaver(const WScene& InScene, EDocumentKind InKind, std::vector<std::string>* InWarnings = nullptr)
		: Scene(InScene)
		, Kind(InKind)
		, Warnings(InWarnings)
	{
	}

	bool SavePrefab(const WEntity& InRoot, FJsonValue& OutJson, std::string& OutError)
	{
		std::vector<const WEntity*> TreeEntities;
		GatherTree(InRoot, TreeEntities);

		// A component whose class is not available is written back exactly as it came, and an identifier in its data
		// cannot be told from a number: it could be neither numbered again nor made null, and would name something
		// else, or nothing, in every scene that the prefab is put into.
		for (const WEntity* const Entity : TreeEntities)
		{
			for (const TObjectPtr<WComponent>& Component : Entity->GetComponents())
			{
				const WMissingComponent* const Missing = Cast<WMissingComponent>(Component.Get());
				if (Missing == nullptr)
				{
					continue;
				}
				const std::string& MissingClass =
					Missing->MissingClassName.empty() ? Missing->GetClass()->GetName() : Missing->MissingClassName;
				OutError = std::format("entity {} '{}' has a component of the class {}, which is not available, and a "
									   "prefab cannot hold it: its data may name objects by identifiers that the "
									   "prefab does not keep",
					Entity->GetId(),
					Entity->GetName(),
					MissingClass);
				return false;
			}
		}

		// Each entity and then each of its components, in the order they are written, so that the same tree is the
		// same document from whatever scene it is written.
		int64 NextNumber = 1;
		for (const WEntity* const Entity : TreeEntities)
		{
			PrefabNumbers.emplace(Entity, NextNumber++);
			for (const TObjectPtr<WComponent>& Component : Entity->GetComponents())
			{
				if (Component != nullptr)
				{
					PrefabNumbers.emplace(Component.Get(), NextNumber++);
				}
			}
		}

		PrefabRoot = &InRoot;
		FJsonValue EntityList = FJsonValue::MakeArray();
		for (const WEntity* const Entity : TreeEntities)
		{
			EntityList.AddElement(SaveEntity(*Entity, EParentPlace::InDocument));
		}

		FJsonValue Document = FJsonValue::MakeObject();
		Document.SetMember("Format", PrefabFormatName);
		Document.SetMember("Version", FormatVersion);
		Document.SetMember("Entities", std::move(EntityList));
		OutJson = std::move(Document);
		return true;
	}

	FJsonValue SaveScene()
	{
		FJsonValue EntityList = FJsonValue::MakeArray();
		for (const WEntity* const Entity : Scene.GetAllEntities())
		{
			EntityList.AddElement(SaveEntity(*Entity, EParentPlace::InDocument));
		}

		FJsonValue Document = FJsonValue::MakeObject();
		Document.SetMember("Format", SceneFormatName);
		Document.SetMember("Version", FormatVersion);
		Document.SetMember("NextId", Scene.NextId);
		Document.SetMember("WorldOrigin", TPropertyValueTraits<FWorldSector>::ToJson(Scene.WorldOrigin));
		Document.SetMember("Properties", SaveProperties(Scene, "the scene"));
		Document.SetMember("Entities", std::move(EntityList));
		return Document;
	}

	FJsonValue SaveEntities(const std::vector<int64>& EntityIds)
	{
		std::unordered_set<int64> ChosenIds;
		for (const int64 EntityId : EntityIds)
		{
			if (Scene.FindEntityById(EntityId) == nullptr)
			{
				WW_LOG(LogScene,
					Warning,
					"Scene '{}' has no entity {} to write; it is left out",
					Scene.GetName(),
					EntityId);
				continue;
			}
			ChosenIds.insert(EntityId);
		}

		// A parent comes before its children in the order of the scene, so that by the time an entity is come to,
		// its parent is known to be written or not.
		std::unordered_set<const WEntity*> WrittenEntities;
		FJsonValue EntityList = FJsonValue::MakeArray();
		for (const WEntity* const Entity : Scene.GetAllEntities())
		{
			const bool bIsParentWritten = WrittenEntities.contains(Entity->GetParent());
			if (bIsParentWritten || ChosenIds.contains(Entity->GetId()))
			{
				WrittenEntities.insert(Entity);
				EntityList.AddElement(
					SaveEntity(*Entity, bIsParentWritten ? EParentPlace::InDocument : EParentPlace::OutsideDocument));
			}
		}

		FJsonValue Document = FJsonValue::MakeObject();
		Document.SetMember("Format", EntitiesFormatName);
		Document.SetMember("Version", EntitiesFormatVersion);
		Document.SetMember("WorldOrigin", TPropertyValueTraits<FWorldSector>::ToJson(Scene.WorldOrigin));
		Document.SetMember("Entities", std::move(EntityList));
		return Document;
	}

private:
	/** Puts an entity and everything below it into OutEntities, in the order of the scene: parents before children. */
	static void GatherTree(const WEntity& Entity, std::vector<const WEntity*>& OutEntities)
	{
		OutEntities.push_back(&Entity);
		for (const TObjectPtr<WEntity>& Child : Entity.GetChildren())
		{
			if (Child != nullptr)
			{
				GatherTree(*Child, OutEntities);
			}
		}
	}

	/** Returns the identifier that the document gives an entity or component: its own, or its number in a prefab. */
	int64 GetDocumentId(const WObject& Object, int64 OwnId) const
	{
		if (Kind != EDocumentKind::Prefab)
		{
			return OwnId;
		}
		const auto Found = PrefabNumbers.find(&Object);
		WW_CHECKF(Found != PrefabNumbers.end(), "An object of a prefab's tree was not numbered");
		return Found->second;
	}

	void AddWarning(std::string Message)
	{
		WW_LOG(LogScene, Warning, "{}", Message);
		if (Warnings != nullptr)
		{
			Warnings->push_back(std::move(Message));
		}
	}

	/** Writes every saved property of Object. OwnerDescription names the object in warnings. */
	FJsonValue SaveProperties(const WObject& Object, std::string OwnerDescription)
	{
		CurrentOwner = std::move(OwnerDescription);

		FJsonValue Json = FJsonValue::MakeObject();
		for (const FProperty* const Property : FObjectProperties::GetSaved(*Object.GetClass()))
		{
			CurrentProperty = Property->GetName();
			Json.SetMember(Property->GetName(), Property->ExportJson(Property->GetValuePtr(&Object), *this));
		}
		return Json;
	}

	FJsonValue SaveEntity(const WEntity& Entity, EParentPlace ParentPlace)
	{
		FJsonValue Json = FJsonValue::MakeObject();
		Json.SetMember("Id", GetDocumentId(Entity, Entity.GetId()));

		// The root of a prefab has no parent to be relative to.
		const bool bIsPrefabRoot = &Entity == PrefabRoot;
		const WEntity* const ParentEntity = bIsPrefabRoot ? nullptr : Entity.GetParent();
		if (ParentEntity != nullptr)
		{
			Json.SetMember("Parent", GetDocumentId(*ParentEntity, ParentEntity->GetId()));

			// Where the document is read, there may be no such parent to be put under: the entity is then put where
			// it was in the world, which its relative transform does not say.
			if (ParentPlace == EParentPlace::OutsideDocument)
			{
				Json.SetMember("WorldTransform", TPropertyValueTraits<FTransform>::ToJson(Entity.GetWorldTransform()));
			}
		}

		FJsonValue Properties = SaveProperties(Entity, std::format("entity {} '{}'", Entity.GetId(), Entity.GetName()));
		if (bIsPrefabRoot)
		{
			// A prefab has no place in a world: its root is where it is spawned, turned and sized as it was.
			FTransform RootTransform = Entity.GetWorldTransform();
			RootTransform.Location = FVector(0.0);
			Properties.SetMember("RelativeTransform", TPropertyValueTraits<FTransform>::ToJson(RootTransform));
		}
		Json.SetMember("Properties", std::move(Properties));

		FJsonValue ComponentList = FJsonValue::MakeArray();
		for (const TObjectPtr<WComponent>& Component : Entity.GetComponents())
		{
			if (Component != nullptr)
			{
				ComponentList.AddElement(SaveComponent(*Component, Entity));
			}
		}
		Json.SetMember("Components", std::move(ComponentList));
		return Json;
	}

	FJsonValue SaveComponent(const WComponent& Component, const WEntity& Entity)
	{
		FJsonValue Json = FJsonValue::MakeObject();
		Json.SetMember("Id", GetDocumentId(Component, Component.GetId()));

		// A component whose class was not available when the scene was loaded goes back exactly as it came.
		const WMissingComponent* const Missing = Cast<WMissingComponent>(&Component);
		if (Missing != nullptr && !Missing->MissingClassName.empty())
		{
			Json.SetMember("Class", Missing->MissingClassName);
			if (!Missing->MissingPluginName.empty())
			{
				Json.SetMember("Plugin", Missing->MissingPluginName);
			}
			Json.SetMember("Properties", Missing->SavedProperties);
			return Json;
		}

		// The class of a plugin is written with the plugin's name, so that where the plugin is not enabled or not
		// built, what the scene misses can be named (D-117).
		const WClass& Class = *Component.GetClass();
		const std::string& ClassName = Class.GetName();
		Json.SetMember("Class", ClassName);
		if (!Class.GetPluginName().empty())
		{
			Json.SetMember("Plugin", Class.GetPluginName());
		}
		Json.SetMember("Properties",
			SaveProperties(Component,
				std::format("component {} ({}) of entity {} '{}'",
					Component.GetId(),
					ClassName,
					Entity.GetId(),
					Entity.GetName())));
		return Json;
	}

	// IPropertyJsonContext
	FJsonValue ExportObjectReference(const WObject& Object) override
	{
		const WEntity* const Entity = Cast<WEntity>(&Object);
		const WComponent* const Component = Cast<WComponent>(&Object);
		if (Kind == EDocumentKind::Prefab)
		{
			// What the tree holds is named by its number. Nothing outside it is where the prefab is put.
			const auto Numbered = PrefabNumbers.find(&Object);
			if (Numbered != PrefabNumbers.end())
			{
				return FJsonValue(Numbered->second);
			}
			if (Entity != nullptr || Component != nullptr)
			{
				const std::string Target = Entity != nullptr
					? std::format("entity {} '{}'", Entity->GetId(), Entity->GetName())
					: std::format("component {} ({})", Component->GetId(), Component->GetClass()->GetName());
				AddWarning(std::format("Writing a prefab of scene '{}': property {} of {} refers to {}, which is not "
									   "part of the prefab; the reference is written as null",
					Scene.GetName(),
					CurrentProperty,
					CurrentOwner,
					Target));
				return FJsonValue();
			}
		}
		else
		{
			if (Entity != nullptr && Entity->GetScene() == &Scene)
			{
				return FJsonValue(Entity->GetId());
			}
			if (Component != nullptr && Component->GetScene() == &Scene)
			{
				return FJsonValue(Component->GetId());
			}
		}

		// An asset that was loaded from the content directory is written as the path it can be loaded by again.
		const WAsset* const Asset = Cast<WAsset>(&Object);
		if (Asset != nullptr && !Asset->GetAssetPath().empty())
		{
			return FJsonValue(Asset->GetAssetPath());
		}

		const bool bIsScene = Kind == EDocumentKind::Scene;
		const bool bIsPrefab = Kind == EDocumentKind::Prefab;
		AddWarning(std::format("{} '{}': property {} of {} refers to a {} that is not part of the {} and has no asset "
							   "path; the reference is {} as null",
			bIsScene ? "Saving scene" : (bIsPrefab ? "Writing a prefab of scene" : "Writing entities of scene"),
			Scene.GetName(),
			CurrentProperty,
			CurrentOwner,
			Object.GetClass()->GetName(),
			bIsPrefab ? "prefab" : "scene",
			bIsScene ? "saved" : "written"));
		return FJsonValue();
	}

	bool ImportObjectReference(const FJsonValue& /*Json*/, WObject*& /*OutObject*/, std::string& OutError) override
	{
		OutError = "a scene that is being written does not resolve references";
		return false;
	}

	const WScene& Scene;
	const EDocumentKind Kind;
	std::vector<std::string>* const Warnings;

	/** The object and property being written, for the warning about a reference that cannot be saved. */
	std::string CurrentOwner;
	std::string CurrentProperty;

	/** The root of the prefab being written, which is written without its parent; null for the other documents. */
	const WEntity* PrefabRoot = nullptr;

	/** The number that each entity and component of a prefab's tree is written with. */
	std::unordered_map<const WObject*, int64> PrefabNumbers;
};

/**
 * Reads one scene, a document of entities into a scene that exists, or the document of a prefab, which it checks for
 * a WPrefab or spawns into a scene. The document is checked completely before anything is created, so one with a
 * structural error leaves nothing behind. It is also the context through which properties resolve their object
 * references.
 */
class FSceneSerializer::FLoader final : private IPropertyJsonContext
{
public:
	/**
	 * @param InKind The document that is read: Scene for LoadScene, Entities for LoadEntities, Prefab for ReadPrefab
	 * and SpawnPrefab.
	 */
	FLoader(const FJsonValue& InDocument, EDocumentKind InKind, std::vector<std::string>* InWarnings)
		: Document(InDocument)
		, Kind(InKind)
		, Warnings(InWarnings)
	{
	}

	/** Checks the document of a prefab, and gives the asset paths that its saved properties may name. */
	bool ReadPrefab(std::vector<std::string>& OutAssetPaths, std::string& OutError)
	{
		if (!ReadDocument(OutError))
		{
			return false;
		}

		std::vector<std::string> AssetPaths;
		for (const FEntityRecord& Record : Entities)
		{
			GatherAssetPaths(*WEntity::StaticClass(), Record.Properties, AssetPaths);
			for (const FComponentRecord& ComponentRecord : Record.Components)
			{
				// A class that is not found has no properties to look at: its data is kept as it is, and what it
				// names is not held.
				const WClass* const Class = WClass::FindByName(ComponentRecord.ClassName);
				const bool bIsComponentClass =
					Class != nullptr && Class->IsChildOf(WComponent::StaticClass()) && !Class->IsAbstract();
				if (bIsComponentClass)
				{
					GatherAssetPaths(*Class, ComponentRecord.Properties, AssetPaths);
				}
			}
		}
		OutAssetPaths = std::move(AssetPaths);
		return true;
	}

	/**
	 * Creates the entities of a prefab's document, which was checked when the prefab was given it, in a scene: its
	 * root below Parent, or at the root of the scene, with the relative transform Combine(Transform, the saved root's),
	 * which it has before any component hears that it is attached.
	 */
	WEntity* SpawnPrefab(WScene& InScene, const FTransform& Transform, WEntity* Parent)
	{
		// The prefab warned about its own text when it was given it: a spawn warns about what it makes.
		bIsTextChecked = true;
		std::string Error;
		const bool bRead = ReadDocument(Error);
		WW_CHECKF(bRead, "The checked document of a prefab was refused: {}", Error);

		Scene = &InScene;
		SpawnParent = Parent;
		SpawnTransform = Transform;
		CreateObjects();
		return FindPrefabRoot().Entity;
	}

	WScene* LoadScene(std::string& OutError)
	{
		if (!ReadDocument(OutError))
		{
			return nullptr;
		}

		Scene = NewObject<WScene>();
		// Before the objects, so that a component that is attached finds the scene measured from where it was saved.
		Scene->WorldOrigin = SavedWorldOrigin;
		CreateObjects();

		Scene->NextId = std::max(Scene->NextId, SavedNextId);
		return Scene;
	}

	bool LoadEntities(WScene& InScene, int64 InSharedIdLimit, std::vector<WEntity*>& OutEntities, std::string& OutError)
	{
		if (!IsValid(&InScene))
		{
			OutError = "the scene to put the entities into has been destroyed";
			return false;
		}
		if (!ReadDocument(OutError))
		{
			return false;
		}

		// The places of the document are measured from the sector that it was written at, which need not be the one
		// that the scene is measured from: they are moved by the shift between the two, and the document is refused
		// where there is none, as a place moved by less would be elsewhere than it was. A document that names no
		// sector is in the scene's own places, as whoever wrote it by hand read them, and is moved by nothing.
		const FWorldSector SceneOrigin = InScene.GetWorldOrigin();
		if (bHasWorldOrigin && SavedWorldOrigin != SceneOrigin)
		{
			EntitiesShift = FWorldSector::FindShift(SavedWorldOrigin, SceneOrigin);
			if (!EntitiesShift.has_value())
			{
				OutError = std::format("the entities were written measured from the sector [{}, {}, {}], and the scene "
									   "is measured from [{}, {}, {}]: the two are more than {} sectors apart along an "
									   "axis",
					SavedWorldOrigin.X,
					SavedWorldOrigin.Y,
					SavedWorldOrigin.Z,
					SceneOrigin.X,
					SceneOrigin.Y,
					SceneOrigin.Z,
					FWorldSector::MaxShiftSectors);
				return false;
			}
		}

		Scene = &InScene;
		// An identifier that the scene has yet to give out is of nothing in it, whatever it is taken for: the
		// copies are about to get those.
		SharedIdLimit = std::min(InSharedIdLimit, InScene.GetNextId());
		CreateObjects();

		std::vector<WEntity*> TopEntities;
		for (const FEntityRecord& Record : Entities)
		{
			if (!Record.bIsParentInDocument)
			{
				TopEntities.push_back(Record.Entity);
			}
		}
		OutEntities = std::move(TopEntities);
		return true;
	}

private:
	/** What the document says about one component. */
	struct FComponentRecord
	{
		int64 Id = 0;
		std::string ClassName;

		/** The plugin that the document says the class belongs to, or empty if it names none that can be read. */
		std::string PluginName;

		/** The component's "Properties" object, or null if it has none. */
		const FJsonValue* Properties = nullptr;

		WComponent* Component = nullptr;

		/** True if the class is not available and the component was created as a WMissingComponent. */
		bool bIsMissing = false;
	};

	/** What the document says about one entity. */
	struct FEntityRecord
	{
		int64 Id = 0;
		bool bHasParent = false;
		int64 ParentId = 0;

		/** True if the parent is an entity of the document, as every parent in a scene is. */
		bool bIsParentInDocument = false;

		/** True if the entity names a parent that neither the document has nor the scene it is created in. */
		bool bIsWithoutItsParent = false;

		/** Where the entity was in the world, if a document of entities says so in a way that can be read. */
		std::optional<FTransform> WorldTransform;

		/** The entity's "Properties" object, or null if it has none. */
		const FJsonValue* Properties = nullptr;

		std::vector<FComponentRecord> Components;
		WEntity* Entity = nullptr;
	};

	void AddWarning(std::string Message)
	{
		std::string_view Reading = "Loading scene";
		if (Kind == EDocumentKind::Entities)
		{
			Reading = "Loading entities";
		}
		else if (Kind == EDocumentKind::Prefab)
		{
			Reading = bIsTextChecked ? "Spawning prefab" : "Reading prefab";
		}
		WW_LOG(LogScene, Warning, "{}: {}", Reading, Message);
		if (Warnings != nullptr)
		{
			Warnings->push_back(std::move(Message));
		}
	}

	/**
	 * Warns about the text of the document, which does not depend on what it is read into: not again where the
	 * document is a prefab's that was checked when the prefab was given it.
	 */
	void AddTextWarning(std::string Message)
	{
		if (!bIsTextChecked)
		{
			AddWarning(std::move(Message));
		}
	}

	/**
	 * Returns how a warning names an entity or component while the document is read, given how the document names it.
	 * In a scene, the identifier of the document is the object's. A copy gets an identifier of its own, by which the
	 * warnings about its values name it, so a warning about what the document says of it says whose identifier it uses.
	 */
	std::string DescribeInDocument(std::string_view Description) const
	{
		switch (Kind)
		{
			case EDocumentKind::Scene:
				return std::string(Description);
			case EDocumentKind::Prefab:
				return std::format("{} of the prefab", Description);
			case EDocumentKind::Entities:
			default:
				return std::format("{} of the document", Description);
		}
	}

	/** Warns about every member of Json whose key is not one of KnownKeys; such a key is usually a typing mistake. */
	void WarnAboutUnknownKeys(
		const FJsonValue& Json, std::initializer_list<std::string_view> KnownKeys, std::string_view Description)
	{
		for (const FJsonValue::FMember& Member : Json.GetMembers())
		{
			if (std::ranges::find(KnownKeys, std::string_view(Member.first)) == KnownKeys.end())
			{
				AddTextWarning(
					std::format("{} has the unknown key \"{}\", which was ignored", Description, Member.first));
			}
		}
	}

	/** Returns the record of a prefab's root, the one entity without a parent, which a checked prefab has. */
	const FEntityRecord& FindPrefabRoot() const
	{
		const auto Root =
			std::ranges::find_if(Entities, [](const FEntityRecord& Record) { return !Record.bHasParent; });
		WW_CHECKF(Root != Entities.end(), "A checked prefab has no root");
		return *Root;
	}

	/**
	 * Puts into OutAssetPaths every string in the value of each saved property of Class that can hold strong
	 * references to objects, in a "Properties" object of the document, which may be null: what those hold is an asset
	 * path, as a reference to an entity or component is a number.
	 */
	static void GatherAssetPaths(
		const WClass& Class, const FJsonValue* Properties, std::vector<std::string>& OutAssetPaths)
	{
		if (Properties == nullptr)
		{
			return;
		}
		for (const FProperty* const Property : FObjectProperties::GetSaved(Class))
		{
			const FJsonValue* const Value =
				Property->ContainsObjectReferences() ? Properties->FindMember(Property->GetName()) : nullptr;
			if (Value != nullptr)
			{
				GatherStrings(*Value, OutAssetPaths);
			}
		}
	}

	/** Reads the "Id" of an entity or component and makes sure no other object has it. */
	bool ReadId(const FJsonValue& Json, std::string_view Description, int64& OutId, std::string& OutError)
	{
		const FJsonValue* const IdValue = Json.FindMember("Id");
		if (IdValue == nullptr || !IdValue->IsInteger() || IdValue->GetInteger() < 1)
		{
			OutError = std::format("{} needs an \"Id\" that is a positive whole number", Description);
			return false;
		}

		OutId = IdValue->GetInteger();
		if (!UsedIds.insert(OutId).second)
		{
			OutError = std::format("the identifier {} is used by more than one entity or component", OutId);
			return false;
		}

		return true;
	}

	/** Reads the optional "Properties" member of Json, which must be an object if it is there. */
	bool ReadProperties(
		const FJsonValue& Json, std::string_view Description, const FJsonValue*& OutProperties, std::string& OutError)
	{
		const FJsonValue* const PropertiesValue = Json.FindMember("Properties");
		if (PropertiesValue != nullptr && !PropertiesValue->IsObject())
		{
			OutError = std::format(
				"\"Properties\" of {} must be an object, not {}", Description, PropertiesValue->GetTypeDescription());
			return false;
		}

		OutProperties = PropertiesValue;
		return true;
	}

	/**
	 * Reads the "WorldOrigin" that a scene of version 2 or later must have, and that a document of entities of version
	 * 2 or later may have: one without it was put together by hand, in the places of the scene that it is loaded into.
	 */
	bool ReadWorldOrigin(std::string& OutError)
	{
		const bool bIsScene = Kind == EDocumentKind::Scene;
		const FJsonValue* const OriginValue = Document.FindMember("WorldOrigin");
		if (OriginValue == nullptr && !bIsScene)
		{
			return true;
		}
		if (OriginValue == nullptr)
		{
			OutError = std::format("a scene of format version {} or later needs a \"WorldOrigin\", the sector of the "
								   "world that its places are measured from",
				WorldOriginVersion);
			return false;
		}
		std::string ValueError;
		if (!TPropertyValueTraits<FWorldSector>::FromJson(*OriginValue, SavedWorldOrigin, ValueError))
		{
			OutError = std::format(
				"\"WorldOrigin\" of the {} cannot be read: {}", bIsScene ? "scene" : "document", ValueError);
			return false;
		}
		bHasWorldOrigin = true;
		return true;
	}

	/** Checks the whole document and fills in the records. Creates no objects. */
	bool ReadDocument(std::string& OutError)
	{
		const bool bIsScene = Kind == EDocumentKind::Scene;
		const bool bIsPrefab = Kind == EDocumentKind::Prefab;
		std::string_view KindDescription = "a document of entities";
		std::string_view FormatName = EntitiesFormatName;
		// The grammar of entities is one: a prefab is of the versions of scene files.
		int32 NewestVersion = EntitiesFormatVersion;
		std::string_view Written = "the entities were written";
		if (bIsScene)
		{
			KindDescription = "a scene";
			FormatName = SceneFormatName;
			NewestVersion = FormatVersion;
			Written = "the scene was saved";
		}
		else if (bIsPrefab)
		{
			KindDescription = "a prefab";
			FormatName = PrefabFormatName;
			NewestVersion = FormatVersion;
			Written = "the prefab was written";
		}

		if (!Document.IsObject())
		{
			OutError = std::format("{} must be a JSON object, not {}", KindDescription, Document.GetTypeDescription());
			return false;
		}

		const FJsonValue* const FormatValue = Document.FindMember("Format");
		if (FormatValue == nullptr || !FormatValue->IsString() || FormatValue->GetString() != FormatName)
		{
			OutError = std::format("this is not {}: \"Format\" must be \"{}\"", KindDescription, FormatName);
			return false;
		}

		const FJsonValue* const VersionValue = Document.FindMember("Version");
		if (VersionValue == nullptr || !VersionValue->IsInteger() || VersionValue->GetInteger() < 1)
		{
			OutError = "\"Version\" must be a positive whole number";
			return false;
		}
		const int64 Version = VersionValue->GetInteger();
		if (Version > NewestVersion)
		{
			OutError = std::format(
				"{} in format version {}, but this build reads only up to version {}", Written, Version, NewestVersion);
			return false;
		}
		if (bIsPrefab && Version < FirstPrefabVersion)
		{
			OutError = std::format("the prefab says that it is in format version {}, but prefabs were first written in "
								   "version {}, and none is older",
				Version,
				FirstPrefabVersion);
			return false;
		}

		// What a scene has besides its entities.
		if (bIsScene)
		{
			const FJsonValue* const NextIdValue = Document.FindMember("NextId");
			if (NextIdValue != nullptr)
			{
				if (!NextIdValue->IsInteger() || NextIdValue->GetInteger() < 1)
				{
					OutError = "\"NextId\" must be a positive whole number";
					return false;
				}
				SavedNextId = NextIdValue->GetInteger();
			}

			// Version 1 had no world origin, and its places are measured from the origin of the world.
			if (Version >= WorldOriginVersion && !ReadWorldOrigin(OutError))
			{
				return false;
			}

			if (!ReadProperties(Document, "the scene", SceneProperties, OutError))
			{
				return false;
			}
		}
		else if (bIsPrefab)
		{
			if (Document.FindMember("WorldOrigin") != nullptr)
			{
				OutError =
					"a prefab has no \"WorldOrigin\": it has no place in a world, and is put where it is spawned";
				return false;
			}
		}
		// Version 1 of documents of entities had no world origin either.
		else if (Version >= EntitiesWorldOriginVersion && !ReadWorldOrigin(OutError))
		{
			return false;
		}

		const FJsonValue* const EntityList = Document.FindMember("Entities");
		if (EntityList != nullptr)
		{
			if (!EntityList->IsArray())
			{
				OutError = std::format("\"Entities\" must be an array, not {}", EntityList->GetTypeDescription());
				return false;
			}

			const FJsonValue::FArray& Elements = EntityList->GetElements();
			Entities.reserve(Elements.size());
			for (std::size_t Index = 0; Index < Elements.size(); ++Index)
			{
				FEntityRecord Record;
				if (!ReadEntity(Elements[Index], Index, Record, OutError))
				{
					return false;
				}
				Entities.push_back(std::move(Record));
			}
		}

		if (bIsPrefab && Entities.empty())
		{
			OutError = "the prefab has no entities: it needs one without a \"Parent\", its root";
			return false;
		}

		std::unordered_set<int64> EntityIds;
		for (const FEntityRecord& Record : Entities)
		{
			EntityIds.insert(Record.Id);
		}
		for (FEntityRecord& Record : Entities)
		{
			Record.bIsParentInDocument = Record.bHasParent && EntityIds.contains(Record.ParentId);

			// A scene and a prefab are whole. A document of entities holds some of a scene, and the parent of an
			// entity of it may be an entity that was not written with it.
			if (!Record.bIsParentInDocument && Record.bHasParent && Kind != EDocumentKind::Entities)
			{
				OutError = std::format("entity {} has the parent {}, which is not an entity of this {}",
					Record.Id,
					Record.ParentId,
					bIsScene ? "scene" : "prefab");
				return false;
			}
		}

		if (bIsPrefab)
		{
			WarnAboutUnknownKeys(Document, {"Format", "Version", "Entities"}, "the prefab");
			return CheckAncestors(OutError) && CheckPrefabRoot(OutError);
		}
		if (bIsScene)
		{
			if (Version >= WorldOriginVersion)
			{
				WarnAboutUnknownKeys(
					Document, {"Format", "Version", "NextId", "WorldOrigin", "Properties", "Entities"}, "the scene");
			}
			else
			{
				WarnAboutUnknownKeys(Document, {"Format", "Version", "NextId", "Properties", "Entities"}, "the scene");
			}
		}
		else if (Version >= EntitiesWorldOriginVersion)
		{
			WarnAboutUnknownKeys(Document, {"Format", "Version", "WorldOrigin", "Entities"}, "the document");
		}
		else
		{
			WarnAboutUnknownKeys(Document, {"Format", "Version", "Entities"}, "the document");
		}
		return CheckAncestors(OutError);
	}

	/**
	 * Makes sure that no entity is its own ancestor, by going through the parents that the document gives its entities
	 * in its order, as they are then given them: the entity that is refused is the first whose parent would close a
	 * circle.
	 */
	bool CheckAncestors(std::string& OutError) const
	{
		// The parents of the entities gone through so far, which lead in no circle.
		std::unordered_map<int64, int64> ParentIds;
		for (const FEntityRecord& Record : Entities)
		{
			if (!Record.bIsParentInDocument)
			{
				continue;
			}

			int64 AncestorId = Record.ParentId;
			while (AncestorId != Record.Id)
			{
				const auto Found = ParentIds.find(AncestorId);
				if (Found == ParentIds.end())
				{
					break;
				}
				AncestorId = Found->second;
			}
			if (AncestorId == Record.Id)
			{
				OutError = std::format("entity {} cannot have the parent {}: an entity cannot be its own ancestor",
					Record.Id,
					Record.ParentId);
				return false;
			}

			ParentIds.emplace(Record.Id, Record.ParentId);
		}
		return true;
	}

	/**
	 * Makes sure that a prefab has one root, which a spawn returns. After CheckAncestors: an entity of the prefab that
	 * is not its own ancestor goes up to one without a parent, so there is at least one.
	 */
	bool CheckPrefabRoot(std::string& OutError) const
	{
		const FEntityRecord* Root = nullptr;
		for (const FEntityRecord& Record : Entities)
		{
			if (Record.bHasParent)
			{
				continue;
			}
			if (Root != nullptr)
			{
				OutError =
					std::format("the prefab has more than one entity without a \"Parent\", {} and {}: it has one "
								"root, which everything else is below",
						Root->Id,
						Record.Id);
				return false;
			}
			Root = &Record;
		}
		return true;
	}

	bool ReadEntity(const FJsonValue& Json, std::size_t Position, FEntityRecord& OutRecord, std::string& OutError)
	{
		if (!Json.IsObject())
		{
			OutError = std::format(
				"element {} of \"Entities\" must be an object, not {}", Position, Json.GetTypeDescription());
			return false;
		}
		if (!ReadId(Json, std::format("element {} of \"Entities\"", Position), OutRecord.Id, OutError))
		{
			return false;
		}

		const std::string Description = std::format("entity {}", OutRecord.Id);

		const FJsonValue* const ParentValue = Json.FindMember("Parent");
		if (ParentValue != nullptr && !ParentValue->IsNull())
		{
			if (!ParentValue->IsInteger())
			{
				OutError = std::format("\"Parent\" of {} must be the identifier of an entity or null, not {}",
					Description,
					ParentValue->GetTypeDescription());
				return false;
			}
			OutRecord.bHasParent = true;
			OutRecord.ParentId = ParentValue->GetInteger();
		}

		if (!ReadProperties(Json, Description, OutRecord.Properties, OutError))
		{
			return false;
		}

		const FJsonValue* const ComponentList = Json.FindMember("Components");
		if (ComponentList != nullptr)
		{
			if (!ComponentList->IsArray())
			{
				OutError = std::format(
					"\"Components\" of {} must be an array, not {}", Description, ComponentList->GetTypeDescription());
				return false;
			}

			for (const FJsonValue& Element : ComponentList->GetElements())
			{
				FComponentRecord ComponentRecord;
				if (!ReadComponent(Element, Description, ComponentRecord, OutError))
				{
					return false;
				}
				OutRecord.Components.push_back(std::move(ComponentRecord));
			}
		}

		if (Kind == EDocumentKind::Scene)
		{
			WarnAboutUnknownKeys(Json, {"Id", "Parent", "Properties", "Components"}, Description);
			return true;
		}
		if (Kind == EDocumentKind::Prefab)
		{
			// Every entity of a prefab is placed by its parent, and the root where it is spawned.
			if (Json.FindMember("WorldTransform") != nullptr)
			{
				OutError = std::format("{} has a \"WorldTransform\", which no entity of a prefab has: a prefab has no "
									   "place in a world",
					Description);
				return false;
			}
			WarnAboutUnknownKeys(Json, {"Id", "Parent", "Properties", "Components"}, DescribeInDocument(Description));
			return true;
		}

		// Where the entity was in the world is a single value: one that cannot be read is done without.
		const FJsonValue* const WorldTransformValue = Json.FindMember("WorldTransform");
		if (WorldTransformValue != nullptr)
		{
			FTransform WorldTransform;
			std::string TransformError;
			if (TPropertyValueTraits<FTransform>::FromJson(*WorldTransformValue, WorldTransform, TransformError))
			{
				OutRecord.WorldTransform = WorldTransform;
			}
			else
			{
				AddWarning(std::format("{}: \"WorldTransform\": {}; the value was ignored",
					DescribeInDocument(Description),
					TransformError));
			}
		}

		WarnAboutUnknownKeys(
			Json, {"Id", "Parent", "WorldTransform", "Properties", "Components"}, DescribeInDocument(Description));
		return true;
	}

	bool ReadComponent(
		const FJsonValue& Json, std::string_view EntityDescription, FComponentRecord& OutRecord, std::string& OutError)
	{
		if (!Json.IsObject())
		{
			OutError = std::format("every element of \"Components\" of {} must be an object, not {}",
				EntityDescription,
				Json.GetTypeDescription());
			return false;
		}
		if (!ReadId(Json, std::format("a component of {}", EntityDescription), OutRecord.Id, OutError))
		{
			return false;
		}

		const std::string Description = std::format("component {} of {}", OutRecord.Id, EntityDescription);

		const FJsonValue* const ClassValue = Json.FindMember("Class");
		if (ClassValue == nullptr || !ClassValue->IsString() || ClassValue->GetString().empty())
		{
			OutError = std::format("{} needs a \"Class\" that is the name of a component class", Description);
			return false;
		}
		OutRecord.ClassName = ClassValue->GetString();

		if (!ReadProperties(Json, Description, OutRecord.Properties, OutError))
		{
			return false;
		}

		// The plugin only says what is missing where the class is not found. One that cannot be read is done without,
		// as in a file that names no plugin, and the class is looked for by its name, as it always is.
		const FJsonValue* const PluginValue = Json.FindMember("Plugin");
		if (PluginValue != nullptr)
		{
			if (PluginValue->IsString() && FPluginDescriptor::IsValidName(PluginValue->GetString()))
			{
				OutRecord.PluginName = PluginValue->GetString();
			}
			else
			{
				const std::string Found = PluginValue->IsString() ? std::format("\"{}\"", PluginValue->GetString())
																  : std::string(PluginValue->GetTypeDescription());
				AddTextWarning(std::format("{}: \"Plugin\" must be the name of a plugin, not {}; the value was ignored",
					DescribeInDocument(Description),
					Found));
			}
		}

		WarnAboutUnknownKeys(Json, {"Id", "Class", "Plugin", "Properties"}, DescribeInDocument(Description));
		return true;
	}

	/**
	 * Creates what the document holds. Every object exists before any property is read, so that a property can
	 * refer to an object that comes later in the document. Components hear that they are attached last, when their
	 * data is complete.
	 */
	void CreateObjects()
	{
		CreateEntities();
		CreateComponents();
		LoadAllProperties();
		PlacePrefabRoot();
		PlaceEntitiesWithoutParent();
		NotifyComponentsAttached();
	}

	/**
	 * Gives the root of a prefab that is spawned its place, Combine(SpawnTransform, the saved root's), once what was
	 * saved of it has been read and before any component hears that it is attached, so that OnAttached sees where the
	 * spawn put it. Nothing is moved for a world origin: a prefab has none, and is spawned in the places of the scene.
	 */
	void PlacePrefabRoot()
	{
		if (Kind != EDocumentKind::Prefab)
		{
			return;
		}
		WEntity& Root = *FindPrefabRoot().Entity;
		Root.SetRelativeTransform(FTransform::Combine(SpawnTransform, Root.GetRelativeTransform()));
	}

	/**
	 * Returns the identifier to create an object with that the document knows as DocumentId: that one in a scene
	 * of its own, and a new one of the scene for a copy.
	 */
	int64 MakeObjectId(int64 DocumentId)
	{
		return Kind == EDocumentKind::Scene ? DocumentId : Scene->AllocateId();
	}

	/** Creates every entity, in the order of the document, and then puts each one under its parent. */
	void CreateEntities()
	{
		std::unordered_map<int64, WEntity*> EntitiesById;
		for (FEntityRecord& Record : Entities)
		{
			// The root of a prefab is spawned below the parent that it is given, which is of the scene and not
			// destroyed; every other entity begins at the root and is put below its parent next.
			WEntity* const Parent = Kind == EDocumentKind::Prefab && !Record.bHasParent ? SpawnParent : nullptr;
			Record.Entity = Scene->CreateEntityWithId(std::string(), Parent, MakeObjectId(Record.Id));
			EntitiesById.emplace(Record.Id, Record.Entity);
			CreatedObjects.emplace(Record.Id, Record.Entity);
		}

		for (FEntityRecord& Record : Entities)
		{
			if (!Record.bHasParent)
			{
				continue;
			}

			// A parent that was not written with the entity is found in the scene only by an identifier that the
			// document shares with it.
			WEntity* ParentEntity = nullptr;
			if (Record.bIsParentInDocument)
			{
				ParentEntity = EntitiesById.find(Record.ParentId)->second;
			}
			else if (Record.ParentId < SharedIdLimit)
			{
				ParentEntity = Scene->FindEntityById(Record.ParentId);
			}

			if (ParentEntity == nullptr)
			{
				Record.bIsWithoutItsParent = true;
				continue;
			}

			// The transforms have not been loaded yet, so there is no world position to preserve. No parent can be
			// refused: the document was checked for an entity that would be its own ancestor, and what is found in
			// the scene by a shared identifier is none of the entities created here.
			const bool bHasParentNow = Record.Entity->SetParent(ParentEntity, ETransformRule::KeepRelative);
			WW_CHECKF(
				bHasParentNow, "Entity {} of a checked document was refused the parent {}", Record.Id, Record.ParentId);
		}
	}

	void CreateComponents()
	{
		for (FEntityRecord& Record : Entities)
		{
			for (FComponentRecord& ComponentRecord : Record.Components)
			{
				// The name alone finds the class: a class that has moved from a plugin into another, or into the
				// engine, is what the name names now, whatever plugin the document says it was of.
				WClass* const Class = WClass::FindByName(ComponentRecord.ClassName);
				std::string Problem;
				if (Class == nullptr)
				{
					Problem = WMissingComponent::DescribeUnavailableClass(ComponentRecord.PluginName);
				}
				else if (!Class->IsChildOf(WComponent::StaticClass()))
				{
					Problem = "is not a component class";
				}
				else if (Class->IsAbstract())
				{
					Problem = "is abstract";
				}

				const int64 ComponentId = MakeObjectId(ComponentRecord.Id);
				if (Problem.empty())
				{
					ComponentRecord.Component = Record.Entity->CreateComponentWithId(Class, ComponentId);
					CreatedObjects.emplace(ComponentRecord.Id, ComponentRecord.Component);
					continue;
				}

				WMissingComponent* const Missing = static_cast<WMissingComponent*>(
					Record.Entity->CreateComponentWithId(WMissingComponent::StaticClass(), ComponentId));
				Missing->MissingClassName = ComponentRecord.ClassName;
				Missing->MissingPluginName = ComponentRecord.PluginName;
				if (ComponentRecord.Properties != nullptr)
				{
					Missing->SavedProperties = *ComponentRecord.Properties;
				}
				ComponentRecord.Component = Missing;
				ComponentRecord.bIsMissing = true;
				CreatedObjects.emplace(ComponentRecord.Id, Missing);

				AddWarning(std::format("component {} of entity {}: the class {} {}; its data is kept and will be "
									   "saved again unchanged",
					ComponentId,
					Record.Entity->GetId(),
					ComponentRecord.ClassName,
					Problem));
			}
		}
	}

	/**
	 * Reads the properties of everything that was created. What they are read for is named in a warning by the
	 * identifier that it was created with, which for a copy is not the one that the document has for it.
	 */
	void LoadAllProperties()
	{
		// A document of entities has no properties of a scene, and nothing is read for it here.
		LoadProperties(*Scene, SceneProperties, "the scene");

		for (const FEntityRecord& Record : Entities)
		{
			const int64 EntityId = Record.Entity->GetId();
			LoadProperties(*Record.Entity, Record.Properties, std::format("entity {}", EntityId));

			for (const FComponentRecord& ComponentRecord : Record.Components)
			{
				if (!ComponentRecord.bIsMissing)
				{
					LoadProperties(*ComponentRecord.Component,
						ComponentRecord.Properties,
						std::format("component {} ({}) of entity {}",
							ComponentRecord.Component->GetId(),
							ComponentRecord.ClassName,
							EntityId));
				}
			}
		}
	}

	/**
	 * Puts each entity that is without the parent it names where the document says it was in the world. Such an
	 * entity is at the root of the scene, where the relative transform that it was just given is another place. Then,
	 * for a document of entities written at another sector than the scene's, moves each place of the world that the
	 * document has by the shift between the two: the places of entities without the parent they name, and the relative
	 * transforms of entities that name no parent, which are places of the world. An entity under a parent is relative
	 * to it, wherever the parent is.
	 */
	void PlaceEntitiesWithoutParent()
	{
		for (const FEntityRecord& Record : Entities)
		{
			if (Record.bIsWithoutItsParent && Record.WorldTransform.has_value())
			{
				FTransform WorldTransform = *Record.WorldTransform;
				if (EntitiesShift.has_value())
				{
					WorldTransform.Location += *EntitiesShift;
				}
				Record.Entity->SetWorldTransform(WorldTransform);
			}
			else if (!Record.bHasParent && EntitiesShift.has_value())
			{
				FTransform RelativeTransform = Record.Entity->GetRelativeTransform();
				RelativeTransform.Location += *EntitiesShift;
				Record.Entity->SetRelativeTransform(RelativeTransform);
			}
		}
	}

	/** Sets the properties of Object from a "Properties" object, which may be null. Problems become warnings. */
	void LoadProperties(WObject& Object, const FJsonValue* Properties, std::string_view Description)
	{
		if (Properties == nullptr)
		{
			return;
		}

		std::vector<std::string> Problems;
		FObjectProperties::Import(Object, *Properties, *this, SavedWith, Problems);
		for (const std::string& Problem : Problems)
		{
			AddWarning(std::format("{}: {}", Description, Problem));
		}
	}

	void NotifyComponentsAttached()
	{
		for (const FEntityRecord& Record : Entities)
		{
			for (const FComponentRecord& ComponentRecord : Record.Components)
			{
				Record.Entity->NotifyComponentAttached(*ComponentRecord.Component);
			}
		}
	}

	// IPropertyJsonContext
	FJsonValue ExportObjectReference(const WObject& /*Object*/) override
	{
		return FJsonValue();
	}

	bool ImportObjectReference(const FJsonValue& Json, WObject*& OutObject, std::string& OutError) override
	{
		if (Json.IsString())
		{
			// The path of an asset, which is loaded if it is not loaded yet.
			WAsset* const Asset = FAssetManager::Load(Json.GetString(), OutError);
			if (Asset == nullptr)
			{
				return false;
			}
			OutObject = Asset;
			return true;
		}
		if (!Json.IsInteger())
		{
			OutError =
				std::format("expected the identifier of an entity or component, or the path of an asset, but found {}",
					Json.GetTypeDescription());
			return false;
		}

		const int64 ObjectId = Json.GetInteger();
		const auto Created = CreatedObjects.find(ObjectId);
		if (Created != CreatedObjects.end())
		{
			OutObject = Created->second;
			return true;
		}

		// What a document of entities does not hold, it may share with the scene that its entities are created in.
		const bool bIsShared = ObjectId < SharedIdLimit;
		WObject* const Object = bIsShared ? Scene->FindObjectById(ObjectId) : nullptr;
		if (Object == nullptr && Kind == EDocumentKind::Prefab)
		{
			OutError = std::format("{} is the identifier of nothing in the prefab", ObjectId);
			return false;
		}
		if (Object == nullptr)
		{
			const bool bIsOutsideDocument = Kind == EDocumentKind::Entities && !bIsShared;
			OutError = bIsOutsideDocument
				? std::format("{} is the identifier of nothing in the document, and is not one that the document "
							  "shares with the scene",
					  ObjectId)
				: std::format("there is no entity or component with the identifier {}", ObjectId);
			return false;
		}

		OutObject = Object;
		return true;
	}

	const FJsonValue& Document;
	const EDocumentKind Kind;
	std::vector<std::string>* Warnings;

	WScene* Scene = nullptr;
	const FJsonValue* SceneProperties = nullptr;
	int64 SavedNextId = 1;

	/** The sector that the document's places are measured from: the scene's, or that of a document of entities. */
	FWorldSector SavedWorldOrigin;

	/** True where the document names the sector that it is measured from, which a document of entities need not. */
	bool bHasWorldOrigin = false;

	/**
	 * What is added to the places of a document of entities to measure them from the sector of the scene that they are
	 * created in, or nothing where the two sectors are the same, so that a place is then taken exactly as written.
	 */
	std::optional<FVector> EntitiesShift;
	std::vector<FEntityRecord> Entities;
	std::unordered_set<int64> UsedIds;

	/** What was created, by the identifier that the document has for it. */
	std::unordered_map<int64, WObject*> CreatedObjects;

	/**
	 * True where the document is a prefab's that was checked when the prefab was given it, whose text is not warned
	 * about again when it is spawned.
	 */
	bool bIsTextChecked = false;

	/** Where a prefab is spawned: the parent of its root, or null for the scene's root, and its transform there. */
	WEntity* SpawnParent = nullptr;
	FTransform SpawnTransform;

	/**
	 * The identifiers below it name in the scene what they name in a document of entities: how such a document
	 * refers to what it does not hold. Zero for a scene, which refers to nothing but itself.
	 */
	int64 SharedIdLimit = 0;
};

/**
 * Copies one entity with everything below it, within its scene. It is also the context through which the
 * properties of the originals write their object references and those of the copies read them: a reference is
 * written as a place in a list of the objects referred to, which lasts no longer than the copying of one property.
 */
class FSceneSerializer::FDuplicator final : private IPropertyJsonContext
{
public:
	explicit FDuplicator(WScene& InScene)
		: Scene(InScene)
	{
	}

	WEntity* Duplicate(const WEntity& Source)
	{
		// Every copy exists before any property is copied, so that a copy can refer to a copy that is made later.
		// Components hear that they are attached last, when their data is complete.
		WEntity* const Copy = CopyEntityTree(Source, Source.GetParent());
		CopyComponents();
		CopyAllProperties();
		NotifyComponentsAttached();
		return Copy;
	}

private:
	/** An entity or a component, and the copy that was made of it. */
	template <typename ObjectType>
	struct TCopied
	{
		const ObjectType* Original = nullptr;
		ObjectType* Copy = nullptr;
	};

	/** Creates the copy of an entity under CopyParent, and below it the copies of the entity's descendants. */
	WEntity* CopyEntityTree(const WEntity& Original, WEntity* CopyParent)
	{
		WEntity* const Copy = Scene.CreateEntity(std::string(), CopyParent);
		Entities.push_back({&Original, Copy});
		Copies.emplace(&Original, Copy);

		// The copies are added to the children of other copies, never to the list that is gone through here.
		for (const TObjectPtr<WEntity>& Child : Original.GetChildren())
		{
			if (Child != nullptr)
			{
				CopyEntityTree(*Child, Copy);
			}
		}
		return Copy;
	}

	void CopyComponents()
	{
		for (const TCopied<WEntity>& Entity : Entities)
		{
			for (const TObjectPtr<WComponent>& Original : Entity.Original->GetComponents())
			{
				if (Original == nullptr)
				{
					continue;
				}

				WComponent* const Copy = Entity.Copy->CreateComponentWithId(Original->GetClass(), Scene.AllocateId());
				Components.push_back({Original.Get(), Copy});
				Copies.emplace(Original.Get(), Copy);

				// A component whose class is not available has no properties to copy by reflection: it is what
				// the scene file said, and so is its copy.
				if (const WMissingComponent* const Missing = Cast<WMissingComponent>(Original.Get()))
				{
					WMissingComponent* const MissingCopy = static_cast<WMissingComponent*>(Copy);
					MissingCopy->MissingClassName = Missing->MissingClassName;
					MissingCopy->MissingPluginName = Missing->MissingPluginName;
					MissingCopy->SavedProperties = Missing->SavedProperties;
				}
			}
		}
	}

	void CopyAllProperties()
	{
		for (const TCopied<WEntity>& Entity : Entities)
		{
			CopyProperties(*Entity.Original, *Entity.Copy);
		}
		for (const TCopied<WComponent>& Component : Components)
		{
			if (Cast<WMissingComponent>(Component.Original) == nullptr)
			{
				CopyProperties(*Component.Original, *Component.Copy);
			}
		}
	}

	/**
	 * Gives Copy the value of every saved property of Original, which is of the same class. A value that the property
	 * does not read back keeps the copy's own value, with a warning: code can give a property a value that a scene
	 * file could not hold, such as a quaternion without a length, which a load refuses in the same way.
	 */
	void CopyProperties(const WObject& Original, WObject& Copy)
	{
		for (const FProperty* const Property : FObjectProperties::GetSaved(*Original.GetClass()))
		{
			References.clear();
			const FJsonValue Value = Property->ExportJson(Property->GetValuePtr(&Original), *this);

			std::string Error;
			if (!Property->ImportJson(Property->GetValuePtr(&Copy), Value, *this, Error))
			{
				WW_LOG(LogScene,
					Warning,
					"Copying a {}: its property {} keeps the value of a new one, because its value could not be "
					"copied: {}",
					Original.GetClass()->GetName(),
					Property->GetName(),
					Error);
			}
		}
	}

	void NotifyComponentsAttached()
	{
		for (const TCopied<WEntity>& Entity : Entities)
		{
			for (const TObjectPtr<WComponent>& Component : Entity.Copy->GetComponents())
			{
				Entity.Copy->NotifyComponentAttached(*Component);
			}
		}
	}

	// IPropertyJsonContext
	FJsonValue ExportObjectReference(const WObject& Object) override
	{
		References.push_back(&Object);
		return FJsonValue(static_cast<int64>(References.size() - 1));
	}

	bool ImportObjectReference(const FJsonValue& Json, WObject*& OutObject, std::string& OutError) override
	{
		const bool bIsKnown = Json.IsInteger() && Json.GetInteger() >= 0 &&
			static_cast<std::size_t>(Json.GetInteger()) < References.size();
		if (!bIsKnown)
		{
			OutError = "the reference is not one that was written while the property was copied";
			return false;
		}

		const WObject* const Original = References[static_cast<std::size_t>(Json.GetInteger())];
		const auto Copied = Copies.find(Original);
		// What was not copied is referred to as the original refers to it, which is through a property that does
		// not hold its object as constant.
		OutObject = Copied != Copies.end() ? Copied->second : const_cast<WObject*>(Original);
		return true;
	}

	WScene& Scene;

	/** The copies that were made, in the order of the tree: parents before children. */
	std::vector<TCopied<WEntity>> Entities;
	std::vector<TCopied<WComponent>> Components;

	/** The copy of every entity and component that was copied. */
	std::unordered_map<const WObject*, WObject*> Copies;

	/** The objects that the property being copied refers to, in the order it wrote them. */
	std::vector<const WObject*> References;
};
FJsonValue FSceneSerializer::SaveToJson(const WScene& Scene)
{
	FSaver Saver(Scene, EDocumentKind::Scene);
	return Saver.SaveScene();
}

std::string FSceneSerializer::SaveToText(const WScene& Scene)
{
	return FJsonWriter::Write(SaveToJson(Scene), EJsonFormat::Pretty) + "\n";
}

bool FSceneSerializer::SaveToFile(const WScene& Scene, const std::filesystem::path& Path, std::string& OutError)
{
	return FFileHelper::SaveStringToFile(SaveToText(Scene), Path, OutError);
}

bool FSceneSerializer::IsPrefabFile(const std::filesystem::path& Path)
{
	std::string Extension = FFileHelper::PathToUtf8(Path.extension());
	std::ranges::transform(Extension,
		Extension.begin(),
		[](unsigned char Character) { return static_cast<char>(std::tolower(Character)); });
	return Extension == PrefabFileExtension;
}

WScene* FSceneSerializer::LoadFromJson(
	const FJsonValue& Json, std::string& OutError, std::vector<std::string>* OutWarnings)
{
	FLoader Loader(Json, EDocumentKind::Scene, OutWarnings);
	return Loader.LoadScene(OutError);
}

WScene* FSceneSerializer::LoadFromText(
	std::string_view Text, std::string& OutError, std::vector<std::string>* OutWarnings)
{
	FJsonValue Json;
	std::string ParseError;
	if (!FJsonReader::Parse(Text, Json, ParseError))
	{
		OutError = std::format("the scene is not valid JSON: {}", ParseError);
		return nullptr;
	}

	return LoadFromJson(Json, OutError, OutWarnings);
}

WScene* FSceneSerializer::LoadFromFile(
	const std::filesystem::path& Path, std::string& OutError, std::vector<std::string>* OutWarnings)
{
	std::string Text;
	if (!FFileHelper::LoadFileToString(Path, Text, OutError))
	{
		return nullptr;
	}

	std::string LoadError;
	WScene* const Scene = LoadFromText(Text, LoadError, OutWarnings);
	if (Scene == nullptr)
	{
		OutError = std::format("{}: {}", FFileHelper::PathToUtf8(Path), LoadError);
	}
	return Scene;
}

WEntity* FSceneSerializer::DuplicateEntity(const WEntity& Source)
{
	WScene* const Scene = IsValid(&Source) ? Source.GetScene() : nullptr;
	if (Scene == nullptr)
	{
		WW_LOG(LogScene, Warning, "An entity that has been destroyed cannot be copied");
		return nullptr;
	}

	FDuplicator Duplicator(*Scene);
	return Duplicator.Duplicate(Source);
}

FJsonValue FSceneSerializer::SaveEntitiesToJson(const WScene& Scene, const std::vector<int64>& EntityIds)
{
	FSaver Saver(Scene, EDocumentKind::Entities);
	return Saver.SaveEntities(EntityIds);
}

bool FSceneSerializer::LoadEntitiesFromJson(const FJsonValue& Json,
	WScene& Scene,
	int64 SharedIdLimit,
	std::vector<WEntity*>& OutEntities,
	std::string& OutError,
	std::vector<std::string>* OutWarnings)
{
	FLoader Loader(Json, EDocumentKind::Entities, OutWarnings);
	return Loader.LoadEntities(Scene, SharedIdLimit, OutEntities, OutError);
}

bool FSceneSerializer::IsEntitiesDocument(const FJsonValue& Json)
{
	if (!Json.IsObject())
	{
		return false;
	}

	const FJsonValue* const FormatValue = Json.FindMember("Format");
	return FormatValue != nullptr && FormatValue->IsString() && FormatValue->GetString() == EntitiesFormatName;
}

bool FSceneSerializer::SavePrefabToJson(
	const WEntity& Root, FJsonValue& OutJson, std::string& OutError, std::vector<std::string>* OutWarnings)
{
	const WScene* const Scene = IsValid(&Root) ? Root.GetScene() : nullptr;
	if (Scene == nullptr)
	{
		OutError = "the entity to write as a prefab has been destroyed";
		return false;
	}

	FSaver Saver(*Scene, EDocumentKind::Prefab, OutWarnings);
	return Saver.SavePrefab(Root, OutJson, OutError);
}

bool FSceneSerializer::ReadPrefabDocument(const FJsonValue& Json,
	std::vector<std::string>& OutAssetPaths,
	std::string& OutError,
	std::vector<std::string>* OutWarnings)
{
	FLoader Loader(Json, EDocumentKind::Prefab, OutWarnings);
	return Loader.ReadPrefab(OutAssetPaths, OutError);
}

WEntity* FSceneSerializer::SpawnPrefab(const WPrefab& Prefab,
	WScene& Scene,
	const FTransform& Transform,
	WEntity* Parent,
	std::string& OutError,
	std::vector<std::string>* OutWarnings)
{
	if (!Prefab.HasDocument())
	{
		OutError = "the prefab has no document: one made with NewObject has none until SetDocument gives it one";
		return nullptr;
	}
	if (!IsValid(&Scene))
	{
		OutError = std::format("scene '{}' has been destroyed", Scene.GetName());
		return nullptr;
	}
	if (Parent != nullptr && !IsValid(Parent))
	{
		OutError = "the parent given for the prefab has been destroyed";
		return nullptr;
	}
	if (Parent != nullptr && Parent->GetScene() != &Scene)
	{
		OutError = std::format("the parent given for the prefab is not in scene '{}'", Scene.GetName());
		return nullptr;
	}
	if (!IsFinite(Transform))
	{
		const FVector& Location = Transform.Location;
		const FQuat& Rotation = Transform.Rotation;
		const FVector3f& Scale = Transform.Scale;
		OutError = std::format("the transform to spawn the prefab with is not finite: location ({}, {}, {}), rotation "
							   "(w {}, x {}, y {}, z {}), scale ({}, {}, {})",
			Location.x,
			Location.y,
			Location.z,
			Rotation.w,
			Rotation.x,
			Rotation.y,
			Rotation.z,
			Scale.x,
			Scale.y,
			Scale.z);
		return nullptr;
	}

	FLoader Loader(Prefab.GetDocument(), EDocumentKind::Prefab, OutWarnings);
	return Loader.SpawnPrefab(Scene, Transform, Parent);
}
