#include "Json/JsonValue.h"
#include "Logging/LogMessage.h"
#include "Logging/LogVerbosity.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Math/WorldSector.h"
#include "Object/Class.h"
#include "Object/ObjectGlobals.h"
#include "Object/ObjectPtr.h"
#include "Physics/BoxColliderComponent.h"
#include "Reflection/Function.h"
#include "Reflection/FunctionFlags.h"
#include "Scene/Component.h"
#include "Scene/Entity.h"
#include "Scene/Prefab.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "Scene/TestSceneObjects.h"
#include "Scene/TransformRule.h"
#include "Scripting/TestScripts.h"
#include "TestSupport/ScopedLogCapture.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The scripting API (D-134): what a script does through the reflected functions of the scene, its entities and their
// components, called here as a node of a script calls them, through FFunction::Invoke, which takes every object
// argument as a TObjectPtr.

namespace
{
	/** Returns a reflected function of a class, which the test requires to be there. */
	const FFunction& FindApiFunction(const WClass* Class, std::string_view Name)
	{
		const FFunction* const Function = Class->FindFunction(Name);
		REQUIRE_MESSAGE(Function != nullptr, Name);
		return *Function;
	}

	/** Returns the texts of the warnings to LogScene that a capture holds, oldest first. */
	std::vector<std::string> GetSceneWarnings(const FScopedLogCapture& Capture)
	{
		std::vector<std::string> Warnings;
		for (const FLogMessage& Message : Capture.GetMessages())
		{
			if (Message.Category == "LogScene" && Message.Verbosity == ELogVerbosity::Warning)
			{
				Warnings.push_back(Message.Text);
			}
		}
		return Warnings;
	}

	/**
	 * Calls WScene::CreateEntity by reflection, as a script does, with a parent that the caller has stored: a copy of
	 * the reference made here would store null for a parent that has been destroyed.
	 */
	WEntity* CreateEntityWithStoredParent(WScene& Scene, std::string Name, TObjectPtr<WEntity>& Parent)
	{
		const std::array<void*, 2> Arguments{&Name, &Parent};
		TObjectPtr<WEntity> Made;
		FindApiFunction(WScene::StaticClass(), "CreateEntity").Invoke(&Scene, Arguments, &Made);
		return Made.Get();
	}

	/** Calls WScene::CreateEntity by reflection, as a script does. */
	WEntity* CreateEntityByReflection(WScene& Scene, std::string Name, WEntity* Parent)
	{
		TObjectPtr<WEntity> Stored = Parent;
		return CreateEntityWithStoredParent(Scene, std::move(Name), Stored);
	}

	/** Calls WScene::DestroyEntity by reflection with an argument that the caller has stored. */
	void DestroyEntityByReflection(WScene& Scene, TObjectPtr<WEntity>& Entity)
	{
		const std::array<void*, 1> Arguments{&Entity};
		FindApiFunction(WScene::StaticClass(), "DestroyEntity").Invoke(&Scene, Arguments, nullptr);
	}

	/** Calls WEntity::AddComponentOfClass by reflection. */
	WComponent* AddComponentByReflection(WEntity& Entity, std::string ClassName)
	{
		const std::array<void*, 1> Arguments{&ClassName};
		TObjectPtr<WComponent> Added;
		FindApiFunction(WEntity::StaticClass(), "AddComponentOfClass").Invoke(&Entity, Arguments, &Added);
		return Added.Get();
	}

	/** Calls WEntity::GetComponentOfClass by reflection. */
	WComponent* GetComponentByReflection(WEntity& Entity, std::string ClassName)
	{
		const std::array<void*, 1> Arguments{&ClassName};
		TObjectPtr<WComponent> Found;
		FindApiFunction(WEntity::StaticClass(), "GetComponentOfClass").Invoke(&Entity, Arguments, &Found);
		return Found.Get();
	}

	/** A function of the scripting API, with the category and the kind that it has. */
	struct FApiFunction
	{
		const WClass* Class;
		std::string_view Name;
		std::string_view Category;
		bool bIsPure;
	};
}

TEST_SUITE("Scripting API")
{
	TEST_CASE(
		"The functions of the scripting API are reflected in their categories, pure where they change nothing and "
		"log nothing")
	{
		const WClass* const Scene = WScene::StaticClass();
		const WClass* const Entity = WEntity::StaticClass();
		const WClass* const Component = WComponent::StaticClass();
		// Every reflected function of the three classes, each with its category and whether it is pure.
		const std::vector<FApiFunction> Functions{
			{Scene, "GetName", "Scene", true},
			{Scene, "SetName", "Scene", false},
			{Scene, "CreateEntity", "Scene", false},
			{Scene, "DestroyEntity", "Scene", false},
			{Scene, "SpawnPrefab", "Scene", false},
			{Scene, "FindEntityByName", "Scene", true},
			{Scene, "FindEntityById", "Scene", true},
			{Scene, "FindComponentById", "Scene", true},
			{Scene, "IsPlaying", "Scene", true},
			{Scene, "GetFrameSeconds", "Scene", true},
			{Scene, "GetPlayedSeconds", "Scene", true},
			{Scene, "GetPlayedFrameCount", "Scene", true},
			{Scene, "FindGameCamera", "Camera", true},
			{Scene, "GetWorldOrigin", "World", true},
			{Scene, "SetWorldOrigin", "World", false},
			{Scene, "GetOriginRebaseDistance", "World", true},
			{Scene, "SetOriginRebaseDistance", "World", false},
			{Scene, "IsKeyDown", "Input", true},
			{Scene, "WasKeyPressed", "Input", true},
			{Scene, "WasKeyReleased", "Input", true},
			{Scene, "IsMouseButtonDown", "Input", true},
			{Scene, "WasMouseButtonPressed", "Input", true},
			{Scene, "WasMouseButtonReleased", "Input", true},
			{Scene, "GetMouseMovement", "Input", true},
			{Scene, "GetScroll", "Input", true},
			{Scene, "RayCastPhysics", "Physics", false},
			{Entity, "GetName", "Entity", true},
			{Entity, "SetName", "Entity", false},
			{Entity, "GetId", "Entity", true},
			{Entity, "GetScene", "Entity", true},
			{Entity, "AddComponentOfClass", "Component", false},
			{Entity, "GetComponentOfClass", "Component", false},
			{Entity, "GetComponents", "Component", true},
			{Entity, "RemoveComponent", "Component", false},
			{Entity, "GetParent", "Hierarchy", true},
			{Entity, "GetChildren", "Hierarchy", true},
			{Entity, "SetParent", "Hierarchy", false},
			{Entity, "GetRelativeTransform", "Transform", true},
			{Entity, "SetRelativeTransform", "Transform", false},
			{Entity, "GetWorldTransform", "Transform", true},
			{Entity, "SetWorldTransform", "Transform", false},
			{Entity, "GetWorldLocation", "Transform", true},
			{Entity, "SetWorldLocation", "Transform", false},
			{Entity, "GetAbsoluteLocation", "World", true},
			{Entity, "SetAbsoluteLocation", "World", false},
			{Component, "GetOwner", "Component", true},
			{Component, "GetScene", "Component", true},
			{Component, "GetId", "Component", true},
			{Component, "DestroyComponent", "Component", false},
		};
		for (const FApiFunction& Expected : Functions)
		{
			CAPTURE(Expected.Name);
			const FFunction& Function = FindApiFunction(Expected.Class, Expected.Name);
			CHECK(Function.GetCategory() == Expected.Category);
			CHECK(Function.HasAnyFlags(EFunctionFlags::BlueprintPure) == Expected.bIsPure);
			CHECK(Function.HasAnyFlags(EFunctionFlags::BlueprintCallable) == !Expected.bIsPure);
		}

		// And the table is whole: a function that one of the classes gains is a row of it, or this fails.
		for (const WClass* const Class : {Scene, Entity, Component})
		{
			for (const std::unique_ptr<FFunction>& Function : Class->GetOwnFunctions())
			{
				const std::string_view Name = Function->GetName();
				CAPTURE(Name);
				const bool bIsInTable = std::any_of(Functions.begin(),
					Functions.end(),
					[Class, Name](const FApiFunction& Row) { return Row.Class == Class && Row.Name == Name; });
				CHECK(bIsInTable);
			}
		}
	}

	TEST_CASE("A script makes entities, finds them by name and destroys them with everything below them")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Scene;

		WEntity* const Door = CreateEntityByReflection(*Scene.Get(), "Door", nullptr);
		REQUIRE(Door != nullptr);
		CHECK(Door->GetName() == "Door");
		CHECK(Door->GetParent() == nullptr);
		WEntity* const Handle = CreateEntityByReflection(*Scene.Get(), "Handle", Door);
		REQUIRE(Handle != nullptr);
		CHECK(Handle->GetParent() == Door);

		std::string Name = "Handle";
		TObjectPtr<WEntity> Found;
		const std::array<void*, 1> FindArguments{&Name};
		FindApiFunction(WScene::StaticClass(), "FindEntityByName").Invoke(Scene.Get(), FindArguments, &Found);
		CHECK(Found.Get() == Handle);

		std::vector<TObjectPtr<WEntity>> Children;
		FindApiFunction(WEntity::StaticClass(), "GetChildren").Invoke(Door, {}, &Children);
		REQUIRE(Children.size() == 1);
		CHECK(Children[0].Get() == Handle);

		TObjectPtr<WEntity> Destroyed = Door;
		DestroyEntityByReflection(*Scene.Get(), Destroyed);
		CHECK_FALSE(IsValid(Door));
		CHECK_FALSE(IsValid(Handle));
		CHECK(Scene->FindEntityByName("Handle") == nullptr);
		CHECK(Scene->GetRootEntities().empty());
		CHECK(GetSceneWarnings(Capture).empty());
	}

	TEST_CASE("DestroyEntity refuses null, an entity that has been destroyed and one of another scene, each with its "
			  "own sentence")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		Scene->SetName("Level");
		const FScopedTestScene OtherScene;
		OtherScene->SetName("Other");
		WEntity* const Victim = Scene->CreateEntity("Victim");
		WEntity* const Stranger = OtherScene->CreateEntity("Stranger");
		WEntity* const Bystander = Scene->CreateEntity("Bystander");
		REQUIRE(Victim != nullptr);
		REQUIRE(Stranger != nullptr);
		REQUIRE(Bystander != nullptr);

		const FScopedLogCapture Capture;
		TObjectPtr<WEntity> None;
		DestroyEntityByReflection(*Scene.Get(), None);
		// Stored before the entity was destroyed, so that the call is given the destroyed entity and not null.
		TObjectPtr<WEntity> Gone = Victim;
		Victim->Destroy();
		DestroyEntityByReflection(*Scene.Get(), Gone);
		TObjectPtr<WEntity> Foreign = Stranger;
		DestroyEntityByReflection(*Scene.Get(), Foreign);

		CHECK(IsValid(Stranger));
		CHECK(IsValid(Bystander));
		CHECK(Scene->GetRootEntities().size() == 1);
		const std::vector<std::string> Warnings = GetSceneWarnings(Capture);
		REQUIRE(Warnings.size() == 3);
		CHECK(Warnings[0] == "DestroyEntity: scene 'Level' was given no entity to destroy");
		CHECK(Warnings[1] ==
			"DestroyEntity: entity 'Victim' has been destroyed already, and scene 'Level' destroys "
			"nothing");
		CHECK(Warnings[2] ==
			"DestroyEntity: entity 'Stranger' is not in scene 'Level', which destroys only its own "
			"entities");
	}

	TEST_CASE(
		"SpawnPrefab puts a copy of the prefab below the parent that it is given, and gives null for no prefab, with "
		"a warning")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Source;
		WEntity* const Crate = Source->CreateEntity("Crate");
		Source->CreateEntity("Lid", Crate);
		FJsonValue Document;
		std::string Error;
		REQUIRE(FSceneSerializer::SavePrefabToJson(*Crate, Document, Error));
		WPrefab* const Made = NewObject<WPrefab>();
		REQUIRE(Made->SetDocument(Document, Error));
		const FScopedTestScene Scene;
		Scene->SetName("Level");
		WEntity* const Shelf = Scene->CreateEntity("Shelf");
		REQUIRE(Shelf != nullptr);
		const FFunction& SpawnPrefab = FindApiFunction(WScene::StaticClass(), "SpawnPrefab");

		const FScopedLogCapture Capture;
		TObjectPtr<WPrefab> Given = Made;
		FTransform Transform;
		Transform.Location = FVector(1.0, 2.0, 3.0);
		TObjectPtr<WEntity> Parent = Shelf;
		const std::array<void*, 3> Arguments{&Given, &Transform, &Parent};
		TObjectPtr<WEntity> Spawned;
		SpawnPrefab.Invoke(Scene.Get(), Arguments, &Spawned);

		REQUIRE(Spawned != nullptr);
		CHECK(Spawned->GetName() == "Crate");
		CHECK(Spawned->GetParent() == Shelf);
		CHECK(Spawned->GetRelativeTransform().Location == FVector(1.0, 2.0, 3.0));
		REQUIRE(Spawned->GetChildren().size() == 1);
		CHECK(Spawned->GetChildren()[0]->GetName() == "Lid");
		CHECK(GetSceneWarnings(Capture).empty());

		TObjectPtr<WPrefab> None;
		const std::array<void*, 3> NoneArguments{&None, &Transform, &Parent};
		TObjectPtr<WEntity> NotSpawned = Shelf;
		SpawnPrefab.Invoke(Scene.Get(), NoneArguments, &NotSpawned);

		CHECK(NotSpawned == nullptr);
		CHECK(Shelf->GetChildren().size() == 1);
		const std::vector<std::string> Warnings = GetSceneWarnings(Capture);
		REQUIRE(Warnings.size() == 1);
		CHECK(Warnings[0] == "SpawnPrefab: scene 'Level' was given no prefab to spawn");
	}

	TEST_CASE("A parent destroyed before CreateEntity is refused where its reference was stored before, and is null, "
			  "for an entity at the root, where it was stored after")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WEntity* const Parent = Scene->CreateEntity("Parent");
		REQUIRE(Parent != nullptr);

		SUBCASE("Stored before")
		{
			TObjectPtr<WEntity> Stored = Parent;
			Parent->Destroy();
			const FScopedLogCapture Capture;
			CHECK(CreateEntityWithStoredParent(*Scene.Get(), "Child", Stored) == nullptr);
			const std::vector<std::string> Warnings = GetSceneWarnings(Capture);
			REQUIRE(Warnings.size() == 1);
			CHECK(Warnings[0] == "CreateEntity: the parent given for entity 'Child' has been destroyed");
			CHECK(Scene->GetRootEntities().empty());
		}
		SUBCASE("Stored after")
		{
			Parent->Destroy();
			TObjectPtr<WEntity> Stored = Parent;
			CHECK(Stored.Get() == nullptr);
			const FScopedLogCapture Capture;
			WEntity* const Child = CreateEntityWithStoredParent(*Scene.Get(), "Child", Stored);
			REQUIRE(Child != nullptr);
			CHECK(Child->GetParent() == nullptr);
			REQUIRE(Scene->GetRootEntities().size() == 1);
			CHECK(Scene->GetRootEntities()[0].Get() == Child);
			CHECK(GetSceneWarnings(Capture).empty());
		}
	}

	TEST_CASE(
		"SetParent by reflection keeps the place in the world or the relative transform, and refuses a descendant")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WEntity* const Parent = Scene->CreateEntity("Parent");
		WEntity* const Child = Scene->CreateEntity("Child");
		REQUIRE(Parent != nullptr);
		REQUIRE(Child != nullptr);
		FTransform ParentTransform;
		ParentTransform.Location = FVector(10.0, 0.0, 0.0);
		Parent->SetRelativeTransform(ParentTransform);
		FTransform ChildTransform;
		ChildTransform.Location = FVector(1.0, 2.0, 3.0);
		Child->SetRelativeTransform(ChildTransform);
		const FFunction& SetParent = FindApiFunction(WEntity::StaticClass(), "SetParent");

		TObjectPtr<WEntity> NewParent = Parent;
		ETransformRule Rule = ETransformRule::KeepWorld;
		std::array<void*, 2> Arguments{&NewParent, &Rule};
		bool bMoved = false;
		SetParent.Invoke(Child, Arguments, &bMoved);
		CHECK(bMoved);
		CHECK(Child->GetParent() == Parent);
		CHECK(Child->GetWorldLocation() == FVector(1.0, 2.0, 3.0));
		CHECK(Child->GetRelativeTransform().Location == FVector(-9.0, 2.0, 3.0));

		NewParent = nullptr;
		Rule = ETransformRule::KeepRelative;
		SetParent.Invoke(Child, Arguments, &bMoved);
		CHECK(bMoved);
		CHECK(Child->GetParent() == nullptr);
		CHECK(Child->GetWorldLocation() == FVector(-9.0, 2.0, 3.0));

		Child->SetParent(Parent);
		const FScopedLogCapture Capture;
		NewParent = Child;
		SetParent.Invoke(Parent, Arguments, &bMoved);
		CHECK_FALSE(bMoved);
		CHECK(Parent->GetParent() == nullptr);
		CHECK(GetSceneWarnings(Capture).size() == 1);
	}

	TEST_CASE("AddComponentOfClass adds a component of a class named, also a script")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Scene;
		WEntity* const Entity = Scene->CreateEntity("Player");
		REQUIRE(Entity != nullptr);

		WComponent* const Plain = AddComponentByReflection(*Entity, "WTestComponent");
		WComponent* const Script = AddComponentByReflection(*Entity, "WTestScript");
		REQUIRE(Plain != nullptr);
		REQUIRE(Script != nullptr);
		CHECK(Plain->GetClass() == WTestComponent::StaticClass());
		CHECK(Script->GetClass() == WTestScript::StaticClass());
		CHECK(Script->GetOwner() == Entity);
		REQUIRE(Entity->GetComponents().size() == 2);
		CHECK(GetSceneWarnings(Capture).empty());

		std::vector<TObjectPtr<WComponent>> Components;
		FindApiFunction(WEntity::StaticClass(), "GetComponents").Invoke(Entity, {}, &Components);
		REQUIRE(Components.size() == 2);
		CHECK(Components[0].Get() == Plain);
		CHECK(Components[1].Get() == Script);
	}

	TEST_CASE("AddComponentOfClass refuses each class that an entity cannot be given, with a sentence that names the "
			  "entity and the name")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WEntity* const Entity = Scene->CreateEntity("Player");
		REQUIRE(Entity != nullptr);
		std::string ClassName;
		std::string Expected;

		SUBCASE("A name that no class has")
		{
			ClassName = "WNoSuchComponent";
			Expected = "AddComponentOfClass: entity 'Player' is given no component, as no class is called "
					   "'WNoSuchComponent'";
		}
		SUBCASE("A class that is not a component class")
		{
			ClassName = "WEntity";
			Expected =
				"AddComponentOfClass: entity 'Player' is given no component of the class 'WEntity', which is not "
				"a component class";
		}
		SUBCASE("An abstract class")
		{
			ClassName = "WTestAbstractComponent";
			Expected = "AddComponentOfClass: entity 'Player' is given no component of the class "
					   "'WTestAbstractComponent', which is abstract";
		}
		SUBCASE("WComponent itself")
		{
			ClassName = "WComponent";
			Expected = "AddComponentOfClass: entity 'Player' is given no component of the class 'WComponent', which is "
					   "what all components have in common and holds nothing by itself";
		}
		SUBCASE("The class that stands in for missing classes")
		{
			ClassName = "WMissingComponent";
			Expected = "AddComponentOfClass: entity 'Player' is given no component of the class 'WMissingComponent', "
					   "which stands in for the components of a scene file whose class is not found";
		}

		const FScopedLogCapture Capture;
		CHECK(AddComponentByReflection(*Entity, ClassName) == nullptr);
		CHECK(Entity->GetComponents().empty());
		const std::vector<std::string> Warnings = GetSceneWarnings(Capture);
		REQUIRE(Warnings.size() == 1);
		CHECK(Warnings[0] == Expected);
	}

	TEST_CASE("AddComponentOfClass gives an entity that has been destroyed nothing, with a warning")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WEntity* const Entity = Scene->CreateEntity("Gone");
		REQUIRE(Entity != nullptr);
		Entity->Destroy();

		const FScopedLogCapture Capture;
		CHECK(AddComponentByReflection(*Entity, "WTestComponent") == nullptr);
		const std::vector<std::string> Warnings = GetSceneWarnings(Capture);
		REQUIRE(Warnings.size() == 1);
		CHECK(Warnings[0] ==
			"AddComponentOfClass: entity 'Gone' has been destroyed, and is given no component of the "
			"class 'WTestComponent'");
	}

	TEST_CASE("GetComponentOfClass finds the first component of a class or of a class derived from it, silent where "
			  "there is none")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WEntity* const Entity = Scene->CreateEntity("Crate");
		REQUIRE(Entity != nullptr);
		WTestOtherComponent* const Other = Entity->AddComponent<WTestOtherComponent>();
		WBoxColliderComponent* const Box = Entity->AddComponent<WBoxColliderComponent>();
		WTestDerivedComponent* const Derived = Entity->AddComponent<WTestDerivedComponent>();
		REQUIRE(Other != nullptr);
		REQUIRE(Box != nullptr);
		REQUIRE(Derived != nullptr);

		const FScopedLogCapture Capture;
		CHECK(GetComponentByReflection(*Entity, "WTestOtherComponent") == Other);
		CHECK(GetComponentByReflection(*Entity, "WColliderComponent") == Box);
		CHECK(GetComponentByReflection(*Entity, "WTestComponent") == Derived);
		CHECK(GetComponentByReflection(*Entity, "WComponent") == Other);
		CHECK(GetComponentByReflection(*Entity, "WTestScript") == nullptr);
		CHECK(GetComponentByReflection(*Entity, "WTestAbstractComponent") == nullptr);
		CHECK(GetSceneWarnings(Capture).empty());
	}

	TEST_CASE("GetComponentOfClass of an entity that has been destroyed is null and logs nothing")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WEntity* const Entity = Scene->CreateEntity("Gone");
		REQUIRE(Entity != nullptr);
		REQUIRE(Entity->AddComponent<WTestComponent>() != nullptr);
		Entity->Destroy();

		const FScopedLogCapture Capture;
		CHECK(GetComponentByReflection(*Entity, "WTestComponent") == nullptr);
		CHECK(GetComponentByReflection(*Entity, "WComponent") == nullptr);
		CHECK(Capture.GetMessages().empty());
	}

	TEST_CASE("A script reads and moves the world origin, and reads and puts an entity's absolute place, by reflection")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestScene Scene;
		WEntity* const Root = Scene->CreateEntity("Root");
		REQUIRE(Root != nullptr);
		FTransform Transform;
		Transform.Location = FVector(100.0, 2.0, -3.0);
		Root->SetRelativeTransform(Transform);
		const FFunction& GetWorldOrigin = FindApiFunction(WScene::StaticClass(), "GetWorldOrigin");
		const FFunction& SetWorldOrigin = FindApiFunction(WScene::StaticClass(), "SetWorldOrigin");

		FWorldSector Origin{7, 7, 7};
		GetWorldOrigin.Invoke(Scene.Get(), {}, &Origin);
		CHECK(Origin == FWorldSector{0, 0, 0});

		FWorldSector NewOrigin{1, 0, -2};
		const std::array<void*, 1> OriginArguments{&NewOrigin};
		bool bMoved = false;
		SetWorldOrigin.Invoke(Scene.Get(), OriginArguments, &bMoved);
		CHECK(bMoved);
		GetWorldOrigin.Invoke(Scene.Get(), {}, &Origin);
		CHECK(Origin == FWorldSector{1, 0, -2});
		// The root is measured from the new origin: a sector less along X and two more along Z.
		CHECK(Root->GetRelativeTransform().Location == FVector(100.0 - 1024.0, 2.0, -3.0 + 2048.0));

		FWorldSector Sector;
		FVector Location;
		const std::array<void*, 2> GetArguments{&Sector, &Location};
		bool bRead = false;
		FindApiFunction(WEntity::StaticClass(), "GetAbsoluteLocation").Invoke(Root, GetArguments, &bRead);
		CHECK(bRead);
		CHECK(Sector == FWorldSector{0, 0, 0});
		CHECK(Location == FVector(100.0, 2.0, -3.0));

		FWorldSector PutSector{2, 0, -2};
		FVector PutLocation(-12.5, 4.0, 0.25);
		const std::array<void*, 2> SetArguments{&PutSector, &PutLocation};
		bool bPut = false;
		FindApiFunction(WEntity::StaticClass(), "SetAbsoluteLocation").Invoke(Root, SetArguments, &bPut);
		CHECK(bPut);
		CHECK(Root->GetRelativeTransform().Location == FVector(1024.0 - 12.5, 4.0, 0.25));

		// The distance to rebase at, read and set, and refused below zero.
		const FFunction& GetDistance = FindApiFunction(WScene::StaticClass(), "GetOriginRebaseDistance");
		const FFunction& SetDistance = FindApiFunction(WScene::StaticClass(), "SetOriginRebaseDistance");
		double Distance = -7.0;
		GetDistance.Invoke(Scene.Get(), {}, &Distance);
		CHECK(Distance == 0.0);
		double NewDistance = 750.0;
		const std::array<void*, 1> DistanceArguments{&NewDistance};
		SetDistance.Invoke(Scene.Get(), DistanceArguments, nullptr);
		GetDistance.Invoke(Scene.Get(), {}, &Distance);
		CHECK(Distance == 750.0);
		CHECK(GetSceneWarnings(Capture).empty());

		NewDistance = -1.0;
		SetDistance.Invoke(Scene.Get(), DistanceArguments, nullptr);
		GetDistance.Invoke(Scene.Get(), {}, &Distance);
		CHECK(Distance == 750.0);
		CHECK(GetSceneWarnings(Capture).size() == 1);
	}

	TEST_CASE("GetComponentOfClass warns of a name that no class has and of a class that is no component class")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WEntity* const Entity = Scene->CreateEntity("Crate");
		REQUIRE(Entity != nullptr);
		REQUIRE(Entity->AddComponent<WTestComponent>() != nullptr);

		const FScopedLogCapture Capture;
		CHECK(GetComponentByReflection(*Entity, "WTestComponnet") == nullptr);
		CHECK(GetComponentByReflection(*Entity, "WEntity") == nullptr);
		const std::vector<std::string> Warnings = GetSceneWarnings(Capture);
		REQUIRE(Warnings.size() == 2);
		CHECK(Warnings[0] ==
			"GetComponentOfClass: entity 'Crate' was asked for a component of the class "
			"'WTestComponnet', and no class has that name");
		CHECK(Warnings[1] ==
			"GetComponentOfClass: entity 'Crate' was asked for a component of the class 'WEntity', "
			"which is not a component class");
	}

	TEST_CASE("RemoveComponent and DestroyComponent by reflection take a component off its entity")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WEntity* const Entity = Scene->CreateEntity("Player");
		WEntity* const Other = Scene->CreateEntity("Other");
		REQUIRE(Entity != nullptr);
		REQUIRE(Other != nullptr);
		WTestComponent* const Removed = Entity->AddComponent<WTestComponent>();
		WTestComponent* const Destroyed = Entity->AddComponent<WTestComponent>();
		WTestComponent* const Foreign = Other->AddComponent<WTestComponent>();
		REQUIRE(Removed != nullptr);
		REQUIRE(Destroyed != nullptr);
		REQUIRE(Foreign != nullptr);
		const FFunction& RemoveComponent = FindApiFunction(WEntity::StaticClass(), "RemoveComponent");

		const FScopedLogCapture Capture;
		TObjectPtr<WComponent> Argument = Removed;
		std::array<void*, 1> Arguments{&Argument};
		bool bRemoved = false;
		RemoveComponent.Invoke(Entity, Arguments, &bRemoved);
		CHECK(bRemoved);
		CHECK_FALSE(IsValid(Removed));
		FindApiFunction(WComponent::StaticClass(), "DestroyComponent").Invoke(Destroyed, {}, nullptr);
		CHECK_FALSE(IsValid(Destroyed));
		CHECK(Entity->GetComponents().empty());
		// Destroying it again does nothing and says nothing.
		FindApiFunction(WComponent::StaticClass(), "DestroyComponent").Invoke(Destroyed, {}, nullptr);
		CHECK(GetSceneWarnings(Capture).empty());

		Argument = Foreign;
		RemoveComponent.Invoke(Entity, Arguments, &bRemoved);
		CHECK_FALSE(bRemoved);
		CHECK(IsValid(Foreign));
		const std::vector<std::string> Warnings = GetSceneWarnings(Capture);
		REQUIRE(Warnings.size() == 1);
		CHECK(Warnings[0] ==
			std::format("RemoveComponent: component {} is not a component of entity 'Player', which "
						"removes only its own",
				Foreign->GetId()));
	}

	TEST_CASE("A script makes and destroys entities and components from its tick, and what it makes plays from the "
			  "next frame")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WEntity* const Player = Scene->CreateEntity("Player");
		WEntity* const Victim = Scene->CreateEntity("Victim");
		REQUIRE(Player != nullptr);
		REQUIRE(Victim != nullptr);
		WTestScript* const Script = Player->AddComponent<WTestScript>();
		WTestQuietScript* const Doomed = Player->AddComponent<WTestQuietScript>();
		REQUIRE(Script != nullptr);
		REQUIRE(Doomed != nullptr);
		WTestScript* Spawned = nullptr;
		Script->OnTick = [&Spawned, Doomed](WTestScript& Self)
		{
			WScene& Played = *Self.GetScene();
			if (Self.TickCount == 1)
			{
				WEntity* const Made = CreateEntityByReflection(Played, "Spawned", nullptr);
				REQUIRE(Made != nullptr);
				Spawned = Cast<WTestScript>(AddComponentByReflection(*Made, "WTestScript"));
			}
			else if (Self.TickCount == 2)
			{
				std::string Name = "Victim";
				TObjectPtr<WEntity> Found;
				const std::array<void*, 1> Arguments{&Name};
				FindApiFunction(WScene::StaticClass(), "FindEntityByName").Invoke(&Played, Arguments, &Found);
				DestroyEntityByReflection(Played, Found);
				FindApiFunction(WComponent::StaticClass(), "DestroyComponent").Invoke(Doomed, {}, nullptr);
			}
		};

		const FScopedLogCapture Capture;
		Scene->BeginPlay();
		Scene->StepFrame();
		REQUIRE(Spawned != nullptr);
		CHECK_FALSE(Spawned->HasBegunPlay());
		CHECK(Spawned->TickCount == 0);
		Scene->StepFrame();
		CHECK(Spawned->HasBegunPlay());
		CHECK(Spawned->TickCount == 1);
		CHECK_FALSE(IsValid(Victim));
		CHECK_FALSE(IsValid(Doomed));
		REQUIRE(Player->GetComponents().size() == 1);
		Scene->StepFrame();
		CHECK(Script->TickCount == 3);
		CHECK(Spawned->TickCount == 2);
		Scene->EndPlay();
		CHECK(GetSceneWarnings(Capture).empty());
	}

	TEST_CASE("A script reads the time of its game through the scene, by reflection")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		const auto Read = [&Scene](std::string_view Name, auto& OutValue)
		{
			FindApiFunction(WScene::StaticClass(), Name).Invoke(Scene.Get(), {}, &OutValue);
		};
		bool bIsPlaying = true;
		double FrameSeconds = 0.0;
		double PlayedSeconds = -1.0;
		int64 PlayedFrames = -1;

		Read("IsPlaying", bIsPlaying);
		CHECK_FALSE(bIsPlaying);
		Scene->BeginPlay(0.25);
		Scene->StepFrame();
		Scene->StepFrame();
		Scene->StepFrame();
		Read("IsPlaying", bIsPlaying);
		Read("GetFrameSeconds", FrameSeconds);
		Read("GetPlayedSeconds", PlayedSeconds);
		Read("GetPlayedFrameCount", PlayedFrames);
		CHECK(bIsPlaying);
		CHECK(FrameSeconds == 0.25);
		CHECK(PlayedSeconds == 0.75);
		CHECK(PlayedFrames == 3);
		Scene->EndPlay();
		Read("IsPlaying", bIsPlaying);
		CHECK_FALSE(bIsPlaying);
	}
}
