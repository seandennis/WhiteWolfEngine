#include "Scene/Prefab.h"

#include "Assets/AssetManager.h"
#include "Assets/AssetPackage.h"
#include "Assets/TestAssets.h"
#include "Audio/AudioSourceComponent.h"
#include "Audio/Sound.h"
#include "Json/JsonReader.h"
#include "Json/JsonValue.h"
#include "Json/JsonWriter.h"
#include "Logging/LogMessage.h"
#include "Logging/LogVerbosity.h"
#include "Math/Quat.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Math/WorldSector.h"
#include "Object/ObjectGlobals.h"
#include "Object/ObjectPtr.h"
#include "Reflection/PropertyValueTraits.h"
#include "Rendering/Material.h"
#include "Rendering/StaticMesh.h"
#include "Rendering/StaticMeshComponent.h"
#include "Scene/Entity.h"
#include "Scene/MissingComponent.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "Scene/TestPrefabs.h"
#include "Scene/TestSceneObjects.h"
#include "TestSupport/ScopedLogCapture.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <limits>
#include <ostream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace
{
	FJsonValue Parse(std::string_view Text)
	{
		FJsonValue Json;
		std::string Error;
		const bool bParsed = FJsonReader::Parse(Text, Json, Error);
		INFO("Error: ", Error);
		REQUIRE(bParsed);
		return Json;
	}

	/** Returns a prefab of entity records, of the current version. */
	FJsonValue PrefabWithEntities(std::string_view Entities)
	{
		return Parse(
			std::string(R"({"Format": "WhiteWolfPrefab", "Version": 2, "Entities": [)") + std::string(Entities) + "]}");
	}

	/** Writes the tree of an entity as a prefab, which the test expects to be written. */
	FJsonValue WritePrefab(const WEntity& Root, std::vector<std::string>& OutWarnings)
	{
		FJsonValue Json;
		std::string Error;
		const bool bWritten = FSceneSerializer::SavePrefabToJson(Root, Json, Error, &OutWarnings);
		INFO("Error: ", Error);
		REQUIRE(bWritten);
		CHECK(Error.empty());
		return Json;
	}

	/** Returns a turn by an angle in degrees about an axis of unit length. */
	FQuat MakeTurn(float Degrees, const FVector3f& Axis)
	{
		const float HalfAngle = Degrees * 3.14159265358979f / 360.0f;
		const float Sine = std::sin(HalfAngle);
		return FQuat(std::cos(HalfAngle), Axis.x * Sine, Axis.y * Sine, Axis.z * Sine);
	}

	/** Returns a prefab of the tree of an entity, as SavePrefabToJson writes it, which the test expects to be taken. */
	WPrefab* MakePrefab(const WEntity& Root)
	{
		std::vector<std::string> Warnings;
		const FJsonValue Json = WritePrefab(Root, Warnings);
		WPrefab* const Made = NewObject<WPrefab>();
		std::string Error;
		const bool bTaken = Made->SetDocument(Json, Error);
		INFO("Error: ", Error);
		REQUIRE(bTaken);
		return Made;
	}

	/** Returns the relative transform of a prefab's root as the prefab's document has it, read as a spawn reads it. */
	FTransform ReadSavedRoot(const WPrefab& Prefab)
	{
		const FJsonValue& Root = Prefab.GetDocument().FindMember("Entities")->GetElements()[0];
		FTransform Saved;
		std::string Error;
		const bool bRead = TPropertyValueTraits<FTransform>::FromJson(
			*Root.FindMember("Properties")->FindMember("RelativeTransform"), Saved, Error);
		INFO("Error: ", Error);
		REQUIRE(bRead);
		return Saved;
	}

	/** Returns the asset paths of what a prefab holds, in its order. */
	std::vector<std::string> ListDependencyPaths(const WPrefab& Prefab)
	{
		std::vector<std::string> Paths;
		for (const TObjectPtr<WAsset>& Asset : Prefab.GetDependencies())
		{
			Paths.push_back(Asset != nullptr ? Asset->GetAssetPath() : std::string("null"));
		}
		return Paths;
	}

	/** Returns the record of the component at a place of the components of the record of an entity. */
	const FJsonValue& GetComponentRecord(const FJsonValue& EntityRecord, std::size_t Index)
	{
		return EntityRecord.FindMember("Components")->GetElements()[Index];
	}

	/** Returns the text of a scene in which one entity, 1, has a child, 2, with a component whose class is not found.
	 */
	constexpr std::string_view SceneWithMissingComponent = R"({
		"Format": "WhiteWolfScene",
		"Version": 2,
		"NextId": 4,
		"WorldOrigin": [0, 0, 0],
		"Properties": { "Name": "Level" },
		"Entities": [
			{ "Id": 1, "Properties": { "Name": "Crate" }, "Components": [] },
			{
				"Id": 2,
				"Parent": 1,
				"Properties": { "Name": "Lid" },
				"Components": [ { "Id": 3, "Class": "WNoSuchComponent", "Properties": { "Hinge": 1 } } ]
			}
		]
	})";
}

TEST_SUITE("FSceneSerializer")
{
	TEST_CASE("SavePrefabToJson writes the root at location zero, turned and scaled as in the world, and numbers the "
			  "tree from 1 in the order of the document")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Scene;
		// Entities made first, so that the scene's identifiers are not the numbers of the prefab.
		Scene->CreateEntity("Before");
		WEntity* const Base = Scene->CreateEntity("Base");
		FTransform BaseTransform;
		BaseTransform.Location = FVector(10.0, -3.0, 4.0);
		BaseTransform.Rotation = MakeTurn(30.0f, FVector3f(1.0f, 0.0f, 0.0f));
		Base->SetRelativeTransform(BaseTransform);
		WEntity* const Crate = Scene->CreateEntity("Crate", Base);
		FTransform CrateTransform;
		CrateTransform.Location = FVector(5.0, 1.0, -2.0);
		CrateTransform.Rotation = MakeTurn(90.0f, FVector3f(0.0f, 1.0f, 0.0f));
		CrateTransform.Scale = FVector3f(2.0f);
		Crate->SetRelativeTransform(CrateTransform);
		WEntity* const Lid = Scene->CreateEntity("Lid", Crate);
		FTransform LidTransform;
		LidTransform.Location = FVector(0.0, 0.5, 0.0);
		Lid->SetRelativeTransform(LidTransform);
		WEntity* const Hinge = Scene->CreateEntity("Hinge", Crate);
		WTestComponent* const Component = Crate->AddComponent<WTestComponent>();
		Component->TargetEntity = Lid;
		Component->Waypoints = {Hinge, Crate};
		REQUIRE(Crate->GetId() != 1);

		std::vector<std::string> Warnings;
		const FJsonValue Prefab = WritePrefab(*Crate, Warnings);

		CHECK(*Prefab.FindMember("Format") == FJsonValue("WhiteWolfPrefab"));
		CHECK(*Prefab.FindMember("Version") == FJsonValue(FSceneSerializer::FormatVersion));
		CHECK(Prefab.FindMember("WorldOrigin") == nullptr);
		const FJsonValue::FArray& Entities = Prefab.FindMember("Entities")->GetElements();
		REQUIRE(Entities.size() == 3);

		const FJsonValue& Root = Entities[0];
		CHECK(*Root.FindMember("Id") == FJsonValue(int64{1}));
		CHECK(Root.FindMember("Parent") == nullptr);
		FTransform RootTransform = Crate->GetWorldTransform();
		RootTransform.Location = FVector(0.0);
		CHECK(*Root.FindMember("Properties")->FindMember("RelativeTransform") ==
			TPropertyValueTraits<FTransform>::ToJson(RootTransform));
		CHECK(*Root.FindMember("Properties")->FindMember("Name") == FJsonValue("Crate"));
		const FJsonValue& ComponentRecord = GetComponentRecord(Root, 0);
		CHECK(*ComponentRecord.FindMember("Id") == FJsonValue(int64{2}));
		const FJsonValue* const Properties = ComponentRecord.FindMember("Properties");
		CHECK(*Properties->FindMember("TargetEntity") == FJsonValue(int64{3}));
		CHECK(FJsonWriter::Write(*Properties->FindMember("Waypoints"), EJsonFormat::Compact) == "[4,1]");

		CHECK(*Entities[1].FindMember("Id") == FJsonValue(int64{3}));
		CHECK(*Entities[1].FindMember("Parent") == FJsonValue(int64{1}));
		CHECK(*Entities[1].FindMember("Properties")->FindMember("Name") == FJsonValue("Lid"));
		CHECK(*Entities[1].FindMember("Properties")->FindMember("RelativeTransform") ==
			TPropertyValueTraits<FTransform>::ToJson(LidTransform));
		CHECK(*Entities[2].FindMember("Id") == FJsonValue(int64{4}));
		CHECK(*Entities[2].FindMember("Parent") == FJsonValue(int64{1}));
		CHECK(*Entities[2].FindMember("Properties")->FindMember("Name") == FJsonValue("Hinge"));
		for (const FJsonValue& Record : Entities)
		{
			CHECK(Record.FindMember("WorldTransform") == nullptr);
		}
		CHECK(Warnings.empty());
		CHECK(CountLoggedProblems(Capture) == 0);
	}

	TEST_CASE("SavePrefabToJson writes a reference out of the tree as null with a warning each, and the same tree "
			  "written from two scenes is the same text")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Scene;
		Scene->SetName("Level");
		WEntity* const Enemy = Scene->CreateEntity("Enemy");
		WTestComponent* const EnemyComponent = Enemy->AddComponent<WTestComponent>();
		WEntity* const Crate = Scene->CreateEntity("Crate");
		WTestComponent* const Component = Crate->AddComponent<WTestComponent>();
		Component->TargetEntity = Enemy;
		Component->Partner = EnemyComponent;
		Component->Label = "Box";

		std::vector<std::string> Warnings;
		const FJsonValue Prefab = WritePrefab(*Crate, Warnings);

		const FJsonValue* const Properties =
			GetComponentRecord(Prefab.FindMember("Entities")->GetElements()[0], 0).FindMember("Properties");
		CHECK(Properties->FindMember("TargetEntity")->IsNull());
		CHECK(Properties->FindMember("Partner")->IsNull());
		REQUIRE(Warnings.size() == 2);
		CHECK(Warnings[0] ==
			"Writing a prefab of scene 'Level': property TargetEntity of component 4 (WTestComponent) of entity 3 "
			"'Crate' refers to entity 1 'Enemy', which is not part of the prefab; the reference is written as null");
		CHECK(Warnings[1] ==
			"Writing a prefab of scene 'Level': property Partner of component 4 (WTestComponent) of entity 3 'Crate' "
			"refers to component 2 (WTestComponent), which is not part of the prefab; the reference is written as "
			"null");
		CHECK(CountLoggedProblems(Capture) == 2);

		// The same tree in a scene whose identifiers are others, which refers out of the tree to nothing.
		const FScopedTestScene OtherScene;
		OtherScene->SetName("Other");
		for (int32 Index = 0; Index < 5; ++Index)
		{
			OtherScene->CreateEntity("Filler");
		}
		WEntity* const OtherCrate = OtherScene->CreateEntity("Crate");
		OtherCrate->AddComponent<WTestComponent>()->Label = "Box";
		REQUIRE(OtherCrate->GetId() != Crate->GetId());

		std::vector<std::string> OtherWarnings;
		const FJsonValue OtherPrefab = WritePrefab(*OtherCrate, OtherWarnings);

		CHECK(OtherWarnings.empty());
		CHECK(FJsonWriter::Write(OtherPrefab, EJsonFormat::Pretty) == FJsonWriter::Write(Prefab, EJsonFormat::Pretty));
	}

	TEST_CASE("SavePrefabToJson writes a list that refers into the tree and out of it at its length and in its order, "
			  "with null for what is outside")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Scene;
		Scene->SetName("Level");
		WEntity* const Enemy = Scene->CreateEntity("Enemy");
		WEntity* const Crate = Scene->CreateEntity("Crate");
		WTestComponent* const Component = Crate->AddComponent<WTestComponent>();
		WEntity* const Lid = Scene->CreateEntity("Lid", Crate);
		Component->Waypoints = {Enemy, Lid};

		std::vector<std::string> Warnings;
		const FJsonValue Prefab = WritePrefab(*Crate, Warnings);

		const FJsonValue* const Properties =
			GetComponentRecord(Prefab.FindMember("Entities")->GetElements()[0], 0).FindMember("Properties");
		CHECK(FJsonWriter::Write(*Properties->FindMember("Waypoints"), EJsonFormat::Compact) == "[null,3]");
		REQUIRE(Warnings.size() == 1);
		CHECK(Warnings[0] ==
			"Writing a prefab of scene 'Level': property Waypoints of component 3 (WTestComponent) of entity 2 'Crate' "
			"refers to entity 1 'Enemy', which is not part of the prefab; the reference is written as null");
		CHECK(CountLoggedProblems(Capture) == 1);
	}

	TEST_CASE("SavePrefabToJson writes a reference to an asset as its path, and one to an asset made in code as null "
			  "with the warning of the scene's writer")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedContentDirectory Content;
		Content.WriteSquare("Models/Crate.gltf");
		Content.WriteMaterial("Materials/Red.wwmaterial");
		const FScopedTestScene Scene;
		Scene->SetName("Level");
		std::string Error;
		WEntity* const Crate = Scene->CreateEntity("Crate");
		WStaticMeshComponent* const Mesh = Crate->AddComponent<WStaticMeshComponent>();
		Mesh->Mesh = FAssetManager::Load<WStaticMesh>("Models/Crate.gltf#Meshes/0/Primitives/0", Error);
		Mesh->Material = FAssetManager::Load<WMaterial>("Materials/Red.wwmaterial", Error);
		REQUIRE(Mesh->Mesh != nullptr);
		REQUIRE(Mesh->Material != nullptr);
		WEntity* const Lid = Scene->CreateEntity("Lid", Crate);
		WStaticMeshComponent* const Made = Lid->AddComponent<WStaticMeshComponent>();
		Made->Mesh = NewObject<WStaticMesh>();

		std::vector<std::string> Warnings;
		const FJsonValue Prefab = WritePrefab(*Crate, Warnings);

		const FJsonValue::FArray& Entities = Prefab.FindMember("Entities")->GetElements();
		const FJsonValue* const CrateProperties = GetComponentRecord(Entities[0], 0).FindMember("Properties");
		CHECK(*CrateProperties->FindMember("Mesh") == FJsonValue("Models/Crate.gltf#Meshes/0/Primitives/0"));
		CHECK(*CrateProperties->FindMember("Material") == FJsonValue("Materials/Red.wwmaterial"));
		CHECK(GetComponentRecord(Entities[1], 0).FindMember("Properties")->FindMember("Mesh")->IsNull());
		REQUIRE(Warnings.size() == 1);
		CHECK(Warnings[0] ==
			"Writing a prefab of scene 'Level': property Mesh of component 4 (WStaticMeshComponent) of entity 3 'Lid' "
			"refers to a WStaticMesh that is not part of the prefab and has no asset path; the reference is written as "
			"null");
		CHECK(CountLoggedProblems(Capture) == 1);
	}

	TEST_CASE("SavePrefabToJson refuses a tree with a component whose class is not available, and a root that has "
			  "been destroyed")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		std::string Error;
		WScene* const Loaded = FSceneSerializer::LoadFromText(SceneWithMissingComponent, Error);
		INFO("Error: ", Error);
		REQUIRE(Loaded != nullptr);
		Loaded->AddToRoot();
		const int32 ProblemsBefore = CountLoggedProblems(Capture);
		const FJsonValue Before("before");
		FJsonValue Json = Before;
		std::vector<std::string> Warnings;

		CHECK_FALSE(FSceneSerializer::SavePrefabToJson(*Loaded->FindEntityById(1), Json, Error, &Warnings));

		CHECK(Error ==
			"entity 2 'Lid' has a component of the class WNoSuchComponent, which is not available, and a prefab cannot "
			"hold it: its data may name objects by identifiers that the prefab does not keep");
		CHECK(Json == Before);
		CHECK(Warnings.empty());
		CHECK(CountLoggedProblems(Capture) == ProblemsBefore);

		WEntity* const Lid = Loaded->FindEntityById(2);
		Loaded->FindEntityById(1)->Destroy();
		CHECK_FALSE(FSceneSerializer::SavePrefabToJson(*Lid, Json, Error, &Warnings));
		CHECK(Error == "the entity to write as a prefab has been destroyed");
		CHECK(Json == Before);
		CHECK(CountLoggedProblems(Capture) == ProblemsBefore);
		Loaded->RemoveFromRoot();
		Loaded->Destroy();
	}
}

TEST_SUITE("WPrefab")
{
	TEST_CASE("A prefab takes the document that SavePrefabToJson wrote, without a warning, and gives it back")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Scene;
		WEntity* const Crate = Scene->CreateEntity("Crate");
		Scene->CreateEntity("Lid", Crate)->AddComponent<WTestComponent>()->TargetEntity = Crate;
		std::vector<std::string> Warnings;
		const FJsonValue Document = WritePrefab(*Crate, Warnings);
		WPrefab* const Prefab = NewObject<WPrefab>();
		CHECK_FALSE(Prefab->HasDocument());
		std::string Error;

		const bool bTaken = Prefab->SetDocument(Document, Error, &Warnings);

		INFO("Error: ", Error);
		CHECK(bTaken);
		CHECK(Prefab->HasDocument());
		CHECK(Prefab->GetDocument() == Document);
		CHECK(Prefab->GetDependencies().empty());
		CHECK(Warnings.empty());
		CHECK(CountLoggedProblems(Capture) == 0);
	}

	TEST_CASE("A prefab refuses a document that is not a prefab's, each with its sentence, and keeps the one it had")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		WPrefab* const Prefab = NewObject<WPrefab>();
		const FJsonValue Kept = PrefabWithEntities(R"({"Id": 1, "Properties": {"Name": "Kept"}})");
		std::string Error;
		REQUIRE(Prefab->SetDocument(Kept, Error));

		struct FRefusal
		{
			std::string_view Text;
			std::string_view Error;
		};
		const std::vector<FRefusal> Refusals{
			{"[]", "a prefab must be a JSON object, not an array"},
			{R"({"Format": "WhiteWolfEntities", "Version": 2, "Entities": [{"Id": 1}]})",
				"this is not a prefab: \"Format\" must be \"WhiteWolfPrefab\""},
			{R"({"Format": "WhiteWolfPrefab", "Version": 0, "Entities": [{"Id": 1}]})",
				"\"Version\" must be a positive whole number"},
			{R"({"Format": "WhiteWolfPrefab", "Version": 1, "Entities": [{"Id": 1}]})",
				"the prefab says that it is in format version 1, but prefabs were first written in version 2, and none "
				"is older"},
			{R"({"Format": "WhiteWolfPrefab", "Version": 3, "Entities": [{"Id": 1}]})",
				"the prefab was written in format version 3, but this build reads only up to version 2"},
			{R"({"Format": "WhiteWolfPrefab", "Version": 2})",
				"the prefab has no entities: it needs one without a \"Parent\", its root"},
			{R"({"Format": "WhiteWolfPrefab", "Version": 2, "Entities": []})",
				"the prefab has no entities: it needs one without a \"Parent\", its root"},
			{R"({"Format": "WhiteWolfPrefab", "Version": 2, "Entities": [{"Id": 1}, {"Id": 2}]})",
				"the prefab has more than one entity without a \"Parent\", 1 and 2: it has one root, which everything "
				"else is below"},
			{R"({"Format": "WhiteWolfPrefab", "Version": 2, "Entities": [{"Id": 1}, {"Id": 2, "Parent": 9}]})",
				"entity 2 has the parent 9, which is not an entity of this prefab"},
			{R"({"Format": "WhiteWolfPrefab", "Version": 2, "Entities": [{"Id": 1}, {"Id": 2, "Parent": 1,
				"WorldTransform": {"Location": [0.0, 0.0, 0.0]}}]})",
				"entity 2 has a \"WorldTransform\", which no entity of a prefab has: a prefab has no place in a world"},
			{R"({"Format": "WhiteWolfPrefab", "Version": 2, "WorldOrigin": [0, 0, 0], "Entities": [{"Id": 1}]})",
				"a prefab has no \"WorldOrigin\": it has no place in a world, and is put where it is spawned"},
			{R"({"Format": "WhiteWolfPrefab", "Version": 2, "Entities": [{"Id": 1}, {"Id": 2, "Parent": 3},
				{"Id": 3, "Parent": 2}]})",
				"entity 3 cannot have the parent 2: an entity cannot be its own ancestor"},
			{R"({"Format": "WhiteWolfPrefab", "Version": 2, "Entities": [{"Id": 1}, {"Id": 2, "Parent": 1,
				"Components": [{"Id": 2, "Class": "WTestComponent"}]}]})",
				"the identifier 2 is used by more than one entity or component"},
		};
		for (const FRefusal& Refusal : Refusals)
		{
			CAPTURE(Refusal.Text);
			std::vector<std::string> Warnings;
			CHECK_FALSE(Prefab->SetDocument(Parse(Refusal.Text), Error, &Warnings));
			CHECK(Error == Refusal.Error);
			CHECK(Prefab->GetDocument() == Kept);
			CHECK(Warnings.empty());
		}
		CHECK(CountLoggedProblems(Capture) == 0);
	}

	TEST_CASE("A prefab takes a document with a key that it does not know, with a warning")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		WPrefab* const Prefab = NewObject<WPrefab>();
		const FJsonValue Document = PrefabWithEntities(R"({"Id": 1, "Colour": "Red"})");
		std::string Error;
		std::vector<std::string> Warnings;

		CHECK(Prefab->SetDocument(Document, Error, &Warnings));

		CHECK(Prefab->GetDocument() == Document);
		REQUIRE(Warnings.size() == 1);
		CHECK(Warnings[0] == "entity 1 of the prefab has the unknown key \"Colour\", which was ignored");
		CHECK(CountLoggedProblems(Capture) == 1);
	}

	TEST_CASE("A prefab holds the assets that the properties of its components name, and not a string that is no "
			  "reference")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedContentDirectory Content;
		Content.WriteSquare("Models/Crate.gltf");
		Content.WriteMaterial("Materials/Red.wwmaterial");
		Content.WriteMaterial("Materials/Blue.wwmaterial");
		WPrefab* const Prefab = NewObject<WPrefab>();
		// The label of the test component is a string with the text of an asset path, which refers to nothing.
		const FJsonValue Document = PrefabWithEntities(R"({"Id": 1, "Components": [
			{"Id": 2, "Class": "WStaticMeshComponent", "Properties": {
				"Mesh": "Models/Crate.gltf#Meshes/0/Primitives/0", "Material": "Materials/Red.wwmaterial"}},
			{"Id": 3, "Class": "WTestComponent", "Properties": {"Label": "Materials/Blue.wwmaterial",
				"TargetEntity": 1}}]})");
		std::string Error;
		std::vector<std::string> Warnings;

		CHECK(Prefab->SetDocument(Document, Error, &Warnings));

		CHECK(ListDependencyPaths(*Prefab) ==
			std::vector<std::string>{"Models/Crate.gltf#Meshes/0/Primitives/0", "Materials/Red.wwmaterial"});
		CHECK(Warnings.empty());
		CHECK(CountLoggedProblems(Capture) == 0);
	}

	TEST_CASE("A prefab given another document holds the assets of that one in place of those of the one before")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedContentDirectory Content;
		Content.WriteMaterial("Materials/Red.wwmaterial");
		Content.WriteMaterial("Materials/Blue.wwmaterial");
		WPrefab* const Prefab = NewObject<WPrefab>();
		std::string Error;
		REQUIRE(Prefab->SetDocument(PrefabWithEntities(R"({"Id": 1, "Components": [
			{"Id": 2, "Class": "WStaticMeshComponent", "Properties": {"Material": "Materials/Red.wwmaterial"}}]})"),
			Error));
		REQUIRE(ListDependencyPaths(*Prefab) == std::vector<std::string>{"Materials/Red.wwmaterial"});

		CHECK(Prefab->SetDocument(PrefabWithEntities(R"({"Id": 1, "Components": [
			{"Id": 2, "Class": "WStaticMeshComponent", "Properties": {"Material": "Materials/Blue.wwmaterial"}}]})"),
			Error));

		CHECK(ListDependencyPaths(*Prefab) == std::vector<std::string>{"Materials/Blue.wwmaterial"});
		CHECK(CountLoggedProblems(Capture) == 0);
	}

	TEST_CASE("A prefab takes a document that names an asset which cannot be loaded, with a warning that names it")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedContentDirectory Content;
		Content.WriteMaterial("Materials/Red.wwmaterial");
		WPrefab* const Prefab = NewObject<WPrefab>();
		const FJsonValue Document = PrefabWithEntities(R"({"Id": 1, "Components": [
			{"Id": 2, "Class": "WStaticMeshComponent", "Properties": {
				"Mesh": "Models/Gone.gltf#Meshes/0/Primitives/0", "Material": "Materials/Red.wwmaterial"}}]})");
		std::string Error;
		std::vector<std::string> Warnings;

		CHECK(Prefab->SetDocument(Document, Error, &Warnings));

		CHECK(Prefab->GetDocument() == Document);
		CHECK(ListDependencyPaths(*Prefab) == std::vector<std::string>{"Materials/Red.wwmaterial"});
		REQUIRE(Warnings.size() == 1);
		CHECK(Warnings[0].starts_with(
			"the prefab names the asset Models/Gone.gltf#Meshes/0/Primitives/0, which cannot be loaded: "));
		CHECK(CountLoggedProblems(Capture) == 1);
	}

	TEST_CASE("A prefab takes a component whose class is not found, and holds the assets of its other components")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedContentDirectory Content;
		Content.WriteMaterial("Materials/Red.wwmaterial");
		WPrefab* const Prefab = NewObject<WPrefab>();
		const FJsonValue Document = PrefabWithEntities(R"({"Id": 1, "Components": [
			{"Id": 2, "Class": "WNoSuchComponent", "Properties": {"Target": 3,
				"Mesh": "Models/Gone.gltf#Meshes/0/Primitives/0"}},
			{"Id": 3, "Class": "WStaticMeshComponent", "Properties": {"Material": "Materials/Red.wwmaterial"}}]})");
		std::string Error;
		std::vector<std::string> Warnings;

		CHECK(Prefab->SetDocument(Document, Error, &Warnings));

		CHECK(Prefab->GetDocument() == Document);
		CHECK(ListDependencyPaths(*Prefab) == std::vector<std::string>{"Materials/Red.wwmaterial"});
		CHECK(Warnings.empty());
		CHECK(CountLoggedProblems(Capture) == 0);
	}
}

TEST_SUITE("SpawnPrefab")
{
	TEST_CASE("A spawn puts the root below the parent given with the transform combined with the saved root's, before "
			  "any component hears that it is attached")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Source;
		WEntity* const Crate = Source->CreateEntity("Crate");
		FTransform CrateTransform;
		CrateTransform.Location = FVector(3.0, 4.0, 5.0);
		CrateTransform.Rotation = MakeTurn(40.0f, FVector3f(0.0f, 0.6f, 0.8f));
		CrateTransform.Scale = FVector3f(1.5f);
		Crate->SetRelativeTransform(CrateTransform);
		Crate->AddComponent<WTestComponent>()->Label = "Root";
		const WPrefab* const Prefab = MakePrefab(*Crate);
		const FTransform SavedRoot = ReadSavedRoot(*Prefab);

		const FScopedTestScene Scene;
		WEntity* const Parent = Scene->CreateEntity("Parent");
		FTransform ParentTransform;
		ParentTransform.Location = FVector(-7.0, 2.0, 1.0);
		ParentTransform.Rotation = MakeTurn(-25.0f, FVector3f(1.0f, 0.0f, 0.0f));
		ParentTransform.Scale = FVector3f(2.0f);
		Parent->SetRelativeTransform(ParentTransform);
		FTransform Transform;
		Transform.Location = FVector(10.0, -1.0, 0.5);
		Transform.Rotation = MakeTurn(70.0f, FVector3f(0.0f, 0.0f, 1.0f));
		Transform.Scale = FVector3f(0.5f);
		std::vector<FTransform> AttachedAt;
		FTestComponentStats::Get().OnAttached = [&AttachedAt](WTestComponent& Component)
		{
			AttachedAt.push_back(Component.GetOwner()->GetWorldTransform());
		};
		std::string Error;
		std::vector<std::string> Warnings;

		WEntity* const Root = FSceneSerializer::SpawnPrefab(*Prefab, *Scene.Get(), Transform, Parent, Error, &Warnings);

		FTestComponentStats::Get().OnAttached = nullptr;
		INFO("Error: ", Error);
		REQUIRE(Root != nullptr);
		CHECK(Error.empty());
		CHECK(Root->GetParent() == Parent);
		CHECK(Root->GetName() == "Crate");
		CHECK(Root->GetRelativeTransform() == FTransform::Combine(Transform, SavedRoot));
		REQUIRE(AttachedAt.size() == 1);
		CHECK(AttachedAt[0] == Root->GetWorldTransform());
		// Where the root would be had nothing moved it: the copy must not have been told it is attached there.
		CHECK_FALSE(AttachedAt[0] == FTransform::Combine(ParentTransform, SavedRoot));
		CHECK(Warnings.empty());
		CHECK(CountLoggedProblems(Capture) == 0);
	}

	TEST_CASE("Two spawns give every object a new identifier of the scene, and the references of each go to its own "
			  "copies")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Source;
		WEntity* const Crate = Source->CreateEntity("Crate");
		WEntity* const Lid = Source->CreateEntity("Lid", Crate);
		WTestComponent* const Component = Crate->AddComponent<WTestComponent>();
		Component->TargetEntity = Lid;
		Component->Partner = Lid->AddComponent<WTestComponent>();
		const WPrefab* const Prefab = MakePrefab(*Crate);
		const FScopedTestScene Scene;
		Scene->CreateEntity("Before");
		std::string Error;

		WEntity* const First = FSceneSerializer::SpawnPrefab(*Prefab, *Scene.Get(), FTransform(), nullptr, Error);
		WEntity* const Second = FSceneSerializer::SpawnPrefab(*Prefab, *Scene.Get(), FTransform(), nullptr, Error);

		REQUIRE(First != nullptr);
		REQUIRE(Second != nullptr);
		std::vector<int64> Ids;
		for (WEntity* const Root : {First, Second})
		{
			REQUIRE(Root->GetChildren().size() == 1);
			WEntity* const Child = Root->GetChildren()[0];
			const WTestComponent* const RootComponent = Cast<WTestComponent>(Root->GetComponents()[0]);
			const WTestComponent* const ChildComponent = Cast<WTestComponent>(Child->GetComponents()[0]);
			REQUIRE(RootComponent != nullptr);
			REQUIRE(ChildComponent != nullptr);
			CHECK(RootComponent->TargetEntity == Child);
			CHECK(RootComponent->Partner.Get() == ChildComponent);
			CHECK(Scene->FindEntityById(Root->GetId()) == Root);
			CHECK(Scene->FindEntityById(Child->GetId()) == Child);
			CHECK(Scene->FindComponentById(RootComponent->GetId()) == RootComponent);
			CHECK(Scene->FindComponentById(ChildComponent->GetId()) == ChildComponent);
			for (const int64 Id : {Root->GetId(), RootComponent->GetId(), Child->GetId(), ChildComponent->GetId()})
			{
				CHECK(std::ranges::find(Ids, Id) == Ids.end());
				Ids.push_back(Id);
			}
		}
		CHECK(Ids.size() == 8);
		CHECK(CountLoggedProblems(Capture) == 0);
	}

	TEST_CASE("A spawn leaves a reference to an identifier that the prefab does not hold empty, with a warning, though "
			  "the scene has an object of that identifier")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Scene;
		for (int32 Index = 0; Index < 8; ++Index)
		{
			Scene->CreateEntity("Filler");
		}
		REQUIRE(Scene->FindEntityById(7) != nullptr);
		WPrefab* const Prefab = NewObject<WPrefab>();
		std::string Error;
		REQUIRE(Prefab->SetDocument(PrefabWithEntities(R"({"Id": 1, "Components": [
			{"Id": 2, "Class": "WTestComponent", "Properties": {"TargetEntity": 7}}]})"),
			Error));
		std::vector<std::string> Warnings;

		WEntity* const Root =
			FSceneSerializer::SpawnPrefab(*Prefab, *Scene.Get(), FTransform(), nullptr, Error, &Warnings);

		REQUIRE(Root != nullptr);
		const WTestComponent* const Component = Cast<WTestComponent>(Root->GetComponents()[0]);
		REQUIRE(Component != nullptr);
		CHECK(Component->TargetEntity == nullptr);
		REQUIRE(Warnings.size() == 1);
		CHECK(Warnings[0] ==
			std::format("component {} (WTestComponent) of entity {}: property \"TargetEntity\": 7 is the identifier of "
						"nothing in the prefab",
				Component->GetId(),
				Root->GetId()));
		CHECK(CountLoggedProblems(Capture) == 1);
	}

	TEST_CASE("A spawn keeps a component whose class is not found as a missing component with its data")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Scene;
		WPrefab* const Prefab = NewObject<WPrefab>();
		std::string Error;
		REQUIRE(Prefab->SetDocument(PrefabWithEntities(R"({"Id": 1, "Components": [
			{"Id": 2, "Class": "WNoSuchComponent", "Properties": {"Hinge": 3, "Speed": 2.5}}]})"),
			Error));
		std::vector<std::string> Warnings;

		WEntity* const Root =
			FSceneSerializer::SpawnPrefab(*Prefab, *Scene.Get(), FTransform(), nullptr, Error, &Warnings);

		REQUIRE(Root != nullptr);
		REQUIRE(Root->GetComponents().size() == 1);
		const WMissingComponent* const Missing = Cast<WMissingComponent>(Root->GetComponents()[0]);
		REQUIRE(Missing != nullptr);
		CHECK(Missing->GetMissingClassName() == "WNoSuchComponent");
		CHECK(FJsonWriter::Write(Missing->GetSavedProperties(), EJsonFormat::Compact) == R"({"Hinge":3,"Speed":2.5})");
		REQUIRE(Warnings.size() == 1);
		CHECK(Warnings[0] ==
			std::format("component {} of entity {}: the class WNoSuchComponent may be a class of the scripts, which "
						"are not loaded; its data is kept and will be saved again unchanged",
				Missing->GetId(),
				Root->GetId()));
		CHECK(CountLoggedProblems(Capture) == 1);
	}

	TEST_CASE("Components spawned in a tick begin play in the next frame")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Source;
		WEntity* const Spawned = Source->CreateEntity("Spawned");
		Spawned->AddComponent<WTestComponent>()->Label = "Spawned";
		const WPrefab* const Prefab = MakePrefab(*Spawned);
		const FScopedTestScene Scene;
		Scene->CreateEntity("Spawner")->AddComponent<WTestPlayComponent>()->Label = "Spawner";
		WEntity* Root = nullptr;
		int64 SpawnFrame = -1;
		std::vector<int64> BeginFrames;
		FTestComponentStats::Get().OnTick = [&](WTestComponent& Component)
		{
			if (Root == nullptr)
			{
				std::string Error;
				Root = FSceneSerializer::SpawnPrefab(*Prefab, *Component.GetScene(), FTransform(), nullptr, Error);
				SpawnFrame = Component.GetScene()->GetPlayedFrameCount();
			}
		};
		FTestComponentStats::Get().OnBeginPlay = [&BeginFrames](WTestComponent& Component)
		{
			if (Component.Label == "Spawned")
			{
				BeginFrames.push_back(Component.GetScene()->GetPlayedFrameCount());
			}
		};

		Scene->BeginPlay();
		Scene->StepFrame();
		const std::vector<int64> BeganInSpawnFrame = BeginFrames;
		Scene->StepFrame();
		Scene->EndPlay();

		FTestComponentStats::Get().OnTick = nullptr;
		FTestComponentStats::Get().OnBeginPlay = nullptr;
		REQUIRE(Root != nullptr);
		CHECK(BeganInSpawnFrame.empty());
		REQUIRE(BeginFrames.size() == 1);
		CHECK(BeginFrames[0] == SpawnFrame + 1);
		CHECK(CountLoggedProblems(Capture) == 0);
	}

	TEST_CASE("A spawn far from the origin, and into a scene measured from another sector, puts the root exactly where "
			  "the transform says, with no shift")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Source;
		WEntity* const Crate = Source->CreateEntity("Crate");
		FTransform CrateTransform;
		CrateTransform.Rotation = MakeTurn(30.0f, FVector3f(0.0f, 1.0f, 0.0f));
		Crate->SetRelativeTransform(CrateTransform);
		const WPrefab* const Prefab = MakePrefab(*Crate);
		const FTransform SavedRoot = ReadSavedRoot(*Prefab);
		const FScopedTestScene Scene;
		std::string Error;

		FTransform Far;
		Far.Location = FVector(1.0e13, 0.0, 0.0);
		WEntity* const FarRoot = FSceneSerializer::SpawnPrefab(*Prefab, *Scene.Get(), Far, nullptr, Error);

		REQUIRE(FarRoot != nullptr);
		CHECK(FarRoot->GetRelativeTransform().Location == FVector(1.0e13, 0.0, 0.0));
		CHECK(FarRoot->GetRelativeTransform() == FTransform::Combine(Far, SavedRoot));

		FWorldSector Sector;
		Sector.X = 5;
		Sector.Y = -3;
		Sector.Z = 2;
		REQUIRE(Scene->SetWorldOrigin(Sector));
		FTransform Near;
		Near.Location = FVector(2.0, 3.0, -4.0);
		WEntity* const NearRoot = FSceneSerializer::SpawnPrefab(*Prefab, *Scene.Get(), Near, nullptr, Error);

		REQUIRE(NearRoot != nullptr);
		CHECK(NearRoot->GetRelativeTransform() == FTransform::Combine(Near, SavedRoot));
		CHECK(CountLoggedProblems(Capture) == 0);
	}

	TEST_CASE("A spawn reads no file: the assets that the prefab holds are those of its copies after their files are "
			  "gone")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedContentDirectory Content;
		Content.WriteSquare("Models/Crate.gltf");
		Content.WriteMaterial("Materials/Red.wwmaterial");
		Content.WriteSound("Sounds/Beep.wav", 1, 48000, {0, 1000, -1000, 0});
		WPrefab* const Prefab = NewObject<WPrefab>();
		std::string Error;
		REQUIRE(Prefab->SetDocument(PrefabWithEntities(R"({"Id": 1, "Components": [
			{"Id": 2, "Class": "WStaticMeshComponent", "Properties": {
				"Mesh": "Models/Crate.gltf#Meshes/0/Primitives/0", "Material": "Materials/Red.wwmaterial"}},
			{"Id": 3, "Class": "WAudioSourceComponent", "Properties": {"Sound": "Sounds/Beep.wav"}}]})"),
			Error));
		Prefab->AddToRoot();
		CollectGarbage();
		std::filesystem::remove_all(Content.GetPath() / "Models");
		std::filesystem::remove_all(Content.GetPath() / "Materials");
		std::filesystem::remove_all(Content.GetPath() / "Sounds");
		const FScopedTestScene Scene;
		const int32 ProblemsBefore = CountLoggedProblems(Capture);

		WEntity* const Root = FSceneSerializer::SpawnPrefab(*Prefab, *Scene.Get(), FTransform(), nullptr, Error);

		Prefab->RemoveFromRoot();
		REQUIRE(Root != nullptr);
		const WStaticMeshComponent* const Mesh = Cast<WStaticMeshComponent>(Root->GetComponents()[0]);
		const WAudioSourceComponent* const Audio = Cast<WAudioSourceComponent>(Root->GetComponents()[1]);
		REQUIRE(Mesh != nullptr);
		REQUIRE(Audio != nullptr);
		REQUIRE(Mesh->Mesh != nullptr);
		REQUIRE(Mesh->Material != nullptr);
		REQUIRE(Audio->Sound != nullptr);
		CHECK(Mesh->Mesh->GetAssetPath() == "Models/Crate.gltf#Meshes/0/Primitives/0");
		CHECK(Mesh->Material->GetAssetPath() == "Materials/Red.wwmaterial");
		CHECK(Audio->Sound->GetAssetPath() == "Sounds/Beep.wav");
		CHECK(CountLoggedProblems(Capture) == ProblemsBefore);
	}

	TEST_CASE(
		"A spawn asks the asset manager for a path that the prefab could not load, warns of it at each spawn, and "
		"has the asset once its file is there")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedContentDirectory Content;
		Content.WriteMaterial("Materials/Red.wwmaterial");
		WPrefab* const Prefab = NewObject<WPrefab>();
		std::string Error;
		REQUIRE(Prefab->SetDocument(PrefabWithEntities(R"({"Id": 1, "Components": [
			{"Id": 2, "Class": "WStaticMeshComponent", "Properties": {
				"Mesh": "Models/Gone.gltf#Meshes/0/Primitives/0", "Material": "Materials/Red.wwmaterial"}}]})"),
			Error));
		REQUIRE(ListDependencyPaths(*Prefab) == std::vector<std::string>{"Materials/Red.wwmaterial"});
		const FScopedTestScene Scene;

		for (int32 Spawn = 0; Spawn < 2; ++Spawn)
		{
			CAPTURE(Spawn);
			std::vector<std::string> Warnings;
			WEntity* const Root =
				FSceneSerializer::SpawnPrefab(*Prefab, *Scene.Get(), FTransform(), nullptr, Error, &Warnings);
			REQUIRE(Root != nullptr);
			const WStaticMeshComponent* const Mesh = Cast<WStaticMeshComponent>(Root->GetComponents()[0]);
			REQUIRE(Mesh != nullptr);
			CHECK(Mesh->Mesh == nullptr);
			CHECK(Mesh->Material != nullptr);
			REQUIRE(Warnings.size() == 1);
			CHECK(Warnings[0] ==
				std::format("component {} (WStaticMeshComponent) of entity {}: property \"Mesh\": {}",
					Mesh->GetId(),
					Root->GetId(),
					"the content directory has no file \"Models/Gone.gltf\""));
		}

		Content.WriteSquare("Models/Gone.gltf");
		std::vector<std::string> Warnings;
		WEntity* const Root =
			FSceneSerializer::SpawnPrefab(*Prefab, *Scene.Get(), FTransform(), nullptr, Error, &Warnings);

		REQUIRE(Root != nullptr);
		const WStaticMeshComponent* const Mesh = Cast<WStaticMeshComponent>(Root->GetComponents()[0]);
		REQUIRE(Mesh != nullptr);
		REQUIRE(Mesh->Mesh != nullptr);
		CHECK(Mesh->Mesh->GetAssetPath() == "Models/Gone.gltf#Meshes/0/Primitives/0");
		CHECK(Warnings.empty());
	}

	TEST_CASE("A spawn does not warn again of what the prefab warned of in its text when it was given it")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		WPrefab* const Prefab = NewObject<WPrefab>();
		std::string Error;
		std::vector<std::string> GivenWarnings;
		REQUIRE(Prefab->SetDocument(PrefabWithEntities(R"({"Id": 1, "Colour": "Red"})"), Error, &GivenWarnings));
		CHECK(GivenWarnings.size() == 1);
		const FScopedTestScene Scene;
		const int32 ProblemsBefore = CountLoggedProblems(Capture);
		std::vector<std::string> Warnings;

		WEntity* const Root =
			FSceneSerializer::SpawnPrefab(*Prefab, *Scene.Get(), FTransform(), nullptr, Error, &Warnings);

		REQUIRE(Root != nullptr);
		CHECK(Warnings.empty());
		CHECK(CountLoggedProblems(Capture) == ProblemsBefore);
	}

	TEST_CASE("What a prefab warns of when it is given its document is logged after \"Reading prefab: \", and what a "
			  "spawn warns of after \"Spawning prefab: \"")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		WPrefab* const Prefab = NewObject<WPrefab>();
		std::string Error;
		std::vector<std::string> GivenWarnings;
		REQUIRE(Prefab->SetDocument(PrefabWithEntities(R"({"Id": 1, "Colour": "Red", "Components": [
			{"Id": 2, "Class": "WTestComponent", "Properties": {"TargetEntity": 7}}]})"),
			Error,
			&GivenWarnings));
		REQUIRE(GivenWarnings.size() == 1);
		CHECK(GivenWarnings[0] == "entity 1 of the prefab has the unknown key \"Colour\", which was ignored");
		REQUIRE_FALSE(Capture.GetMessages().empty());
		CHECK(Capture.GetMessages().back().Text == "Reading prefab: " + GivenWarnings[0]);
		const FScopedTestScene Scene;
		std::vector<std::string> Warnings;

		WEntity* const Root =
			FSceneSerializer::SpawnPrefab(*Prefab, *Scene.Get(), FTransform(), nullptr, Error, &Warnings);

		REQUIRE(Root != nullptr);
		REQUIRE(Warnings.size() == 1);
		CHECK(Warnings[0] ==
			std::format("component {} (WTestComponent) of entity {}: property \"TargetEntity\": 7 is the identifier of "
						"nothing in the prefab",
				Root->GetComponents()[0]->GetId(),
				Root->GetId()));
		CHECK(Capture.GetMessages().back().Text == "Spawning prefab: " + Warnings[0]);
		CHECK(Capture.GetMessages().back().Verbosity == ELogVerbosity::Warning);
	}

	TEST_CASE("A prefab holds the asset of every engine component that refers to one")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedContentDirectory Content;
		Content.WriteSquare("Models/Crate.gltf");
		Content.WriteMaterial("Materials/Red.wwmaterial");
		Content.WriteEnvironment("Sky.hdr");
		Content.WriteSound("Sounds/Beep.wav", 1, 48000, {0, 1000, -1000, 0});
		Content.WriteSquare("Models/Floor.gltf");
		WPrefab* const Prefab = NewObject<WPrefab>();
		std::string Error;

		const bool bTaken = Prefab->SetDocument(PrefabWithEntities(R"({"Id": 1, "Components": [
			{"Id": 2, "Class": "WStaticMeshComponent", "Properties": {
				"Mesh": "Models/Crate.gltf#Meshes/0/Primitives/0", "Material": "Materials/Red.wwmaterial"}},
			{"Id": 3, "Class": "WSkyLightComponent", "Properties": {"Environment": "Sky.hdr"}},
			{"Id": 4, "Class": "WAudioSourceComponent", "Properties": {"Sound": "Sounds/Beep.wav"}},
			{"Id": 5, "Class": "WMeshColliderComponent", "Properties": {
				"Mesh": "Models/Floor.gltf#Meshes/0/Primitives/0"}}]})"),
			Error);

		INFO("Error: ", Error);
		CHECK(bTaken);
		CHECK(ListDependencyPaths(*Prefab) ==
			std::vector<std::string>{"Models/Crate.gltf#Meshes/0/Primitives/0",
				"Materials/Red.wwmaterial",
				"Sky.hdr",
				"Sounds/Beep.wav",
				"Models/Floor.gltf#Meshes/0/Primitives/0"});
		CHECK(CountLoggedProblems(Capture) == 0);
	}

	TEST_CASE("SpawnPrefab refuses, with a sentence and nothing logged or made, what it cannot spawn")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Source;
		const WPrefab* const Prefab = MakePrefab(*Source->CreateEntity("Crate"));
		const WPrefab* const Empty = NewObject<WPrefab>();
		const FScopedTestScene Scene;
		Scene->SetName("Level");
		WEntity* const Destroyed = Scene->CreateEntity("Destroyed");
		Destroyed->Destroy();
		WEntity* const Elsewhere = Source->CreateEntity("Elsewhere");
		WScene* const Gone = NewObject<WScene>();
		Gone->SetName("Gone");
		Gone->Destroy();
		const std::string Before = FSceneSerializer::SaveToText(*Scene.Get());
		// The scene of the parent that is of another scene is left as it was too.
		const std::string SourceBefore = FSceneSerializer::SaveToText(*Source.Get());
		const int32 ProblemsBefore = CountLoggedProblems(Capture);
		FTransform Infinite;
		Infinite.Location.x = std::numeric_limits<double>::infinity();
		FTransform NotANumber;
		NotANumber.Scale.y = std::numeric_limits<float>::quiet_NaN();
		FTransform BadRotation;
		BadRotation.Rotation.z = std::numeric_limits<float>::quiet_NaN();

		struct FRefusal
		{
			const WPrefab* Spawned;
			WScene* Into;
			FTransform Transform;
			WEntity* Parent;
			std::string Error;
		};
		const std::vector<FRefusal> Refusals{
			{Empty,
				Scene.Get(),
				FTransform(),
				nullptr,
				"the prefab has no document: one made with NewObject has none until SetDocument gives it one"},
			{Prefab, Gone, FTransform(), nullptr, "scene 'Gone' has been destroyed"},
			{Prefab, Scene.Get(), FTransform(), Destroyed, "the parent given for the prefab has been destroyed"},
			{Prefab, Scene.Get(), FTransform(), Elsewhere, "the parent given for the prefab is not in scene 'Level'"},
			{Prefab,
				Scene.Get(),
				Infinite,
				nullptr,
				"the transform to spawn the prefab with is not finite: location (inf, 0, 0), rotation (w 1, x 0, y 0, "
				"z 0), scale (1, 1, 1)"},
			{Prefab,
				Scene.Get(),
				NotANumber,
				nullptr,
				"the transform to spawn the prefab with is not finite: location (0, 0, 0), rotation (w 1, x 0, y 0, "
				"z 0), scale (1, nan, 1)"},
			{Prefab,
				Scene.Get(),
				BadRotation,
				nullptr,
				"the transform to spawn the prefab with is not finite: location (0, 0, 0), rotation (w 1, x 0, y 0, "
				"z nan), scale (1, 1, 1)"},
		};
		for (const FRefusal& Refusal : Refusals)
		{
			CAPTURE(Refusal.Error);
			std::string Error;
			std::vector<std::string> Warnings;
			CHECK(FSceneSerializer::SpawnPrefab(
					  *Refusal.Spawned, *Refusal.Into, Refusal.Transform, Refusal.Parent, Error, &Warnings) == nullptr);
			CHECK(Error == Refusal.Error);
			CHECK(Warnings.empty());
		}
		CHECK(FSceneSerializer::SaveToText(*Scene.Get()) == Before);
		CHECK(FSceneSerializer::SaveToText(*Source.Get()) == SourceBefore);
		CHECK(CountLoggedProblems(Capture) == ProblemsBefore);
	}

	TEST_CASE("WScene::SpawnPrefab refuses with one warning each what the serializer refuses, no prefab and a "
			  "destroyed prefab")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Source;
		WPrefab* const Prefab = MakePrefab(*Source->CreateEntity("Crate"));
		WPrefab* const Empty = NewObject<WPrefab>();
		WPrefab* const DestroyedPrefab = MakePrefab(*Source->CreateEntity("Lid"));
		DestroyedPrefab->Destroy();
		const FScopedTestScene Scene;
		Scene->SetName("Level");
		WEntity* const Destroyed = Scene->CreateEntity("Destroyed");
		Destroyed->Destroy();
		WEntity* const Elsewhere = Source->CreateEntity("Elsewhere");
		const std::string Before = FSceneSerializer::SaveToText(*Scene.Get());
		FTransform Infinite;
		Infinite.Location.y = -std::numeric_limits<double>::infinity();
		FTransform NotANumber;
		NotANumber.Scale.x = std::numeric_limits<float>::quiet_NaN();
		FTransform BadRotation;
		BadRotation.Rotation.w = std::numeric_limits<float>::quiet_NaN();

		struct FRefusal
		{
			WPrefab* Spawned;
			FTransform Transform;
			WEntity* Parent;
			std::string Warning;
		};
		const std::vector<FRefusal> Refusals{
			{nullptr, FTransform(), nullptr, "SpawnPrefab: scene 'Level' was given no prefab to spawn"},
			{DestroyedPrefab,
				FTransform(),
				nullptr,
				"SpawnPrefab: the prefab given has been destroyed, and scene 'Level' spawns nothing"},
			{Empty,
				FTransform(),
				nullptr,
				"SpawnPrefab: the prefab has no document: one made with NewObject has none until SetDocument gives it "
				"one"},
			{Prefab, FTransform(), Destroyed, "SpawnPrefab: the parent given for the prefab has been destroyed"},
			{Prefab, FTransform(), Elsewhere, "SpawnPrefab: the parent given for the prefab is not in scene 'Level'"},
			{Prefab,
				Infinite,
				nullptr,
				"SpawnPrefab: the transform to spawn the prefab with is not finite: location (0, -inf, 0), rotation "
				"(w 1, x 0, y 0, z 0), scale (1, 1, 1)"},
			{Prefab,
				NotANumber,
				nullptr,
				"SpawnPrefab: the transform to spawn the prefab with is not finite: location (0, 0, 0), rotation (w 1, "
				"x 0, y 0, z 0), scale (nan, 1, 1)"},
			{Prefab,
				BadRotation,
				nullptr,
				"SpawnPrefab: the transform to spawn the prefab with is not finite: location (0, 0, 0), rotation "
				"(w nan, x 0, y 0, z 0), scale (1, 1, 1)"},
		};
		for (const FRefusal& Refusal : Refusals)
		{
			CAPTURE(Refusal.Warning);
			const std::size_t MessagesBefore = Capture.GetMessages().size();
			CHECK(Scene->SpawnPrefab(Refusal.Spawned, Refusal.Transform, Refusal.Parent) == nullptr);
			REQUIRE(Capture.GetMessages().size() == MessagesBefore + 1);
			const FLogMessage Message = Capture.GetMessages().back();
			CHECK(Message.Category == "LogScene");
			CHECK(Message.Verbosity == ELogVerbosity::Warning);
			CHECK(Message.Text == Refusal.Warning);
		}
		CHECK(FSceneSerializer::SaveToText(*Scene.Get()) == Before);
	}

	TEST_CASE("A spawn of a destroyed scene is refused through WScene::SpawnPrefab with the serializer's sentence, and "
			  "a rotation of length 2 is taken as it is")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Source;
		WPrefab* const Prefab = MakePrefab(*Source->CreateEntity("Crate"));
		WScene* const Gone = NewObject<WScene>();
		Gone->SetName("Gone");
		Gone->Destroy();

		CHECK(Gone->SpawnPrefab(Prefab, FTransform(), nullptr) == nullptr);

		REQUIRE(CountLoggedProblems(Capture) == 1);
		CHECK(Capture.GetMessages().back().Text == "SpawnPrefab: scene 'Gone' has been destroyed");

		const FTransform SavedRoot = ReadSavedRoot(*Prefab);
		FTransform Long;
		Long.Rotation = FQuat(2.0f, 0.0f, 0.0f, 0.0f);
		std::string Error;
		WEntity* const Serialized = FSceneSerializer::SpawnPrefab(*Prefab, *Source.Get(), Long, nullptr, Error);
		WEntity* const Reflected = Source->SpawnPrefab(Prefab, Long, nullptr);

		REQUIRE(Serialized != nullptr);
		REQUIRE(Reflected != nullptr);
		CHECK(Serialized->GetRelativeTransform() == FTransform::Combine(Long, SavedRoot));
		CHECK(Reflected->GetRelativeTransform() == FTransform::Combine(Long, SavedRoot));
		CHECK(CountLoggedProblems(Capture) == 1);
	}
}

TEST_SUITE("WPrefab")
{
	TEST_CASE(
		"A prefab file that SavePrefabToJson wrote is loaded as a prefab with its document and the assets that it "
		"names, which it spawns with after their files are gone")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedContentDirectory Content;
		Content.WriteSquare("Models/Crate.gltf");
		Content.WriteMaterial("Materials/Red.wwmaterial");
		FJsonValue Written;
		{
			const FScopedTestScene Source;
			WEntity* const Crate = Source->CreateEntity("Crate");
			WStaticMeshComponent* const Shown = Crate->AddComponent<WStaticMeshComponent>();
			std::string LoadError;
			Shown->Mesh = FAssetManager::Load<WStaticMesh>("Models/Crate.gltf#Meshes/0/Primitives/0", LoadError);
			Shown->Material = FAssetManager::Load<WMaterial>("Materials/Red.wwmaterial", LoadError);
			REQUIRE(Shown->Mesh != nullptr);
			REQUIRE(Shown->Material != nullptr);
			std::vector<std::string> Warnings;
			Written = WritePrefab(*Crate, Warnings);
			CHECK(Warnings.empty());
		}
		Content.WriteText("Prefabs/Crate.wwprefab", FJsonWriter::Write(Written, EJsonFormat::Pretty) + "\n");
		CollectGarbage();
		std::string Error;

		WPrefab* const Prefab = FAssetManager::Load<WPrefab>("Prefabs/Crate.wwprefab", Error);

		INFO("Error: ", Error);
		REQUIRE(Prefab != nullptr);
		CHECK(Prefab->GetAssetPath() == "Prefabs/Crate.wwprefab");
		CHECK(Prefab->GetDocument() == Written);
		CHECK(ListDependencyPaths(*Prefab) ==
			std::vector<std::string>{"Models/Crate.gltf#Meshes/0/Primitives/0", "Materials/Red.wwmaterial"});
		REQUIRE(Prefab->GetPackage() != nullptr);
		CHECK(Prefab->GetPackage()->GetWarnings().empty());

		Prefab->AddToRoot();
		CollectGarbage();
		std::filesystem::remove_all(Content.GetPath() / "Models");
		std::filesystem::remove_all(Content.GetPath() / "Materials");
		const FScopedTestScene Scene;
		WEntity* const Root = FSceneSerializer::SpawnPrefab(*Prefab, *Scene.Get(), FTransform(), nullptr, Error);
		Prefab->RemoveFromRoot();

		REQUIRE(Root != nullptr);
		CHECK(Root->GetName() == "Crate");
		const WStaticMeshComponent* const Mesh = Cast<WStaticMeshComponent>(Root->GetComponents()[0]);
		REQUIRE(Mesh != nullptr);
		REQUIRE(Mesh->Mesh != nullptr);
		REQUIRE(Mesh->Material != nullptr);
		CHECK(Mesh->Mesh->GetAssetPath() == "Models/Crate.gltf#Meshes/0/Primitives/0");
		CHECK(Mesh->Material->GetAssetPath() == "Materials/Red.wwmaterial");
		CHECK(CountLoggedProblems(Capture) == 0);
	}

	TEST_CASE("A prefab file that names itself is read without that reference, with a warning of its package")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedContentDirectory Content;
		Content.WriteText("Prefabs/Self.wwprefab",
			R"({"Format": "WhiteWolfPrefab", "Version": 2, "Entities": [{"Id": 1, "Components": [
				{"Id": 2, "Class": "WTestPrefabComponent", "Properties": {"Prefab": "Prefabs/Self.wwprefab"}}]}]})");
		std::string Error;

		WPrefab* const Prefab = FAssetManager::Load<WPrefab>("Prefabs/Self.wwprefab", Error);

		INFO("Error: ", Error);
		REQUIRE(Prefab != nullptr);
		CHECK(Prefab->GetDependencies().empty());
		REQUIRE(Prefab->GetPackage() != nullptr);
		CHECK(Prefab->GetPackage()->GetWarnings() ==
			std::vector<std::string>{
				"the prefab names the asset Prefabs/Self.wwprefab, which cannot be loaded: the asset file "
				"\"Prefabs/Self.wwprefab\" refers to itself, directly or through another file"});
		CHECK(CountLoggedProblems(Capture) == 1);
	}

	TEST_CASE("A prefab file that names a file which is not there is loaded with a warning of its package")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedContentDirectory Content;
		Content.WriteText("Prefabs/Crate.wwprefab",
			R"({"Format": "WhiteWolfPrefab", "Version": 2, "Entities": [{"Id": 1, "Components": [
				{"Id": 2, "Class": "WStaticMeshComponent", "Properties": {
					"Mesh": "Models/Gone.gltf#Meshes/0/Primitives/0"}}]}]})");
		std::string Error;

		WPrefab* const Prefab = FAssetManager::Load<WPrefab>("Prefabs/Crate.wwprefab", Error);

		INFO("Error: ", Error);
		REQUIRE(Prefab != nullptr);
		CHECK(Prefab->GetDependencies().empty());
		REQUIRE(Prefab->GetPackage() != nullptr);
		CHECK(Prefab->GetPackage()->GetWarnings() ==
			std::vector<std::string>{
				"the prefab names the asset Models/Gone.gltf#Meshes/0/Primitives/0, which cannot be "
				"loaded: the content directory has no file \"Models/Gone.gltf\""});
		CHECK(CountLoggedProblems(Capture) == 1);
	}

	TEST_CASE("A prefab file that is not a prefab's is refused with the sentence of the load and the reason")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedContentDirectory Content;
		Content.WriteText("Prefabs/Entities.wwprefab",
			R"({"Format": "WhiteWolfEntities", "Version": 2, "Entities": [{"Id": 1, "Components": []}]})");
		Content.WriteText("Prefabs/Broken.wwprefab", "{\"Format\": ");
		Content.WriteText("Prefabs/TwoRoots.wwprefab",
			R"({"Format": "WhiteWolfPrefab", "Version": 2, "Entities": [
				{"Id": 1, "Components": []}, {"Id": 2, "Components": []}]})");
		std::string Error;

		CHECK(FAssetManager::Load("Prefabs/Entities.wwprefab", Error) == nullptr);
		CHECK(Error ==
			"the prefab \"Prefabs/Entities.wwprefab\" cannot be read: this is not a prefab: \"Format\" must "
			"be \"WhiteWolfPrefab\"");
		CHECK(FAssetManager::Load("Prefabs/Broken.wwprefab", Error) == nullptr);
		CHECK(Error.starts_with("the prefab \"Prefabs/Broken.wwprefab\" cannot be read: it is not valid JSON: "));
		CHECK(FAssetManager::Load("Prefabs/TwoRoots.wwprefab", Error) == nullptr);
		CHECK(Error ==
			"the prefab \"Prefabs/TwoRoots.wwprefab\" cannot be read: the prefab has more than one entity "
			"without a \"Parent\", 1 and 2: it has one root, which everything else is below");
		CHECK(FAssetManager::FindLoadedPackage("Prefabs/Entities.wwprefab") == nullptr);
		CHECK(FAssetManager::FindLoadedPackage("Prefabs/TwoRoots.wwprefab") == nullptr);
		CHECK(CountLoggedProblems(Capture) == 0);
	}

	TEST_CASE("A prefab file is loaded only under the spelling that its directory gives it")
	{
		const FScopedSceneTest SceneTest;
		const FScopedContentDirectory Content;
		Content.WriteText("Prefabs/Crate.wwprefab",
			R"({"Format": "WhiteWolfPrefab", "Version": 2, "Entities": [{"Id": 1, "Components": []}]})");
		// Whether the file system takes one spelling for another is asked of the directory, so that the test holds on
		// every file system.
		std::error_code ErrorCode;
		const bool bIgnoresCapitals =
			std::filesystem::exists(Content.GetPath() / "Prefabs" / "crate.wwprefab", ErrorCode);
		CAPTURE(bIgnoresCapitals);
		std::string Error;

		CHECK(FAssetManager::Load("Prefabs/crate.wwprefab", Error) == nullptr);

		CHECK(Error ==
			(bIgnoresCapitals ? std::string("the content directory has no file \"Prefabs/crate.wwprefab\", "
											"only one whose name is spelt differently")
							  : std::string("the content directory has no file \"Prefabs/crate.wwprefab\"")));
		WPrefab* const Prefab = FAssetManager::Load<WPrefab>("Prefabs/Crate.wwprefab", Error);
		INFO("Error: ", Error);
		CHECK(Prefab != nullptr);
	}
}
