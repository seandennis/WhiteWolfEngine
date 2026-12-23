#include "Scene/SceneSerializer.h"

#include "Assets/AssetManager.h"
#include "Json/JsonReader.h"
#include "Json/JsonValue.h"
#include "Logging/LogMessage.h"
#include "Logging/LogVerbosity.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Math/WorldSector.h"
#include "Object/GarbageCollector.h"
#include "Object/ObjectGlobals.h"
#include "Reflection/PropertyValueTraits.h"
#include "Rendering/StaticMesh.h"
#include "Rendering/StaticMeshComponent.h"
#include "Scene/Entity.h"
#include "Scene/MissingComponent.h"
#include "Scene/Scene.h"
#include "Scene/TestSceneObjects.h"
#include "TestSupport/ScopedLogCapture.h"

#include <doctest/doctest.h>

#include <cmath>
#include <format>
#include <limits>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

namespace
{
	using FIds = std::vector<int64>;

	FJsonValue Parse(std::string_view Text)
	{
		FJsonValue Json;
		std::string Error;
		const bool bParsed = FJsonReader::Parse(Text, Json, Error);
		INFO("Error: ", Error);
		REQUIRE(bParsed);
		return Json;
	}

	/** Wraps entity records in a valid document of entities. */
	FJsonValue DocumentWithEntities(std::string_view Entities)
	{
		return Parse(R"({"Format": "WhiteWolfEntities", "Version": 1, "Entities": [)" + std::string(Entities) + "]}");
	}

	/** Writes entities of a scene as a document of entities. */
	FJsonValue Write(const WScene& Scene, const std::vector<const WEntity*>& Entities)
	{
		FIds EntityIds;
		for (const WEntity* const Entity : Entities)
		{
			EntityIds.push_back(Entity->GetId());
		}
		return FSceneSerializer::SaveEntitiesToJson(Scene, EntityIds);
	}

	/** Returns the identifiers of the entities that a document holds, in its order. */
	FIds ListIds(const FJsonValue& Document)
	{
		FIds EntityIds;
		for (const FJsonValue& Record : Document.FindMember("Entities")->GetElements())
		{
			EntityIds.push_back(Record.FindMember("Id")->GetInteger());
		}
		return EntityIds;
	}

	/** Returns what a document holds of an entity, or null if it does not hold the entity. */
	const FJsonValue* FindRecord(const FJsonValue& Document, const WEntity& Entity)
	{
		for (const FJsonValue& Record : Document.FindMember("Entities")->GetElements())
		{
			if (Record.FindMember("Id")->GetInteger() == Entity.GetId())
			{
				return &Record;
			}
		}
		return nullptr;
	}

	/** Creates the entities of a document that the test expects to be valid, and returns the top ones. */
	std::vector<WEntity*> LoadValid(
		const FJsonValue& Document, WScene& Scene, int64 SharedIdLimit, std::vector<std::string>& OutWarnings)
	{
		std::vector<WEntity*> Entities;
		std::string Error;
		const bool bLoaded =
			FSceneSerializer::LoadEntitiesFromJson(Document, Scene, SharedIdLimit, Entities, Error, &OutWarnings);
		INFO("Error: ", Error);
		REQUIRE(bLoaded);
		CHECK(Error.empty());
		return Entities;
	}

	/** Creates the entities of a document that the test expects to be valid and free of warnings. */
	std::vector<WEntity*> LoadClean(const FJsonValue& Document, WScene& Scene, int64 SharedIdLimit)
	{
		std::vector<std::string> Warnings;
		std::vector<WEntity*> Entities = LoadValid(Document, Scene, SharedIdLimit, Warnings);
		for (const std::string& Warning : Warnings)
		{
			INFO("Warning: ", Warning);
			CHECK(false);
		}
		return Entities;
	}

	/** Tries to create the entities of a document that the test expects to be refused, and returns the reason. */
	std::string LoadInvalid(const FJsonValue& Document, WScene& Scene)
	{
		const std::string SceneBefore = FSceneSerializer::SaveToText(Scene);
		const int32 ObjectCountBefore = FGarbageCollector::GetObjectCount();
		const std::vector<WEntity*> EntitiesBefore = {nullptr};
		std::vector<WEntity*> Entities = EntitiesBefore;
		std::string Error;

		const bool bLoaded =
			FSceneSerializer::LoadEntitiesFromJson(Document, Scene, Scene.GetNextId(), Entities, Error);
		REQUIRE_FALSE(bLoaded);
		CHECK_FALSE(Error.empty());

		// A refused document leaves everything as it was: what it was to fill, and the scene with the identifier
		// that it gives out next, which a scene file holds.
		CHECK(Entities == EntitiesBefore);
		CHECK(FSceneSerializer::SaveToText(Scene) == SceneBefore);
		CollectGarbage();
		CHECK(FGarbageCollector::GetObjectCount() == ObjectCountBefore);
		return Error;
	}

	std::string LoadInvalidText(std::string_view Text, WScene& Scene)
	{
		return LoadInvalid(Parse(Text), Scene);
	}

	/** Returns the messages that a capture holds which are warnings or worse. */
	std::vector<std::string> ListProblems(const FScopedLogCapture& Capture)
	{
		std::vector<std::string> Problems;
		for (const FLogMessage& Message : Capture.GetMessages())
		{
			if (Message.Verbosity <= ELogVerbosity::Warning)
			{
				Problems.push_back(Message.Text);
			}
		}
		return Problems;
	}

	/**
	 * What most of the tests copy from: a Player with an Arm below it, and an Enemy beside them. The components of
	 * the Player and the Arm refer to each other, and the Arm's refers out of the Player's tree, to the Enemy.
	 */
	struct FSampleEntities
	{
		WEntity* Enemy = nullptr;
		WTestComponent* EnemyComponent = nullptr;
		WEntity* Player = nullptr;
		WTestComponent* PlayerComponent = nullptr;
		WEntity* Arm = nullptr;
		WTestComponent* ArmComponent = nullptr;
	};

	FSampleEntities FillSampleScene(WScene& Scene)
	{
		FSampleEntities Sample;
		Sample.Enemy = Scene.CreateEntity("Enemy");
		Sample.EnemyComponent = Sample.Enemy->AddComponent<WTestComponent>();
		Sample.EnemyComponent->Label = "Villain";

		Sample.Player = Scene.CreateEntity("Player");
		FTransform PlayerTransform;
		PlayerTransform.Location = FVector(10.0, 0.0, -4.0);
		PlayerTransform.Scale = FVector3f(2.0f);
		Sample.Player->SetRelativeTransform(PlayerTransform);
		Sample.PlayerComponent = Sample.Player->AddComponent<WTestComponent>();
		Sample.PlayerComponent->Label = "Hero";
		Sample.PlayerComponent->Health = 75;
		Sample.PlayerComponent->CachedDistance = 99.0f;

		Sample.Arm = Scene.CreateEntity("Arm", Sample.Player);
		FTransform ArmTransform;
		ArmTransform.Location = FVector(1.0, 2.0, 3.0);
		Sample.Arm->SetRelativeTransform(ArmTransform);
		Sample.ArmComponent = Sample.Arm->AddComponent<WTestComponent>();
		Sample.ArmComponent->Label = "Grip";

		Sample.PlayerComponent->TargetEntity = Sample.Arm;
		Sample.PlayerComponent->Partner = Sample.ArmComponent;
		Sample.PlayerComponent->Waypoints = {Sample.Arm, nullptr, Sample.Player};
		Sample.ArmComponent->TargetEntity = Sample.Enemy;
		Sample.ArmComponent->Partner = Sample.EnemyComponent;
		return Sample;
	}

	/** The copies that a load made of the sample's Player and of what is below it. */
	struct FSampleCopies
	{
		WEntity* Player = nullptr;
		WTestComponent* PlayerComponent = nullptr;
		WEntity* Arm = nullptr;
		WTestComponent* ArmComponent = nullptr;
	};

	FSampleCopies FindSampleCopies(const std::vector<WEntity*>& TopEntities)
	{
		FSampleCopies Copies;
		REQUIRE(TopEntities.size() == 1);
		Copies.Player = TopEntities[0];
		Copies.PlayerComponent = Copies.Player->FindComponent<WTestComponent>();
		REQUIRE(Copies.PlayerComponent != nullptr);
		REQUIRE(Copies.Player->GetChildren().size() == 1);
		Copies.Arm = Copies.Player->GetChildren()[0];
		Copies.ArmComponent = Copies.Arm->FindComponent<WTestComponent>();
		REQUIRE(Copies.ArmComponent != nullptr);
		return Copies;
	}
}

TEST_SUITE("FSceneSerializer entities")
{
	TEST_CASE("A document of entities says what it is, and holds its entities as a scene file has them")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		const FSampleEntities Sample = FillSampleScene(*Scene.Get());

		const FJsonValue Document = Write(*Scene.Get(), {Sample.Enemy, Sample.Player});

		// Everything the scene has was asked for, and nothing has a parent that was not written.
		FJsonValue Expected = FJsonValue::MakeObject();
		Expected.SetMember("Format", "WhiteWolfEntities");
		Expected.SetMember("Version", FSceneSerializer::EntitiesFormatVersion);
		Expected.SetMember("WorldOrigin", Parse("[0, 0, 0]"));
		Expected.SetMember("Entities", *FSceneSerializer::SaveToJson(*Scene.Get()).FindMember("Entities"));
		CHECK(Document == Expected);
	}

	TEST_CASE("Each entity that is asked for is written with everything below it, in the order of the scene")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Scene;
		WEntity* const House = Scene->CreateEntity("House");
		WEntity* const Room = Scene->CreateEntity("Room", House);
		const WEntity* const Chair = Scene->CreateEntity("Chair", Room);
		WEntity* const Garden = Scene->CreateEntity("Garden");
		const WEntity* const Tree = Scene->CreateEntity("Tree", Garden);
		const WEntity* const Road = Scene->CreateEntity("Road");
		const int64 HouseId = House->GetId();
		const int64 RoomId = Room->GetId();
		const int64 ChairId = Chair->GetId();
		const int64 GardenId = Garden->GetId();
		const int64 TreeId = Tree->GetId();
		const int64 RoadId = Road->GetId();

		// The order they are asked for in is not the order they are written in.
		CHECK(ListIds(Write(*Scene.Get(), {Garden, House})) == FIds{HouseId, RoomId, ChairId, GardenId, TreeId});
		CHECK(ListIds(Write(*Scene.Get(), {Room})) == FIds{RoomId, ChairId});
		// What is asked for and is also below something that is asked for is written once, where it is.
		CHECK(ListIds(Write(*Scene.Get(), {Chair, House, Room})) == FIds{HouseId, RoomId, ChairId});
		CHECK(ListIds(Write(*Scene.Get(), {Road, Road})) == FIds{RoadId});
		CHECK(ListIds(Write(*Scene.Get(), {})).empty());
		CHECK(ListProblems(Capture).empty());
	}

	TEST_CASE("An entity whose parent is not written with it names that parent and says where it is in the world")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		const FSampleEntities Sample = FillSampleScene(*Scene.Get());
		const WEntity* const Hand = Scene->CreateEntity("Hand", Sample.Arm);

		const FJsonValue Document = Write(*Scene.Get(), {Sample.Arm});

		const FJsonValue* const ArmRecord = FindRecord(Document, *Sample.Arm);
		REQUIRE(ArmRecord != nullptr);
		REQUIRE(ArmRecord->FindMember("Parent") != nullptr);
		CHECK(ArmRecord->FindMember("Parent")->GetInteger() == Sample.Player->GetId());
		const FJsonValue* const WorldTransform = ArmRecord->FindMember("WorldTransform");
		REQUIRE(WorldTransform != nullptr);
		FTransform Written;
		std::string Error;
		REQUIRE(TPropertyValueTraits<FTransform>::FromJson(*WorldTransform, Written, Error));
		// The Player is at (10, 0, -4) and twice its size, and the Arm at (1, 2, 3) in it.
		CHECK(Written.Location == FVector(12.0, 4.0, 2.0));
		CHECK(Written.Scale == FVector3f(2.0f));
		// The relative transform is still what its properties say.
		CHECK(*ArmRecord->FindMember("Properties") ==
			*FindRecord(FSceneSerializer::SaveToJson(*Scene.Get()), *Sample.Arm)->FindMember("Properties"));

		// What is written below it has its parent in the document, and needs no place in the world.
		const FJsonValue* const HandRecord = FindRecord(Document, *Hand);
		REQUIRE(HandRecord != nullptr);
		CHECK(HandRecord->FindMember("Parent")->GetInteger() == Sample.Arm->GetId());
		CHECK(HandRecord->FindMember("WorldTransform") == nullptr);

		// Neither does an entity that has no parent.
		const FJsonValue Whole = Write(*Scene.Get(), {Sample.Player});
		const FJsonValue* const PlayerRecord = FindRecord(Whole, *Sample.Player);
		REQUIRE(PlayerRecord != nullptr);
		CHECK(PlayerRecord->FindMember("Parent") == nullptr);
		CHECK(PlayerRecord->FindMember("WorldTransform") == nullptr);
		REQUIRE(FindRecord(Whole, *Sample.Arm) != nullptr);
		CHECK(FindRecord(Whole, *Sample.Arm)->FindMember("WorldTransform") == nullptr);
	}

	TEST_CASE("An identifier that no entity of the scene has is left out, with a warning")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Scene;
		Scene->SetName("Level");
		WEntity* const Lamp = Scene->CreateEntity("Lamp");
		// A component has an identifier of the scene too, and is no entity.
		const WComponent* const Component = Lamp->AddComponent<WTestOtherComponent>();

		const FJsonValue Document =
			FSceneSerializer::SaveEntitiesToJson(*Scene.Get(), {99, Component->GetId(), Lamp->GetId()});

		CHECK(ListIds(Document) == FIds{Lamp->GetId()});
		const std::vector<std::string> Expected = {
			"Scene 'Level' has no entity 99 to write; it is left out",
			std::format("Scene 'Level' has no entity {} to write; it is left out", Component->GetId()),
		};
		CHECK(ListProblems(Capture) == Expected);
	}

	TEST_CASE("A reference is written as an identifier whether or not what it names is written too")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Scene;
		const FSampleEntities Sample = FillSampleScene(*Scene.Get());

		const FJsonValue Document = Write(*Scene.Get(), {Sample.Arm});

		const FJsonValue* const ArmRecord = FindRecord(Document, *Sample.Arm);
		REQUIRE(ArmRecord != nullptr);
		const FJsonValue& Properties = *ArmRecord->FindMember("Components")->GetElements()[0].FindMember("Properties");
		CHECK(Properties.FindMember("TargetEntity")->GetInteger() == Sample.Enemy->GetId());
		CHECK(Properties.FindMember("Partner")->GetInteger() == Sample.EnemyComponent->GetId());
		CHECK(ListProblems(Capture).empty());
	}

	TEST_CASE("A reference that cannot be written is null, with a warning that says what was being written")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Scene;
		Scene->SetName("Level");
		const FScopedTestScene OtherScene;
		WEntity* const Lamp = Scene->CreateEntity("Lamp");
		WTestComponent* const Component = Lamp->AddComponent<WTestComponent>();
		Component->TargetEntity = OtherScene->CreateEntity("Stranger");

		const FJsonValue Document = Write(*Scene.Get(), {Lamp});

		const FJsonValue& Properties =
			*FindRecord(Document, *Lamp)->FindMember("Components")->GetElements()[0].FindMember("Properties");
		CHECK(Properties.FindMember("TargetEntity")->IsNull());
		const std::vector<std::string> Expected = {
			std::format("Writing entities of scene 'Level': property TargetEntity of component {} (WTestComponent) of "
						"entity {} 'Lamp' refers to a WEntity that is not part of the scene and has no asset path; the "
						"reference is written as null",
				Component->GetId(),
				Lamp->GetId()),
		};
		CHECK(ListProblems(Capture) == Expected);
	}

	TEST_CASE("Only an object whose format is that of a document of entities is taken for one")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		Scene->CreateEntity("Lamp");

		CHECK(FSceneSerializer::IsEntitiesDocument(FSceneSerializer::SaveEntitiesToJson(*Scene.Get(), {1})));
		CHECK(FSceneSerializer::IsEntitiesDocument(Parse(R"({"Format": "WhiteWolfEntities"})")));

		CHECK_FALSE(FSceneSerializer::IsEntitiesDocument(FSceneSerializer::SaveToJson(*Scene.Get())));
		CHECK_FALSE(FSceneSerializer::IsEntitiesDocument(Parse(R"({"Format": "whitewolfentities"})")));
		CHECK_FALSE(FSceneSerializer::IsEntitiesDocument(Parse(R"({"Format": 1})")));
		CHECK_FALSE(FSceneSerializer::IsEntitiesDocument(Parse(R"({"Version": 1, "Entities": []})")));
		CHECK_FALSE(FSceneSerializer::IsEntitiesDocument(Parse(R"(["WhiteWolfEntities"])")));
		CHECK_FALSE(FSceneSerializer::IsEntitiesDocument(Parse(R"("WhiteWolfEntities")")));
		CHECK_FALSE(FSceneSerializer::IsEntitiesDocument(FJsonValue()));
	}

	TEST_CASE("The entities of a document are created again, with identifiers of their own")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		const FSampleEntities Sample = FillSampleScene(*Scene.Get());
		const FJsonValue Document = Write(*Scene.Get(), {Sample.Player});
		const int64 NextIdBefore = Scene->GetNextId();
		const std::string OriginalsBefore = FSceneSerializer::SaveToText(*Scene.Get());

		const FSampleCopies Copies = FindSampleCopies(LoadClean(Document, *Scene.Get(), Scene->GetNextId()));

		// Entities get their identifiers in the order of the document, and components after them.
		CHECK(Copies.Player != Sample.Player);
		CHECK(Copies.Player->GetId() == NextIdBefore);
		CHECK(Copies.Arm->GetId() == NextIdBefore + 1);
		CHECK(Copies.PlayerComponent->GetId() == NextIdBefore + 2);
		CHECK(Copies.ArmComponent->GetId() == NextIdBefore + 3);
		CHECK(Scene->GetNextId() == NextIdBefore + 4);
		CHECK(Scene->FindEntityById(Copies.Player->GetId()) == Copies.Player);
		CHECK(Scene->FindComponentById(Copies.ArmComponent->GetId()) == Copies.ArmComponent);

		CHECK(Copies.Player->GetScene() == Scene.Get());
		CHECK(Copies.Player->GetName() == "Player");
		CHECK(Copies.Player->GetRelativeTransform().Location == FVector(10.0, 0.0, -4.0));
		CHECK(Copies.Player->GetRelativeTransform().Scale == FVector3f(2.0f));
		CHECK(Copies.Player->GetComponents().size() == 1);
		CHECK(Copies.PlayerComponent->GetOwner() == Copies.Player);
		CHECK(Copies.PlayerComponent->Label == "Hero");
		CHECK(Copies.PlayerComponent->Health == 75);
		// What is not saved with a scene is not copied either.
		CHECK(Copies.PlayerComponent->CachedDistance == 0.0f);
		CHECK(Copies.Arm->GetName() == "Arm");
		CHECK(Copies.Arm->GetParent() == Copies.Player);
		CHECK(Copies.Arm->GetRelativeTransform().Location == FVector(1.0, 2.0, 3.0));
		CHECK(Copies.ArmComponent->Label == "Grip");

		// An entity without a parent becomes the last at the root of the scene.
		CHECK(Copies.Player->GetParent() == nullptr);
		REQUIRE(Scene->GetRootEntities().size() == 3);
		CHECK(Scene->GetRootEntities()[2] == Copies.Player);

		// The originals are as they were: without the copies, the scene is what it was, but for the identifier that
		// it gives out next, which comes before its properties in its text.
		Copies.Player->Destroy();
		const std::string OriginalsAfter = FSceneSerializer::SaveToText(*Scene.Get());
		CHECK(OriginalsAfter.substr(OriginalsAfter.find("\"Properties\"")) ==
			OriginalsBefore.substr(OriginalsBefore.find("\"Properties\"")));
	}

	TEST_CASE("A reference to what the document holds becomes one to its copy, wherever in the document that is")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		const FSampleEntities Sample = FillSampleScene(*Scene.Get());
		const FJsonValue Document = Write(*Scene.Get(), {Sample.Player});

		const FSampleCopies Copies = FindSampleCopies(LoadClean(Document, *Scene.Get(), Scene->GetNextId()));

		// The Player's component refers to the Arm and its component, which come after it in the document.
		CHECK(Copies.PlayerComponent->TargetEntity == Copies.Arm);
		CHECK(Copies.PlayerComponent->Partner.Get() == Copies.ArmComponent);
		REQUIRE(Copies.PlayerComponent->Waypoints.size() == 3);
		CHECK(Copies.PlayerComponent->Waypoints[0] == Copies.Arm);
		CHECK(Copies.PlayerComponent->Waypoints[1] == nullptr);
		CHECK(Copies.PlayerComponent->Waypoints[2] == Copies.Player);

		// The originals refer to what they referred to.
		CHECK(Sample.PlayerComponent->TargetEntity == Sample.Arm);
		CHECK(Sample.PlayerComponent->Partner.Get() == Sample.ArmComponent);
		CHECK(Sample.PlayerComponent->Waypoints[2] == Sample.Player);
	}

	TEST_CASE("With shared identifiers, a reference out of the document is to what the scene has under it")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		const FSampleEntities Sample = FillSampleScene(*Scene.Get());
		const FJsonValue Document = Write(*Scene.Get(), {Sample.Player});

		const FSampleCopies Copies = FindSampleCopies(LoadClean(Document, *Scene.Get(), Scene->GetNextId()));

		CHECK(Copies.ArmComponent->TargetEntity == Sample.Enemy);
		CHECK(Copies.ArmComponent->Partner.Get() == Sample.EnemyComponent);
	}

	TEST_CASE("Without shared identifiers, a reference out of the document is left empty, with a warning")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Scene;
		const FSampleEntities Sample = FillSampleScene(*Scene.Get());
		// A list is read whole or not at all, as in a scene file: one reference out of the document empties it.
		Sample.PlayerComponent->Waypoints = {Sample.Arm, Sample.Enemy};
		const FJsonValue Document = Write(*Scene.Get(), {Sample.Player});
		std::vector<std::string> Warnings;

		const FSampleCopies Copies = FindSampleCopies(LoadValid(Document, *Scene.Get(), 0, Warnings));

		CHECK(Copies.ArmComponent->TargetEntity == nullptr);
		CHECK(Copies.ArmComponent->Partner.Get() == nullptr);
		CHECK(Copies.PlayerComponent->Waypoints.empty());
		// What the document holds is still referred to.
		CHECK(Copies.PlayerComponent->TargetEntity == Copies.Arm);
		CHECK(Copies.PlayerComponent->Partner.Get() == Copies.ArmComponent);

		// The warnings name the copies, which are what is now without the references.
		const std::string NotShared = "is the identifier of nothing in the document, and is not one that the document "
									  "shares with the scene";
		const std::vector<std::string> Expected = {
			std::format("component {} (WTestComponent) of entity {}: property \"Waypoints\": element 1: {} {}",
				Copies.PlayerComponent->GetId(),
				Copies.Player->GetId(),
				Sample.Enemy->GetId(),
				NotShared),
			std::format("component {} (WTestComponent) of entity {}: property \"TargetEntity\": {} {}",
				Copies.ArmComponent->GetId(),
				Copies.Arm->GetId(),
				Sample.Enemy->GetId(),
				NotShared),
			std::format("component {} (WTestComponent) of entity {}: property \"Partner\": {} {}",
				Copies.ArmComponent->GetId(),
				Copies.Arm->GetId(),
				Sample.EnemyComponent->GetId(),
				NotShared),
		};
		CHECK(Warnings == Expected);

		// The same sentences are in the log, as those of entities that were loaded.
		const std::vector<std::string> Logged = ListProblems(Capture);
		REQUIRE(Logged.size() == Expected.size());
		CHECK(Logged[0] == "Loading entities: " + Expected[0]);
	}

	TEST_CASE("A shared identifier that the scene no longer has anything under leaves the reference empty")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Scene;
		const FSampleEntities Sample = FillSampleScene(*Scene.Get());
		const FJsonValue Document = Write(*Scene.Get(), {Sample.Player});
		const int64 EnemyId = Sample.Enemy->GetId();
		const int64 EnemyComponentId = Sample.EnemyComponent->GetId();
		Sample.Enemy->Destroy();
		std::vector<std::string> Warnings;

		const FSampleCopies Copies = FindSampleCopies(LoadValid(Document, *Scene.Get(), Scene->GetNextId(), Warnings));

		CHECK(Copies.ArmComponent->TargetEntity == nullptr);
		CHECK(Copies.ArmComponent->Partner.Get() == nullptr);
		const std::vector<std::string> Expected = {
			std::format("component {} (WTestComponent) of entity {}: property \"TargetEntity\": there is no entity or "
						"component with the identifier {}",
				Copies.ArmComponent->GetId(),
				Copies.Arm->GetId(),
				EnemyId),
			std::format("component {} (WTestComponent) of entity {}: property \"Partner\": there is no entity or "
						"component with the identifier {}",
				Copies.ArmComponent->GetId(),
				Copies.Arm->GetId(),
				EnemyComponentId),
		};
		CHECK(Warnings == Expected);
	}

	TEST_CASE("An entity whose parent was not written is put under that parent, if a shared identifier finds it")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		const FSampleEntities Sample = FillSampleScene(*Scene.Get());
		WEntity* const Leg = Scene->CreateEntity("Leg", Sample.Player);
		const FJsonValue Document = Write(*Scene.Get(), {Sample.Arm});

		const std::vector<WEntity*> Entities = LoadClean(Document, *Scene.Get(), Scene->GetNextId());

		REQUIRE(Entities.size() == 1);
		WEntity* const ArmCopy = Entities[0];
		CHECK(ArmCopy->GetParent() == Sample.Player);
		// It is the parent's last child, and where the original is: it has the original's relative transform.
		REQUIRE(Sample.Player->GetChildren().size() == 3);
		CHECK(Sample.Player->GetChildren()[0] == Sample.Arm);
		CHECK(Sample.Player->GetChildren()[1] == Leg);
		CHECK(Sample.Player->GetChildren()[2] == ArmCopy);
		CHECK(ArmCopy->GetRelativeTransform().Location == FVector(1.0, 2.0, 3.0));
		CHECK(ArmCopy->GetRelativeTransform().Scale == FVector3f(1.0f));
		CHECK(ArmCopy->GetWorldTransform().Location == FVector(12.0, 4.0, 2.0));
	}

	TEST_CASE("An entity that does not find its parent is put at the root, where it was in the world")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Scene;
		const FSampleEntities Sample = FillSampleScene(*Scene.Get());
		const FJsonValue Document = Write(*Scene.Get(), {Sample.Arm});
		const int64 PlayerId = Sample.Player->GetId();
		int64 SharedIdLimit = 0;

		SUBCASE("No identifier is shared")
		{
			SharedIdLimit = 0;
		}
		SUBCASE("The parent's identifier is the first that is not shared")
		{
			SharedIdLimit = PlayerId;
		}
		SUBCASE("The parent is gone from the scene")
		{
			SharedIdLimit = Scene->GetNextId();
			Sample.Player->Destroy();
		}

		// The Arm's own reference out of the document is not what is looked at here.
		std::vector<std::string> Warnings;
		const std::vector<WEntity*> Entities = LoadValid(Document, *Scene.Get(), SharedIdLimit, Warnings);

		REQUIRE(Entities.size() == 1);
		WEntity* const ArmCopy = Entities[0];
		CHECK(ArmCopy->GetParent() == nullptr);
		CHECK(Scene->GetRootEntities().back() == ArmCopy);
		CHECK(ArmCopy->GetWorldTransform().Location == FVector(12.0, 4.0, 2.0));
		CHECK(ArmCopy->GetWorldTransform().Scale == FVector3f(2.0f));
		// That its parent is not there is nothing to warn of: it is what pasting into another scene is.
		for (const std::string& Warning : Warnings)
		{
			CAPTURE(Warning);
			CHECK(Warning.find("property \"") != std::string::npos);
		}
	}

	TEST_CASE("The parent's identifier is shared from the limit just above it")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		const FSampleEntities Sample = FillSampleScene(*Scene.Get());
		const FJsonValue Document = Write(*Scene.Get(), {Sample.Arm});
		std::vector<std::string> Warnings;

		const std::vector<WEntity*> Entities = LoadValid(Document, *Scene.Get(), Sample.Player->GetId() + 1, Warnings);

		REQUIRE(Entities.size() == 1);
		CHECK(Entities[0]->GetParent() == Sample.Player);
	}

	TEST_CASE("The identifier that a property refers to is shared from the limit just above it")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Scene;
		const FSampleEntities Sample = FillSampleScene(*Scene.Get());
		const FJsonValue Document = Write(*Scene.Get(), {Sample.Player});
		// The Arm's component refers to the Enemy and to the Enemy's component, whose identifier is the next.
		const int64 EnemyComponentId = Sample.EnemyComponent->GetId();
		REQUIRE(EnemyComponentId == Sample.Enemy->GetId() + 1);
		std::vector<std::string> Warnings;

		const FSampleCopies Copies = FindSampleCopies(LoadValid(Document, *Scene.Get(), EnemyComponentId, Warnings));

		// The limit is the first identifier that is not shared: the Enemy's is just below it.
		CHECK(Copies.ArmComponent->TargetEntity == Sample.Enemy);
		CHECK(Copies.ArmComponent->Partner.Get() == nullptr);
		const std::vector<std::string> Expected = {
			std::format("component {} (WTestComponent) of entity {}: property \"Partner\": {} is the identifier of "
						"nothing in the document, and is not one that the document shares with the scene",
				Copies.ArmComponent->GetId(),
				Copies.Arm->GetId(),
				EnemyComponentId),
		};
		CHECK(Warnings == Expected);
	}

	TEST_CASE("No identifier that the scene has yet to give out is shared, whatever the limit")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Scene;
		Scene->CreateEntity("Lamp");
		// The first entity that is created gets the very identifier that the document names as a parent and refers
		// to: taken for the scene's, it would make the copy its own parent.
		const int64 NextId = Scene->GetNextId();
		const FJsonValue Document = DocumentWithEntities(std::format(
			R"({{"Id": 40, "Parent": {0}, "Properties": {{"Name": "Lamp"}},
				"Components": [{{"Id": 41, "Class": "WTestComponent", "Properties": {{"TargetEntity": {0}}}}}]}})",
			NextId));
		std::vector<std::string> Warnings;

		const std::vector<WEntity*> Entities =
			LoadValid(Document, *Scene.Get(), std::numeric_limits<int64>::max(), Warnings);

		REQUIRE(Entities.size() == 1);
		CHECK(Entities[0]->GetId() == NextId);
		CHECK(Entities[0]->GetParent() == nullptr);
		const WTestComponent* const Component = Entities[0]->FindComponent<WTestComponent>();
		REQUIRE(Component != nullptr);
		CHECK(Component->TargetEntity == nullptr);
		REQUIRE(Warnings.size() == 1);
		CHECK(Warnings[0].find("is not one that the document shares with the scene") != std::string::npos);
	}

	TEST_CASE("An entity may come before its parent in a document, and only what has no parent in it is returned")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		const FJsonValue Document = DocumentWithEntities(R"(
			{"Id": 5, "Parent": 6, "Properties": {"Name": "Wheel"}},
			{"Id": 6, "Parent": 7, "Properties": {"Name": "Axle"}},
			{"Id": 7, "Properties": {"Name": "Cart"}},
			{"Id": 8, "Parent": null, "Properties": {"Name": "Horse"}})");

		const std::vector<WEntity*> Entities = LoadClean(Document, *Scene.Get(), 0);

		REQUIRE(Entities.size() == 2);
		WEntity* const Cart = Entities[0];
		CHECK(Cart->GetName() == "Cart");
		CHECK(Entities[1]->GetName() == "Horse");
		REQUIRE(Cart->GetChildren().size() == 1);
		const WEntity* const Axle = Cart->GetChildren()[0];
		CHECK(Axle->GetName() == "Axle");
		REQUIRE(Axle->GetChildren().size() == 1);
		CHECK(Axle->GetChildren()[0]->GetName() == "Wheel");
		// The scene has them in the order of the document, each with a new identifier.
		REQUIRE(Scene->GetRootEntities().size() == 2);
		CHECK(Scene->GetRootEntities()[0] == Cart);
		CHECK(Axle->GetChildren()[0]->GetId() == 1);
		CHECK(Cart->GetId() == 3);
	}

	TEST_CASE("Components hear that they are attached once every property of every copy is set")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		const FSampleEntities Sample = FillSampleScene(*Scene.Get());
		const FJsonValue Document = Write(*Scene.Get(), {Sample.Player});
		FTestComponentStats::Get().Events.clear();

		LoadClean(Document, *Scene.Get(), Scene->GetNextId());

		// Each is told with the label that it was given by its properties, in the order of the document.
		const std::vector<std::string> Expected = {"Attached Hero", "Attached Grip"};
		CHECK(FTestComponentStats::Get().Events == Expected);
	}

	TEST_CASE("Components hear that they are attached once their entity is where it was in the world")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Scene;
		const FSampleEntities Sample = FillSampleScene(*Scene.Get());
		const FJsonValue Document = Write(*Scene.Get(), {Sample.Arm});
		std::vector<FVector> LocationsWhenAttached;
		FTestComponentStats::Get().OnAttached = [&LocationsWhenAttached](WTestComponent& Component)
		{
			LocationsWhenAttached.push_back(Component.GetOwner()->GetWorldLocation());
		};

		// Without shared identifiers the Arm does not find its parent. It is put at the root, where it was in the
		// world, which is not where its relative transform has it there.
		std::vector<std::string> Warnings;
		LoadValid(Document, *Scene.Get(), 0, Warnings);

		REQUIRE(LocationsWhenAttached.size() == 1);
		CHECK(LocationsWhenAttached[0] == FVector(12.0, 4.0, 2.0));
	}

	TEST_CASE("A reference to an asset is read as a scene reads it")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WEntity* const Crate = Scene->CreateEntity("Crate");
		std::string Error;
		WStaticMesh* const Cube = FAssetManager::Load<WStaticMesh>(FAssetManager::CubeShape, Error);
		REQUIRE(Cube != nullptr);
		Crate->AddComponent<WStaticMeshComponent>()->Mesh = Cube;
		const FJsonValue Document = Write(*Scene.Get(), {Crate});

		const std::vector<WEntity*> Entities = LoadClean(Document, *Scene.Get(), 0);

		REQUIRE(Entities.size() == 1);
		const WStaticMeshComponent* const Component = Entities[0]->FindComponent<WStaticMeshComponent>();
		REQUIRE(Component != nullptr);
		CHECK(Component->Mesh == Cube);
	}

	TEST_CASE("A component whose class is not available is kept with its data, under a new identifier")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Scene;
		Scene->CreateEntity("Lamp");
		const FJsonValue Document = DocumentWithEntities(R"(
			{"Id": 40, "Properties": {"Name": "Robot"}, "Components": [
				{"Id": 41, "Class": "WGoneComponent", "Properties": {"Speed": 3, "Target": 40}},
				{"Id": 42, "Class": "WTestAbstractComponent"},
				{"Id": 43, "Class": "WScene"}]})");
		std::vector<std::string> Warnings;

		const std::vector<WEntity*> Entities = LoadValid(Document, *Scene.Get(), 0, Warnings);

		REQUIRE(Entities.size() == 1);
		const WEntity* const Robot = Entities[0];
		REQUIRE(Robot->GetComponents().size() == 3);
		const WMissingComponent* const Gone = Cast<WMissingComponent>(Robot->GetComponents()[0].Get());
		REQUIRE(Gone != nullptr);
		CHECK(Gone->GetId() == 3);
		CHECK(Scene->FindComponentById(3) == Gone);
		CHECK(Gone->GetMissingClassName() == "WGoneComponent");
		// The data is what the document has, the identifiers in it too.
		CHECK(Gone->GetSavedProperties() == Parse(R"({"Speed": 3, "Target": 40})"));
		const WMissingComponent* const Abstract = Cast<WMissingComponent>(Robot->GetComponents()[1].Get());
		REQUIRE(Abstract != nullptr);
		CHECK(Abstract->GetMissingClassName() == "WTestAbstractComponent");
		CHECK(Abstract->GetSavedProperties() == FJsonValue::MakeObject());

		// The warnings name the copies.
		const std::string Kept = "its data is kept and will be saved again unchanged";
		const std::vector<std::string> Expected = {
			"component 3 of entity 2: the class WGoneComponent may be a class of the scripts, which are not loaded; " +
				Kept,
			"component 4 of entity 2: the class WTestAbstractComponent is abstract; " + Kept,
			"component 5 of entity 2: the class WScene is not a component class; " + Kept,
		};
		CHECK(Warnings == Expected);

		// Written again, it is the data that was read.
		const FJsonValue Again = Write(*Scene.Get(), {Robot});
		const FJsonValue& Component = FindRecord(Again, *Robot)->FindMember("Components")->GetElements()[0];
		CHECK(Component.FindMember("Class")->GetString() == "WGoneComponent");
		CHECK(*Component.FindMember("Properties") == Parse(R"({"Speed": 3, "Target": 40})"));
	}

	TEST_CASE("A reference to a component that is kept without its class is one to what the document holds")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Scene;
		const FJsonValue Document = DocumentWithEntities(R"(
			{"Id": 40, "Properties": {"Name": "Robot"}, "Components": [
				{"Id": 41, "Class": "WGoneComponent"},
				{"Id": 42, "Class": "WTestComponent", "Properties": {"Partner": 41}}]})");
		std::vector<std::string> Warnings;

		const std::vector<WEntity*> Entities = LoadValid(Document, *Scene.Get(), 0, Warnings);

		REQUIRE(Entities.size() == 1);
		const WTestComponent* const Component = Entities[0]->FindComponent<WTestComponent>();
		REQUIRE(Component != nullptr);
		CHECK(Component->Partner.Get() == nullptr);
		// The reference is found in the document, and nothing is looked for in the scene: what it is to is of a class
		// that the property cannot refer to, and the warning says that.
		const std::vector<std::string> Expected = {
			"component 2 of entity 1: the class WGoneComponent may be a class of the scripts, which are not loaded; "
			"its data is kept and will be saved again unchanged",
			"component 3 (WTestComponent) of entity 1: property \"Partner\": the reference is to a WMissingComponent, "
			"which is not a WTestComponent",
		};
		CHECK(Warnings == Expected);
	}

	TEST_CASE("A place in the world that cannot be read is done without, with a warning")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Scene;
		const FJsonValue Document = DocumentWithEntities(R"(
			{"Id": 1, "Parent": 9, "WorldTransform": {"Location": "far away"},
				"Properties": {"RelativeTransform": {"Location": [1.0, 2.0, 3.0]}}},
			{"Id": 2, "Parent": 9, "WorldTransform": [5.0, 6.0, 7.0]},
			{"Id": 3, "Parent": 9, "WorldTransform": {"Location": [5.0, 6.0, 7.0]},
				"Properties": {"RelativeTransform": {"Location": [1.0, 2.0, 3.0]}}},
			{"Id": 4, "Parent": 9, "Properties": {"RelativeTransform": {"Location": [1.0, 2.0, 3.0]}}})");
		std::vector<std::string> Warnings;

		const std::vector<WEntity*> Entities = LoadValid(Document, *Scene.Get(), 0, Warnings);

		REQUIRE(Entities.size() == 4);
		// Without a place in the world, an entity keeps its relative transform, as the place it is at.
		CHECK(Entities[0]->GetWorldTransform().Location == FVector(1.0, 2.0, 3.0));
		CHECK(Entities[1]->GetWorldTransform().Location == FVector(0.0));
		CHECK(Entities[2]->GetWorldTransform().Location == FVector(5.0, 6.0, 7.0));
		CHECK(Entities[3]->GetWorldTransform().Location == FVector(1.0, 2.0, 3.0));
		REQUIRE(Warnings.size() == 2);
		CHECK(Warnings[0].starts_with("entity 1 of the document: \"WorldTransform\": "));
		CHECK(Warnings[0].ends_with("; the value was ignored"));
		CHECK(Warnings[1] ==
			"entity 2 of the document: \"WorldTransform\": expected an object for FTransform but found an array; the "
			"value was ignored");
	}

	TEST_CASE("A place in the world is used only by an entity that is without the parent it names")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		const WEntity* const Table = Scene->CreateEntity("Table");
		// The first has no parent to be without, the second has its parent in the document, and the third finds
		// its parent in the scene.
		const FJsonValue Document = DocumentWithEntities(std::format(R"(
			{{"Id": 10, "WorldTransform": {{"Location": [5.0, 6.0, 7.0]}},
				"Properties": {{"RelativeTransform": {{"Location": [1.0, 2.0, 3.0]}}}}}},
			{{"Id": 11, "Parent": 10, "WorldTransform": {{"Location": [5.0, 6.0, 7.0]}},
				"Properties": {{"RelativeTransform": {{"Location": [1.0, 2.0, 3.0]}}}}}},
			{{"Id": 12, "Parent": {}, "WorldTransform": {{"Location": [5.0, 6.0, 7.0]}},
				"Properties": {{"RelativeTransform": {{"Location": [1.0, 2.0, 3.0]}}}}}})",
			Table->GetId()));

		const std::vector<WEntity*> Entities = LoadClean(Document, *Scene.Get(), Scene->GetNextId());

		REQUIRE(Entities.size() == 2);
		CHECK(Entities[0]->GetRelativeTransform().Location == FVector(1.0, 2.0, 3.0));
		REQUIRE(Entities[0]->GetChildren().size() == 1);
		CHECK(Entities[0]->GetChildren()[0]->GetRelativeTransform().Location == FVector(1.0, 2.0, 3.0));
		CHECK(Entities[1]->GetParent() == Table);
		CHECK(Entities[1]->GetRelativeTransform().Location == FVector(1.0, 2.0, 3.0));
	}

	TEST_CASE("Keys that a document of entities does not have are ignored with a warning, a scene's among them")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Scene;
		const FJsonValue Document = Parse(R"({"Format": "WhiteWolfEntities", "Version": 1, "NextId": 50,
			"Properties": {"Name": "Level"},
			"Entities": [{"Id": 1, "Parnet": 2, "Components": [{"Id": 2, "Class": "WTestComponent", "Props": {}}]}]})");
		Scene->SetName("Mine");
		std::vector<std::string> Warnings;

		const std::vector<WEntity*> Entities = LoadValid(Document, *Scene.Get(), 0, Warnings);

		CHECK(Entities.size() == 1);
		const std::vector<std::string> Expected = {
			"component 2 of entity 1 of the document has the unknown key \"Props\", which was ignored",
			"entity 1 of the document has the unknown key \"Parnet\", which was ignored",
			"the document has the unknown key \"NextId\", which was ignored",
			"the document has the unknown key \"Properties\", which was ignored",
		};
		CHECK(Warnings == Expected);
		// Neither the name nor the next identifier of the scene is the document's to set.
		CHECK(Scene->GetName() == "Mine");
		CHECK(Scene->GetNextId() == 3);
	}

	TEST_CASE("A warning says whose identifier it names an entity by: the document's, or else the copy's")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Scene;
		// In an empty scene the copies get the identifiers 1 and 2 in the order of the document, which has them as 2
		// and 1.
		const FJsonValue Document = DocumentWithEntities(R"(
			{"Id": 2, "Colour": "red", "Components": [{"Id": 3, "Class": "WTestComponent", "Props": {}}]},
			{"Id": 1, "Properties": {"Name": 7}})");
		std::vector<std::string> Warnings;

		const std::vector<WEntity*> Entities = LoadValid(Document, *Scene.Get(), 0, Warnings);

		REQUIRE(Entities.size() == 2);
		REQUIRE(Entities[0]->GetId() == 1);
		REQUIRE(Entities[1]->GetId() == 2);
		// The first two are about the text of the document, where an entity is found by the identifier that the
		// document has for it. The last is about the copy that is now without a name, which is the other entity.
		const std::vector<std::string> Expected = {
			"component 3 of entity 2 of the document has the unknown key \"Props\", which was ignored",
			"entity 2 of the document has the unknown key \"Colour\", which was ignored",
			"entity 2: property \"Name\": expected a string but found a number",
		};
		CHECK(Warnings == Expected);
	}

	TEST_CASE("A scene file has no places in the world: the key is unknown there")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		std::vector<std::string> Warnings;
		std::string Error;

		const WScene* const Scene = FSceneSerializer::LoadFromText(
			R"({"Format": "WhiteWolfScene", "Version": 1, "Entities": [
				{"Id": 1, "WorldTransform": {"Location": [5.0, 6.0, 7.0]}}]})",
			Error,
			&Warnings);

		REQUIRE(Scene != nullptr);
		const std::vector<std::string> Expected = {
			"entity 1 has the unknown key \"WorldTransform\", which was ignored"};
		CHECK(Warnings == Expected);
		CHECK(Scene->GetRootEntities()[0]->GetWorldTransform().Location == FVector(0.0));
	}

	TEST_CASE("A document without entities creates nothing")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		Scene->CreateEntity("Lamp");
		const std::string SceneBefore = FSceneSerializer::SaveToText(*Scene.Get());

		CHECK(LoadClean(Parse(R"({"Format": "WhiteWolfEntities", "Version": 1})"), *Scene.Get(), 0).empty());
		CHECK(LoadClean(DocumentWithEntities(""), *Scene.Get(), 0).empty());
		CHECK(LoadClean(FSceneSerializer::SaveEntitiesToJson(*Scene.Get(), {}), *Scene.Get(), 0).empty());

		CHECK(FSceneSerializer::SaveToText(*Scene.Get()) == SceneBefore);
	}

	TEST_CASE("What is not a document of entities is refused, and the scene left as it was")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		FillSampleScene(*Scene.Get());

		CHECK(LoadInvalidText("[]", *Scene.Get()) == "a document of entities must be a JSON object, not an array");
		const std::string NotEntities = "this is not a document of entities: \"Format\" must be \"WhiteWolfEntities\"";
		CHECK(LoadInvalid(FSceneSerializer::SaveToJson(*Scene.Get()), *Scene.Get()) == NotEntities);
		CHECK(LoadInvalidText(R"({"Version": 1, "Entities": []})", *Scene.Get()) == NotEntities);
		CHECK(LoadInvalidText(R"({"Format": 7, "Version": 1})", *Scene.Get()) == NotEntities);

		const std::string BadVersion = "\"Version\" must be a positive whole number";
		CHECK(LoadInvalidText(R"({"Format": "WhiteWolfEntities"})", *Scene.Get()) == BadVersion);
		CHECK(LoadInvalidText(R"({"Format": "WhiteWolfEntities", "Version": 0})", *Scene.Get()) == BadVersion);
		CHECK(LoadInvalidText(R"({"Format": "WhiteWolfEntities", "Version": "1"})", *Scene.Get()) == BadVersion);
		CHECK(LoadInvalidText(R"({"Format": "WhiteWolfEntities", "Version": 3})", *Scene.Get()) ==
			"the entities were written in format version 3, but this build reads only up to version 2");

		CHECK(LoadInvalidText(R"({"Format": "WhiteWolfEntities", "Version": 1, "Entities": {}})", *Scene.Get()) ==
			"\"Entities\" must be an array, not an object");
	}

	TEST_CASE("A document whose entities or components are malformed is refused, and the scene left as it was")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		FillSampleScene(*Scene.Get());
		const auto Refuse = [&Scene](std::string_view Entities)
		{
			return LoadInvalid(DocumentWithEntities(Entities), *Scene.Get());
		};

		CHECK(Refuse("7") == "element 0 of \"Entities\" must be an object, not a number");
		CHECK(
			Refuse(R"({"Id": 1}, {})") == "element 1 of \"Entities\" needs an \"Id\" that is a positive whole number");
		CHECK(Refuse(R"({"Id": 0})") == "element 0 of \"Entities\" needs an \"Id\" that is a positive whole number");
		CHECK(Refuse(R"({"Id": 1}, {"Id": 1})") == "the identifier 1 is used by more than one entity or component");
		CHECK(Refuse(R"({"Id": 1, "Components": [{"Id": 2, "Class": "WTestComponent"}]}, {"Id": 2})") ==
			"the identifier 2 is used by more than one entity or component");
		CHECK(Refuse(R"({"Id": 1, "Parent": "Root"})") ==
			"\"Parent\" of entity 1 must be the identifier of an entity or null, not a string");
		CHECK(Refuse(R"({"Id": 1, "Properties": "Name"})") ==
			"\"Properties\" of entity 1 must be an object, not a string");
		CHECK(Refuse(R"({"Id": 1, "Components": {}})") == "\"Components\" of entity 1 must be an array, not an object");
		CHECK(Refuse(R"({"Id": 1, "Components": ["WTestComponent"]})") ==
			"every element of \"Components\" of entity 1 must be an object, not a string");
		CHECK(Refuse(R"({"Id": 1, "Components": [{"Class": "WTestComponent"}]})") ==
			"a component of entity 1 needs an \"Id\" that is a positive whole number");
		CHECK(Refuse(R"({"Id": 1, "Components": [{"Id": 2}]})") ==
			"component 2 of entity 1 needs a \"Class\" that is the name of a component class");
		CHECK(Refuse(R"({"Id": 1, "Components": [{"Id": 2, "Class": "WTestComponent", "Properties": 3}]})") ==
			"\"Properties\" of component 2 of entity 1 must be an object, not a number");
	}

	TEST_CASE("A document in which an entity is its own ancestor is refused, and the scene left as it was")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Scene;
		FillSampleScene(*Scene.Get());
		const auto Refuse = [&Scene](std::string_view Entities)
		{
			return LoadInvalid(DocumentWithEntities(Entities), *Scene.Get());
		};

		CHECK(Refuse(R"({"Id": 1, "Parent": 1})") ==
			"entity 1 cannot have the parent 1: an entity cannot be its own ancestor");
		// The entity that is refused is the first, in the order of the document, whose parent closes the circle.
		CHECK(Refuse(R"({"Id": 1, "Parent": 2}, {"Id": 2, "Parent": 1})") ==
			"entity 2 cannot have the parent 1: an entity cannot be its own ancestor");
		CHECK(Refuse(R"({"Id": 1, "Parent": 2}, {"Id": 2, "Parent": 3}, {"Id": 3, "Parent": 1}, {"Id": 4})") ==
			"entity 3 cannot have the parent 1: an entity cannot be its own ancestor");
		CHECK(Refuse(R"({"Id": 5}, {"Id": 3, "Parent": 1}, {"Id": 1, "Parent": 2}, {"Id": 2, "Parent": 3})") ==
			"entity 2 cannot have the parent 3: an entity cannot be its own ancestor");
		// Nothing was tried and taken back: the scene's own check of a parent was not come to.
		CHECK(ListProblems(Capture).empty());
	}

	TEST_CASE("A scene that has been destroyed takes no entities")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		Scene->CreateEntity("Lamp");
		const FJsonValue Document = FSceneSerializer::SaveEntitiesToJson(*Scene.Get(), {1});
		WScene* const Destroyed = NewObject<WScene>();
		Destroyed->Destroy();
		std::vector<WEntity*> Entities;
		std::string Error;

		CHECK_FALSE(FSceneSerializer::LoadEntitiesFromJson(Document, *Destroyed, 0, Entities, Error));

		CHECK(Error == "the scene to put the entities into has been destroyed");
		CHECK(Entities.empty());
	}

	TEST_CASE("Entities are carried from one scene into another")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Source;
		const FSampleEntities Sample = FillSampleScene(*Source.Get());
		const FJsonValue Document = Write(*Source.Get(), {Sample.Arm});
		const FScopedTestScene Target;
		// The other scene has entities under the identifiers that the document names, which are not what it means.
		WEntity* const First = Target->CreateEntity("First");
		Target->CreateEntity("Second");
		Target->CreateEntity("Third", First);
		Target->CreateEntity("Fourth");
		std::vector<std::string> Warnings;

		const std::vector<WEntity*> Entities = LoadValid(Document, *Target.Get(), 0, Warnings);

		REQUIRE(Entities.size() == 1);
		const WEntity* const ArmCopy = Entities[0];
		CHECK(ArmCopy->GetScene() == Target.Get());
		CHECK(ArmCopy->GetName() == "Arm");
		CHECK(ArmCopy->GetParent() == nullptr);
		CHECK(ArmCopy->GetWorldTransform().Location == FVector(12.0, 4.0, 2.0));
		const WTestComponent* const Component = ArmCopy->FindComponent<WTestComponent>();
		REQUIRE(Component != nullptr);
		CHECK(Component->Label == "Grip");
		CHECK(Component->TargetEntity == nullptr);
		CHECK(Component->Partner.Get() == nullptr);
		CHECK(Warnings.size() == 2);
		// The scene they came from is as it was.
		CHECK(Source->GetAllEntities().size() == 3);
	}
}

TEST_SUITE("FSceneSerializer entities and the world origin")
{
	TEST_CASE("A document of entities says which sector of the world its scene is measured from")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		const FSampleEntities Sample = FillSampleScene(*Scene.Get());
		REQUIRE(Scene->SetWorldOrigin(FWorldSector{3, -2, 1}));

		const FJsonValue Document = Write(*Scene.Get(), {Sample.Player});

		CHECK(Document.FindMember("Version")->GetInteger() == 2);
		REQUIRE(Document.FindMember("WorldOrigin") != nullptr);
		CHECK(*Document.FindMember("WorldOrigin") == Parse("[3, -2, 1]"));
	}

	TEST_CASE("Entities put into a scene measured from another sector are where they were in the world")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Source;
		REQUIRE(Source->SetWorldOrigin(FWorldSector{2, 0, -1}));
		const FSampleEntities Sample = FillSampleScene(*Source.Get());
		const FJsonValue PlayerDocument = Write(*Source.Get(), {Sample.Player});
		const FJsonValue ArmDocument = Write(*Source.Get(), {Sample.Arm});
		const FScopedTestScene Target;
		REQUIRE(Target->SetWorldOrigin(FWorldSector{-1, 3, 0}));
		// From the sector [2, 0, -1] to [-1, 3, 0]: 3 sectors along X, -3 along Y and -1 along Z.
		const FVector Shift(3072.0, -3072.0, -1024.0);
		std::vector<FVector> LocationsWhenAttached;
		FTestComponentStats::Get().OnAttached = [&LocationsWhenAttached](WTestComponent& Component)
		{
			LocationsWhenAttached.push_back(Component.GetOwner()->GetWorldLocation());
		};

		// A root copied as a root has its place only in its relative transform, and its child is relative to it.
		std::vector<std::string> Warnings;
		const FSampleCopies Copies = FindSampleCopies(LoadValid(PlayerDocument, *Target.Get(), 0, Warnings));
		CHECK(Copies.Player->GetRelativeTransform().Location == FVector(10.0, 0.0, -4.0) + Shift);
		CHECK(Copies.Arm->GetRelativeTransform().Location == FVector(1.0, 2.0, 3.0));
		CHECK(Copies.Arm->GetWorldLocation() == FVector(12.0, 4.0, 2.0) + Shift);

		// A child copied without its parent, which it does not find, is put where it was in the world.
		const std::vector<WEntity*> Arms = LoadValid(ArmDocument, *Target.Get(), 0, Warnings);
		REQUIRE(Arms.size() == 1);
		CHECK(Arms[0]->GetParent() == nullptr);
		CHECK(Arms[0]->GetWorldLocation() == FVector(12.0, 4.0, 2.0) + Shift);
		CHECK(Arms[0]->GetWorldTransform().Scale == FVector3f(2.0f));

		// The components hear that they are attached once their entities are there.
		const std::vector<FVector> Expected = {
			FVector(10.0, 0.0, -4.0) + Shift, FVector(12.0, 4.0, 2.0) + Shift, FVector(12.0, 4.0, 2.0) + Shift};
		CHECK(LocationsWhenAttached == Expected);
	}

	TEST_CASE("Entities copied before their scene's origin moved are put where they were, also under their parent")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Scene;
		const FSampleEntities Sample = FillSampleScene(*Scene.Get());
		const FJsonValue PlayerDocument = Write(*Scene.Get(), {Sample.Player});
		const FJsonValue ArmDocument = Write(*Scene.Get(), {Sample.Arm});
		REQUIRE(Scene->SetWorldOrigin(FWorldSector{0, 0, 5}));
		REQUIRE(Sample.Player->GetWorldLocation() == FVector(10.0, 0.0, -5124.0));
		std::vector<std::string> Warnings;

		const FSampleCopies Copies = FindSampleCopies(LoadValid(PlayerDocument, *Scene.Get(), 0, Warnings));
		CHECK(Copies.Player->GetWorldLocation() == Sample.Player->GetWorldLocation());
		CHECK(Copies.Arm->GetWorldLocation() == Sample.Arm->GetWorldLocation());

		// Without its parent, at the root.
		const std::vector<WEntity*> Alone = LoadValid(ArmDocument, *Scene.Get(), 0, Warnings);
		REQUIRE(Alone.size() == 1);
		CHECK(Alone[0]->GetParent() == nullptr);
		CHECK(Alone[0]->GetWorldLocation() == Sample.Arm->GetWorldLocation());

		// Under the parent that a shared identifier finds, which has moved with the origin.
		const std::vector<WEntity*> Under = LoadValid(ArmDocument, *Scene.Get(), Scene->GetNextId(), Warnings);
		REQUIRE(Under.size() == 1);
		CHECK(Under[0]->GetParent() == Sample.Player);
		CHECK(Under[0]->GetRelativeTransform().Location == FVector(1.0, 2.0, 3.0));
		CHECK(Under[0]->GetWorldLocation() == Sample.Arm->GetWorldLocation());
	}

	TEST_CASE("A document that does not say its sector is in the places of the scene that it is loaded into")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Scene;
		// Not the sector at the origin, from which a document without a sector would otherwise be a sector away.
		REQUIRE(Scene->SetWorldOrigin(FWorldSector{1, 0, 0}));
		const std::string Entities = R"([
			{"Id": 1, "Properties": {"RelativeTransform": {"Location": [5.0, 6.0, 7.0]}}},
			{"Id": 2, "Parent": 9, "WorldTransform": {"Location": [5.0, 6.0, 7.0]}}])";
		const FVector Expected(5.0, 6.0, 7.0);

		SUBCASE("Version 2 without a world origin")
		{
			const std::vector<WEntity*> Copies =
				LoadClean(Parse(R"({"Format": "WhiteWolfEntities", "Version": 2, "Entities": )" + Entities + "}"),
					*Scene.Get(),
					0);
			REQUIRE(Copies.size() == 2);
			CHECK(Copies[0]->GetWorldLocation() == Expected);
			CHECK(Copies[1]->GetWorldLocation() == Expected);
		}
		SUBCASE("Version 1, whose world origin is a key that it does not know")
		{
			// Another sector than the scene's, from which the places would be a sector away if the key were read.
			std::vector<std::string> Warnings;
			const std::vector<WEntity*> Copies = LoadValid(
				Parse(R"({"Format": "WhiteWolfEntities", "Version": 1, "WorldOrigin": [0, 0, 0], "Entities": )" +
					Entities + "}"),
				*Scene.Get(),
				0,
				Warnings);
			REQUIRE(Copies.size() == 2);
			CHECK(Copies[0]->GetWorldLocation() == Expected);
			CHECK(Copies[1]->GetWorldLocation() == Expected);
			const std::vector<std::string> ExpectedWarnings = {
				"the document has the unknown key \"WorldOrigin\", which was ignored"};
			CHECK(Warnings == ExpectedWarnings);
		}
	}

	TEST_CASE("Where a document and the scene are measured from the same sector, its places are taken as written")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		REQUIRE(Scene->SetWorldOrigin(FWorldSector{4, -4, 4}));
		// A zero below zero would become one above it if anything were added to it, even nothing.
		const FJsonValue Document = Parse(R"({"Format": "WhiteWolfEntities", "Version": 2, "WorldOrigin": [4, -4, 4],
			"Entities": [
				{"Id": 1, "Properties": {"RelativeTransform": {"Location": [-0.0, 1.5, -0.0]}}},
				{"Id": 2, "Parent": 9, "WorldTransform": {"Location": [-0.0, 2.5, -0.0]}}]})");

		const std::vector<WEntity*> Copies = LoadClean(Document, *Scene.Get(), 0);

		REQUIRE(Copies.size() == 2);
		for (const WEntity* const Copy : Copies)
		{
			const FVector Location = Copy->GetRelativeTransform().Location;
			CHECK(std::signbit(Location.x));
			CHECK(std::signbit(Location.z));
		}
		CHECK(Copies[0]->GetRelativeTransform().Location.y == 1.5);
		CHECK(Copies[1]->GetRelativeTransform().Location.y == 2.5);
	}

	TEST_CASE("A document whose world origin cannot be read is refused, and the scene left as it was")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		FillSampleScene(*Scene.Get());
		const auto Refuse = [&Scene](std::string_view Origin)
		{
			return LoadInvalidText(std::format(R"({{"Format": "WhiteWolfEntities", "Version": 2, "WorldOrigin": {},
				"Entities": [{{"Id": 1}}]}})",
									   Origin),
				*Scene.Get());
		};

		const std::string Prefix = "\"WorldOrigin\" of the document cannot be read: ";
		CHECK(Refuse("null") == Prefix + "expected an array of 3 integers for FWorldSector");
		CHECK(Refuse("[1, 2]") == Prefix + "expected an array of 3 integers for FWorldSector");
		CHECK(Refuse("[1, 2, 3, 4]") == Prefix + "expected an array of 3 integers for FWorldSector");
		CHECK(Refuse("[1.5, 0, 0]") ==
			Prefix +
				"component 0 of FWorldSector: expected an integer in the range of int64, written without a fraction or "
				"an exponent, but found 1.5");
		CHECK(
			Refuse(R"([0, "1", 0])") == Prefix + "component 1 of FWorldSector: expected an integer but found a string");
		CHECK(Refuse("[0, 0, 9223372036854775808]") ==
			Prefix + "component 2 of FWorldSector: 9223372036854775808 is out of range for int64");
	}

	TEST_CASE("A document as far from the scene's sector as a shift reaches is taken, and one further is refused whole")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		FillSampleScene(*Scene.Get());
		const int64 Max = FWorldSector::MaxShiftSectors;
		const auto Make = [](int64 X, int64 Y, int64 Z)
		{
			return Parse(std::format(R"({{"Format": "WhiteWolfEntities", "Version": 2, "WorldOrigin": [{}, {}, {}],
				"Entities": [{{"Id": 1, "Properties": {{"RelativeTransform": {{"Location": [2.0, 4.0, 8.0]}}}}}}]}})",
				X,
				Y,
				Z));
		};

		// 2^53 metres, the furthest shift, and every place on whole metres beyond it is still exact.
		const double Furthest = 9007199254740992.0;
		const std::vector<WEntity*> Far = LoadClean(Make(Max, -Max, 0), *Scene.Get(), 0);
		REQUIRE(Far.size() == 1);
		CHECK(Far[0]->GetWorldLocation() == FVector(2.0 + Furthest, 4.0 - Furthest, 8.0));

		const auto Sentence = [Max](int64 X, int64 Y, int64 Z, int64 SceneX)
		{
			return std::format("the entities were written measured from the sector [{}, {}, {}], and the scene is "
							   "measured from [{}, 0, 0]: the two are more than {} sectors apart along an axis",
				X,
				Y,
				Z,
				SceneX,
				Max);
		};
		CHECK(LoadInvalid(Make(Max + 1, 0, 0), *Scene.Get()) == Sentence(Max + 1, 0, 0, 0));
		CHECK(LoadInvalid(Make(0, -Max - 1, 0), *Scene.Get()) == Sentence(0, -Max - 1, 0, 0));
		CHECK(LoadInvalid(Make(0, 0, Max + 1), *Scene.Get()) == Sentence(0, 0, Max + 1, 0));

		// A difference that no 64-bit integer holds is refused as well, and is never made.
		const int64 Lowest = std::numeric_limits<int64>::min();
		REQUIRE(Scene->SetWorldOrigin(FWorldSector{1, 0, 0}));
		CHECK(LoadInvalid(Make(Lowest, 0, 0), *Scene.Get()) == Sentence(Lowest, 0, 0, 1));
	}
}
