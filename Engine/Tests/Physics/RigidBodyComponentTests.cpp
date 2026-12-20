#include "Physics/RigidBodyComponent.h"

#include "Math/Vector.h"
#include "Object/Class.h"
#include "Physics/BodyMotion.h"
#include "Physics/TestPhysics.h"
#include "Reflection/Function.h"
#include "Reflection/FunctionFlags.h"
#include "Reflection/Property.h"
#include "Reflection/PropertyFlags.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "Scene/TestSceneObjects.h"
#include "TestSupport/ScopedLogCapture.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <format>
#include <initializer_list>
#include <limits>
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

	TEST_CASE("Scripts push a rigid body and set its velocities, and read its velocities without changing anything")
	{
		const WClass* const Class = WRigidBodyComponent::StaticClass();

		for (const std::string_view Name : {"AddForce", "AddImpulse", "SetLinearVelocity", "SetAngularVelocity"})
		{
			CAPTURE(Name);
			const FFunction* const Function = Class->FindFunction(Name);
			REQUIRE(Function != nullptr);
			CHECK(Function->GetCategory() == "Physics");
			CHECK(Function->HasAnyFlags(EFunctionFlags::BlueprintCallable));
			CHECK_FALSE(Function->HasAnyFlags(EFunctionFlags::BlueprintPure | EFunctionFlags::Const));
			REQUIRE(Function->GetParameters().size() == 1);
			CHECK(Function->GetParameters().front()->GetTypeName() == "FVector3f");
		}
		for (const std::string_view Name : {"GetLinearVelocity", "GetAngularVelocity"})
		{
			CAPTURE(Name);
			const FFunction* const Function = Class->FindFunction(Name);
			REQUIRE(Function != nullptr);
			CHECK(Function->GetCategory() == "Physics");
			// Each flag on its own: HasAnyFlags of both would pass with either.
			CHECK(Function->HasAnyFlags(EFunctionFlags::BlueprintPure));
			CHECK(Function->HasAnyFlags(EFunctionFlags::Const));
			CHECK(Function->GetParameters().empty());
			REQUIRE(Function->GetReturnProperty() != nullptr);
			CHECK(Function->GetReturnProperty()->GetTypeName() == "FVector3f");
		}
	}

	TEST_CASE("A velocity set through reflection outside a game is said back")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WRigidBodyComponent* const Body = Scene->CreateEntity("Crate")->AddComponent<WRigidBodyComponent>();
		REQUIRE(Body != nullptr);
		const WClass* const Class = WRigidBodyComponent::StaticClass();

		FVector3f Velocity(1.0f, -2.0f, 0.5f);
		const std::array<void*, 1> Arguments{&Velocity};
		Class->FindFunction("SetLinearVelocity")->Invoke(Body, Arguments, nullptr);
		FVector3f Said(0.0f);
		Class->FindFunction("GetLinearVelocity")->Invoke(Body, {}, &Said);

		CHECK(Said == Velocity);
		CHECK(Body->GetAngularVelocity() == FVector3f(0.0f));
	}

	TEST_CASE("A vector that is not finite is refused with a warning, and what the rigid body says stays as it was")
	{
		const FScopedLogCapture Capture;
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WRigidBodyComponent* const Body = Scene->CreateEntity("Crate")->AddComponent<WRigidBodyComponent>();
		REQUIRE(Body != nullptr);
		Body->SetLinearVelocity(FVector3f(0.0f, 3.0f, 0.0f));

		Body->SetLinearVelocity(FVector3f(std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f));
		Body->SetAngularVelocity(FVector3f(0.0f, 0.0f, std::numeric_limits<float>::infinity()));

		CHECK(Body->GetLinearVelocity() == FVector3f(0.0f, 3.0f, 0.0f));
		CHECK(Body->GetAngularVelocity() == FVector3f(0.0f));
		const std::string Name = std::format("Entity 'Crate', WRigidBodyComponent {}", Body->GetId());
		CHECK(GetPhysicsWarnings(Capture) ==
			std::vector<std::string>{
				Name + ": SetLinearVelocity was given (nan, 0, 0), which is not finite, and does nothing.",
				Name + ": SetAngularVelocity was given (0, 0, inf), which is not finite, and does nothing."});
	}
}
