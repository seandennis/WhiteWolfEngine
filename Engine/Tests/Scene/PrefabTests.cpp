#include "Scene/Prefab.h"

#include "Assets/AssetManager.h"
#include "Assets/TestAssets.h"
#include "Json/JsonReader.h"
#include "Json/JsonValue.h"
#include "Json/JsonWriter.h"
#include "Math/Quat.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Object/ObjectGlobals.h"
#include "Object/ObjectPtr.h"
#include "Reflection/PropertyValueTraits.h"
#include "Rendering/Material.h"
#include "Rendering/StaticMesh.h"
#include "Rendering/StaticMeshComponent.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "Scene/TestSceneObjects.h"
#include "TestSupport/ScopedLogCapture.h"

#include <doctest/doctest.h>

#include <cmath>
#include <ostream>
#include <string>
#include <string_view>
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
