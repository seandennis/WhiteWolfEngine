#include "Scripting/Script.h"

#include "Input/Key.h"
#include "Object/Class.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "Scene/TestSceneObjects.h"
#include "Scripting/TestScripts.h"

#include <doctest/doctest.h>

#include <string>
#include <vector>

// What all scripts have in common (D-134): a component that ticks, of a class that derives from WScript.

TEST_SUITE("WScript")
{
	TEST_CASE("A script ticks in every frame of a game, and a script whose constructor turns ticking off does not")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WEntity* const Entity = Scene->CreateEntity("Player");
		REQUIRE(Entity != nullptr);
		WTestScript* const Script = Entity->AddComponent<WTestScript>();
		WTestQuietScript* const Quiet = Entity->AddComponent<WTestQuietScript>();
		REQUIRE(Script != nullptr);
		REQUIRE(Quiet != nullptr);

		Scene->BeginPlay();
		for (int32 Frame = 0; Frame < 3; ++Frame)
		{
			Scene->StepFrame();
		}
		CHECK(Script->TickCount == 3);
		CHECK(Quiet->TickCount == 0);
		Scene->EndPlay();
	}

	TEST_CASE("WScript itself is a class of component that is not abstract and that an entity can be given")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		const WClass* const Class = WScript::StaticClass();
		CHECK(Class->IsChildOf(WComponent::StaticClass()));
		CHECK_FALSE(Class->IsAbstract());
		WEntity* const Entity = Scene->CreateEntity("Player");
		REQUIRE(Entity != nullptr);
		CHECK(Entity->AddComponent<WScript>() != nullptr);
	}

	TEST_CASE("A script's key is saved by its name and loaded again, and Unknown stands for none")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WEntity* const Entity = Scene->CreateEntity("Player");
		REQUIRE(Entity != nullptr);
		WTestScript* const Jumping = Entity->AddComponent<WTestScript>();
		WTestScript* const Without = Entity->AddComponent<WTestScript>();
		REQUIRE(Jumping != nullptr);
		REQUIRE(Without != nullptr);
		Jumping->JumpKey = EKey::Enter;
		Without->JumpKey = EKey::Unknown;

		const std::string Text = FSceneSerializer::SaveToText(*Scene.Get());
		CHECK(Text.find("\"JumpKey\": \"Enter\"") != std::string::npos);
		CHECK(Text.find("\"JumpKey\": \"Unknown\"") != std::string::npos);
		std::string Error;
		std::vector<std::string> Warnings;
		WScene* const Loaded = FSceneSerializer::LoadFromText(Text, Error, &Warnings);
		REQUIRE(Loaded != nullptr);
		const std::vector<WTestScript*> Scripts = Loaded->GetComponents<WTestScript>();
		REQUIRE(Scripts.size() == 2);
		CHECK(Scripts[0]->JumpKey == EKey::Enter);
		CHECK(Scripts[1]->JumpKey == EKey::Unknown);
		CHECK(Warnings.empty());
		Loaded->Destroy();
	}
}
