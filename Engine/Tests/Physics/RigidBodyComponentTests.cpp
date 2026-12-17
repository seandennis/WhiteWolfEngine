#include "Physics/RigidBodyComponent.h"

#include "Object/Class.h"
#include "Physics/BodyMotion.h"
#include "Reflection/Property.h"
#include "Reflection/PropertyFlags.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "Scene/TestSceneObjects.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

TEST_SUITE("WRigidBodyComponent")
{
	TEST_CASE("A new rigid body is dynamic and weighs one kilogram")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;

		const WRigidBodyComponent* const Body = Scene->CreateEntity("Crate")->AddComponent<WRigidBodyComponent>();

		REQUIRE(Body != nullptr);
		CHECK(Body->Motion == EBodyMotion::Dynamic);
		CHECK(Body->Mass == 1.0f);
	}

	TEST_CASE("A rigid body is saved and loaded with its scene, its motion by the name of its value")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WRigidBodyComponent* const Body = Scene->CreateEntity("Lift")->AddComponent<WRigidBodyComponent>();
		Body->Motion = EBodyMotion::Kinematic;
		Body->Mass = 250.5f;

		const std::string Text = FSceneSerializer::SaveToText(*Scene.Get());
		std::string Error;
		WScene* const Loaded = FSceneSerializer::LoadFromText(Text, Error);

		INFO("Error: ", Error);
		CHECK(Text.find(R"("Motion": "Kinematic")") != std::string::npos);
		REQUIRE(Loaded != nullptr);
		REQUIRE(Loaded->GetRootEntities().size() == 1);
		const WRigidBodyComponent* const LoadedBody =
			Loaded->GetRootEntities().front()->FindComponent<WRigidBodyComponent>();
		REQUIRE(LoadedBody != nullptr);
		CHECK(LoadedBody->Motion == EBodyMotion::Kinematic);
		CHECK(LoadedBody->Mass == 250.5f);
	}

	TEST_CASE("Motion and Mass are physics that scripts read and write, and Motion names its three values")
	{
		const WClass* const Class = WRigidBodyComponent::StaticClass();
		REQUIRE(Class->GetOwnProperties().size() == 2);

		for (const std::string_view Name : {"Motion", "Mass"})
		{
			CAPTURE(Name);
			const FProperty* const Property = Class->FindProperty(Name);
			REQUIRE(Property != nullptr);
			CHECK(Property->GetCategory() == "Physics");
			CHECK(Property->HasAnyFlags(EPropertyFlags::BlueprintReadWrite));
			CHECK_FALSE(Property->HasAnyFlags(EPropertyFlags::BlueprintReadOnly | EPropertyFlags::Transient));
		}

		const FProperty* const Motion = Class->FindProperty("Motion");
		CHECK(Motion->GetTypeName() == "EBodyMotion");
		const std::vector<std::string_view> MotionNames = {"Static", "Dynamic", "Kinematic"};
		CHECK(std::ranges::equal(Motion->GetValueNames(), MotionNames));
	}
}
