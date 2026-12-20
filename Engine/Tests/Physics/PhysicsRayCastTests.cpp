#include "Scene/Scene.h"

#include "Logging/LogMessage.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Object/Class.h"
#include "Object/ObjectPtr.h"
#include "Physics/BodyMotion.h"
#include "Physics/PhysicsRayHit.h"
#include "Physics/RigidBodyComponent.h"
#include "Physics/TestPhysics.h"
#include "Reflection/Function.h"
#include "Reflection/Property.h"
#include "Scene/EndPlayReason.h"
#include "Scene/Entity.h"
#include "Scene/PlayServices.h"
#include "Scene/TestSceneObjects.h"
#include "TestSupport/FatalErrorException.h"
#include "TestSupport/ScopedLogCapture.h"

#include <doctest/doctest.h>

#include <array>
#include <cstddef>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace
{
	/** The length of a frame in these tests: a quarter of a second. */
	constexpr double QuarterSecond = 0.25;

	/** The calls of the tests' physics scenes, in order. */
	using FCalls = std::vector<std::string>;

	/** Where the outputs of a ray cast are put before it, so that a test sees whether the cast changed them. */
	const FVector UntouchedPoint(7.0, 7.0, 7.0);
	const FVector3f UntouchedNormal(0.0f, 0.0f, 1.0f);

	/** Returns what a game is given to have the tests' recording physics (WTestPhysicsBackend). */
	FPlayServices MakeTestPhysics()
	{
		FPlayServices Services;
		Services.PhysicsBackend = WTestPhysicsBackend::StaticClass();
		return Services;
	}

	/** Creates an entity at a place with a rigid body of a motion. */
	WEntity* CreateBody(WScene& Scene, const std::string& Name, const FVector& Location, EBodyMotion Motion)
	{
		WEntity* const Entity = Scene.CreateEntity(Name);
		REQUIRE(Entity != nullptr);
		FTransform Transform = Entity->GetRelativeTransform();
		Transform.Location = Location;
		Entity->SetRelativeTransform(Transform);
		WRigidBodyComponent* const RigidBody = Entity->AddComponent<WRigidBodyComponent>();
		REQUIRE(RigidBody != nullptr);
		RigidBody->Motion = Motion;
		return Entity;
	}

	/** Returns a ray hit of a body, by its number, at a point measured from the physics origin. */
	FPhysicsRayHit MakeRayHit(int64 Body, const FVector& Point, const FVector3f& Normal, double Distance)
	{
		FPhysicsRayHit Hit;
		Hit.Body = Body;
		Hit.Point = Point;
		Hit.Normal = Normal;
		Hit.Distance = Distance;
		return Hit;
	}

	/** Returns true if the last message that was logged mentions Text: the message of a fatal error a test caught. */
	bool LastMessageMentions(const FScopedLogCapture& Capture, std::string_view Text)
	{
		const std::vector<FLogMessage> Messages = Capture.GetMessages();
		return !Messages.empty() && Messages.back().Text.find(Text) != std::string::npos;
	}

	/** What a ray cast gave: whether it met a body, and its outputs, which it was given with untouched values. */
	struct FRayCastResult
	{
		bool bHit = false;
		WEntity* Entity = nullptr;
		FVector Point = FVector(0.0);
		FVector3f Normal = FVector3f(0.0f);
	};

	/** A test of the ray casts of a game: the log, the record of the physics and a scene called Level. */
	struct FRayCastTest
	{
		const FScopedLogCapture Capture;
		const FScopedSceneTest SceneTest;
		const FScopedPhysicsRecord Record;
		const FScopedTestScene Scene;

		/** The entity that the outputs of a ray cast are given before it. */
		WEntity* const Untouched = Scene->CreateEntity("Untouched");

		FRayCastTest()
		{
			Scene->SetName("Level");
			REQUIRE(Untouched != nullptr);
		}

		/** Begins the game of the scene in frames of a quarter of a second, with the tests' recording physics. */
		void BeginPlay() const
		{
			Scene->BeginPlay(QuarterSecond, MakeTestPhysics());
		}

		/** Casts a ray through the physics of the scene, with outputs that hold the untouched values. */
		FRayCastResult Cast(const FVector& Start, const FVector3f& Direction, double MaxDistance) const
		{
			TObjectPtr<WEntity> Entity = Untouched;
			FRayCastResult Result;
			Result.Point = UntouchedPoint;
			Result.Normal = UntouchedNormal;
			Result.bHit = Scene->RayCastPhysics(Start, Direction, MaxDistance, Entity, Result.Point, Result.Normal);
			Result.Entity = Entity;
			return Result;
		}

		/** Checks that a ray cast met nothing and left its outputs as they were. */
		void CheckMissed(const FRayCastResult& Result) const
		{
			CHECK_FALSE(Result.bHit);
			CHECK(Result.Entity == Untouched);
			CHECK(Result.Point == UntouchedPoint);
			CHECK(Result.Normal == UntouchedNormal);
		}
	};
}

TEST_SUITE("WScene RayCastPhysics")
{
	TEST_CASE("A start too far from the physics origin to be measured from it meets nothing, and is warned about")
	{
		const FRayCastTest Test;
		CreateBody(*Test.Scene.Get(), "West", FVector(-1.0e308, 0.0, 0.0), EBodyMotion::Static);
		Test.BeginPlay();
		Test.Scene->StepFrame();
		FTestPhysicsRecord& Physics = FTestPhysicsRecord::Get();
		Physics.RayHit = MakeRayHit(1, FVector(0.0), FVector3f(1.0f, 0.0f, 0.0f), 1.0);
		Physics.Calls.clear();

		// A finite start, which measured from the origin at -1e308 metres is further than double precision holds.
		const FRayCastResult Result = Test.Cast(FVector(1.0e308, 0.0, 0.0), FVector3f(-1.0f, 0.0f, 0.0f), 5.0);

		Test.CheckMissed(Result);
		CHECK(Physics.FindCalls({"RayCast"}).empty());
		CHECK(GetPhysicsWarnings(Test.Capture) ==
			std::vector<std::string>{"Scene 'Level': RayCastPhysics was given the start (1e+308, 0, 0), which is too "
									 "far from the bodies of the game to be measured from them, and meets nothing."});
	}

	TEST_CASE("RayCastPhysics gives the entity, the place in the world and the normal of what the backend's ray met")
	{
		const FRayCastTest Test;
		// The origin of the physics is (100000000, 6, -20), where the first body is made, rounded: a hundred thousand
		// kilometres out, where single precision would not keep the quarter of a metre.
		CreateBody(*Test.Scene.Get(), "Crate", FVector(100000000.3, 5.6, -20.2), EBodyMotion::Dynamic);
		WEntity* const Floor =
			CreateBody(*Test.Scene.Get(), "Floor", FVector(100000000.0, 0.0, -20.0), EBodyMotion::Static);
		Test.BeginPlay();
		Test.Scene->StepFrame();
		FTestPhysicsRecord& Physics = FTestPhysicsRecord::Get();
		Physics.RayHit = MakeRayHit(2, FVector(0.25, -6.0, 0.5), FVector3f(0.0f, 1.0f, 0.0f), 3.0);
		Physics.Calls.clear();
		const FVector Start(100000000.25, 3.0, -19.5);

		// The direction need not be of unit length: the backend is given one that is.
		const FRayCastResult Hit = Test.Cast(Start, FVector3f(0.0f, -2.0f, 0.0f), 10.0);
		Physics.RayHit.reset();
		const FRayCastResult Miss = Test.Cast(Start, FVector3f(1.0f, 0.0f, 0.0f), 0.5);

		CHECK(Hit.bHit);
		CHECK(Hit.Entity == Floor);
		CHECK(Hit.Point == FVector(100000000.25, 0.0, -19.5));
		CHECK(Hit.Normal == FVector3f(0.0f, 1.0f, 0.0f));
		Test.CheckMissed(Miss);
		CHECK(
			Physics.Calls == FCalls{"RayCast (0.25, -3, 0.5) (0, -1, 0) 10", "RayCast (0.25, -3, 0.5) (1, 0, 0) 0.5"});
		CHECK(GetPhysicsWarnings(Test.Capture).empty());
	}

	TEST_CASE("RayCastPhysics called by name through reflection gives through its outputs what the direct call gives")
	{
		const FRayCastTest Test;
		CreateBody(*Test.Scene.Get(), "Crate", FVector(0.4, 2.0, 0.0), EBodyMotion::Dynamic);
		WEntity* const Floor = CreateBody(*Test.Scene.Get(), "Floor", FVector(0.0), EBodyMotion::Static);
		Test.BeginPlay();
		Test.Scene->StepFrame();
		FTestPhysicsRecord::Get().RayHit = MakeRayHit(2, FVector(0.5, -2.0, 0.0), FVector3f(0.0f, 1.0f, 0.0f), 2.0);
		const FFunction* const Function = WScene::StaticClass()->FindFunction("RayCastPhysics");
		REQUIRE(Function != nullptr);

		FVector Start(0.5, 1.0, 0.0);
		FVector3f Direction(0.0f, -1.0f, 0.0f);
		double MaxDistance = 5.0;
		TObjectPtr<WEntity> Entity;
		FVector Point(0.0);
		FVector3f Normal(0.0f);
		const std::array<void*, 6> Arguments{&Start, &Direction, &MaxDistance, &Entity, &Point, &Normal};
		bool bHit = false;
		Function->Invoke(Test.Scene.Get(), Arguments, &bHit);
		const FRayCastResult Direct = Test.Cast(Start, Direction, MaxDistance);

		CHECK(Function->GetCategory() == "Physics");
		CHECK(Function->HasAnyFlags(EFunctionFlags::BlueprintCallable));
		CHECK(Function->HasAnyFlags(EFunctionFlags::Const));
		const std::vector<std::string_view> Names = {
			"Start", "Direction", "MaxDistance", "OutEntity", "OutPoint", "OutNormal"};
		const std::vector<std::string_view> TypeNames = {
			"FVector", "FVector3f", "double", "TObjectPtr<WEntity>", "FVector", "FVector3f"};
		REQUIRE(Function->GetParameters().size() == Names.size());
		for (std::size_t Index = 0; Index < Names.size(); ++Index)
		{
			CAPTURE(Index);
			const FProperty& Parameter = *Function->GetParameters()[Index];
			CHECK(Parameter.GetName() == Names[Index]);
			CHECK(Parameter.GetTypeName() == TypeNames[Index]);
			CHECK(Parameter.HasAnyFlags(EPropertyFlags::OutParameter) == (Index >= 3));
		}
		REQUIRE(Function->GetReturnProperty() != nullptr);
		CHECK(Function->GetReturnProperty()->GetTypeName() == "bool");
		CHECK(bHit);
		CHECK(Direct.bHit);
		CHECK(Entity.Get() == Floor);
		CHECK(Direct.Entity == Floor);
		CHECK(Point == FVector(0.5, 0.0, 0.0));
		CHECK(Direct.Point == Point);
		CHECK(Normal == FVector3f(0.0f, 1.0f, 0.0f));
		CHECK(Direct.Normal == Normal);
	}

	TEST_CASE("RayCastPhysics meets nothing outside a game, in a game without a backend, or before a body is made")
	{
		const FRayCastTest Test;
		CreateBody(*Test.Scene.Get(), "Crate", FVector(0.0), EBodyMotion::Dynamic);
		FTestPhysicsRecord& Physics = FTestPhysicsRecord::Get();
		Physics.RayHit = MakeRayHit(1, FVector(0.0), FVector3f(0.0f, 1.0f, 0.0f), 1.0);
		const FVector Start(0.0, 2.0, 0.0);
		const FVector3f Down(0.0f, -1.0f, 0.0f);

		const FRayCastResult BeforeGame = Test.Cast(Start, Down, 5.0);
		Test.Scene->BeginPlay(QuarterSecond);
		Test.Scene->StepFrame();
		const FRayCastResult WithoutBackend = Test.Cast(Start, Down, 5.0);
		Test.Scene->EndPlay();
		const std::vector<std::string> WarningsWithoutBackend = GetPhysicsWarnings(Test.Capture);
		Test.BeginPlay();
		const FRayCastResult BeforeBody = Test.Cast(Start, Down, 5.0);
		Test.Scene->EndPlay();
		const FRayCastResult AfterGame = Test.Cast(Start, Down, 5.0);

		Test.CheckMissed(BeforeGame);
		Test.CheckMissed(WithoutBackend);
		Test.CheckMissed(BeforeBody);
		Test.CheckMissed(AfterGame);
		CHECK(Physics.FindCalls({"RayCast"}).empty());
		REQUIRE(WarningsWithoutBackend.size() == 1);
		CHECK(WarningsWithoutBackend.front().starts_with("The game of scene 'Level' has rigid bodies, but no physics"));
		CHECK(GetPhysicsWarnings(Test.Capture) == WarningsWithoutBackend);
	}

	TEST_CASE(
		"RayCastPhysics refuses with a warning a start or direction that is not finite and a direction of no length")
	{
		const FRayCastTest Test;
		CreateBody(*Test.Scene.Get(), "Crate", FVector(0.0), EBodyMotion::Dynamic);
		// Outside a game too, so that a mistake is named wherever it is made.
		const FRayCastResult NoDirectionOutsideGame = Test.Cast(FVector(0.0), FVector3f(0.0f), 5.0);
		Test.BeginPlay();
		Test.Scene->StepFrame();
		FTestPhysicsRecord& Physics = FTestPhysicsRecord::Get();
		Physics.RayHit = MakeRayHit(1, FVector(0.0), FVector3f(0.0f, 1.0f, 0.0f), 1.0);
		Physics.Calls.clear();
		constexpr double NotANumber = std::numeric_limits<double>::quiet_NaN();
		constexpr double Infinity = std::numeric_limits<double>::infinity();
		constexpr float NotANumberFloat = std::numeric_limits<float>::quiet_NaN();
		constexpr float InfinityFloat = std::numeric_limits<float>::infinity();
		const FVector3f Down(0.0f, -1.0f, 0.0f);

		const FRayCastResult NotANumberStart = Test.Cast(FVector(NotANumber, 0.0, 0.0), Down, 5.0);
		const FRayCastResult InfiniteStart = Test.Cast(FVector(0.0, Infinity, 0.0), Down, 5.0);
		const FRayCastResult NoDirection = Test.Cast(FVector(0.0), FVector3f(0.0f), 5.0);
		const FRayCastResult NotANumberDirection = Test.Cast(FVector(0.0), FVector3f(0.0f, NotANumberFloat, 0.0f), 5.0);
		const FRayCastResult InfiniteDirection = Test.Cast(FVector(0.0), FVector3f(-InfinityFloat, 0.0f, 0.0f), 5.0);

		for (const FRayCastResult& Result : {NoDirectionOutsideGame,
				 NotANumberStart,
				 InfiniteStart,
				 NoDirection,
				 NotANumberDirection,
				 InfiniteDirection})
		{
			Test.CheckMissed(Result);
		}
		CHECK(GetPhysicsWarnings(Test.Capture) ==
			std::vector<std::string>{"Scene 'Level': RayCastPhysics was given the direction (0, 0, 0), which has no "
									 "length, and meets nothing.",
				"Scene 'Level': RayCastPhysics was given the start (nan, 0, 0), which is not finite, and meets "
				"nothing.",
				"Scene 'Level': RayCastPhysics was given the start (0, inf, 0), which is not finite, and meets "
				"nothing.",
				"Scene 'Level': RayCastPhysics was given the direction (0, 0, 0), which has no length, and meets "
				"nothing.",
				"Scene 'Level': RayCastPhysics was given the direction (0, nan, 0), which is not finite, and meets "
				"nothing.",
				"Scene 'Level': RayCastPhysics was given the direction (-inf, 0, 0), which is not finite, and meets "
				"nothing."});
		CHECK(Physics.Calls.empty());
	}

	TEST_CASE("RayCastPhysics refuses with a warning a distance that is not finite and above zero")
	{
		const FRayCastTest Test;
		CreateBody(*Test.Scene.Get(), "Crate", FVector(0.0), EBodyMotion::Dynamic);
		Test.BeginPlay();
		Test.Scene->StepFrame();
		FTestPhysicsRecord& Physics = FTestPhysicsRecord::Get();
		Physics.RayHit = MakeRayHit(1, FVector(0.0), FVector3f(0.0f, 1.0f, 0.0f), 1.0);
		Physics.Calls.clear();
		const FVector3f Down(0.0f, -1.0f, 0.0f);

		for (const double Distance :
			{0.0, -0.0, -1.0, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()})
		{
			CAPTURE(Distance);
			Test.CheckMissed(Test.Cast(FVector(0.0), Down, Distance));
		}

		CHECK(GetPhysicsWarnings(Test.Capture) ==
			std::vector<std::string>{
				"Scene 'Level': RayCastPhysics was given the distance 0, which is not finite and above zero, and meets "
				"nothing.",
				"Scene 'Level': RayCastPhysics was given the distance -0, which is not finite and above zero, and "
				"meets "
				"nothing.",
				"Scene 'Level': RayCastPhysics was given the distance -1, which is not finite and above zero, and "
				"meets "
				"nothing.",
				"Scene 'Level': RayCastPhysics was given the distance nan, which is not finite and above zero, and "
				"meets "
				"nothing.",
				"Scene 'Level': RayCastPhysics was given the distance inf, which is not finite and above zero, and "
				"meets "
				"nothing."});
		CHECK(Physics.Calls.empty());
	}

	TEST_CASE(
		"RayCastPhysics refuses each bad argument outside a game, and of several names the start, then the direction")
	{
		const FRayCastTest Test;
		constexpr double NotANumber = std::numeric_limits<double>::quiet_NaN();
		constexpr float InfinityFloat = std::numeric_limits<float>::infinity();
		const FVector3f Down(0.0f, -1.0f, 0.0f);

		// No game has begun: each argument is refused by itself, and the first of several bad ones is the one named.
		const std::vector<FRayCastResult> Results = {Test.Cast(FVector(NotANumber, 0.0, 0.0), Down, 5.0),
			Test.Cast(FVector(0.0), FVector3f(InfinityFloat, 0.0f, 0.0f), 5.0),
			Test.Cast(FVector(0.0), Down, -1.0),
			Test.Cast(FVector(NotANumber, 0.0, 0.0), FVector3f(0.0f), 0.0),
			Test.Cast(FVector(0.0), FVector3f(0.0f), NotANumber),
			Test.Cast(FVector(0.0), FVector3f(InfinityFloat, 0.0f, 0.0f), -1.0),
			Test.Cast(FVector(NotANumber, 0.0, 0.0), FVector3f(InfinityFloat, 0.0f, 0.0f), 5.0)};

		for (const FRayCastResult& Result : Results)
		{
			Test.CheckMissed(Result);
		}
		CHECK(GetPhysicsWarnings(Test.Capture) ==
			std::vector<std::string>{"Scene 'Level': RayCastPhysics was given the start (nan, 0, 0), which is not "
									 "finite, and meets nothing.",
				"Scene 'Level': RayCastPhysics was given the direction (inf, 0, 0), which is not finite, and meets "
				"nothing.",
				"Scene 'Level': RayCastPhysics was given the distance -1, which is not finite and above zero, and "
				"meets "
				"nothing.",
				"Scene 'Level': RayCastPhysics was given the start (nan, 0, 0), which is not finite, and meets "
				"nothing.",
				"Scene 'Level': RayCastPhysics was given the direction (0, 0, 0), which has no length, and meets "
				"nothing.",
				"Scene 'Level': RayCastPhysics was given the direction (inf, 0, 0), which is not finite, and meets "
				"nothing.",
				"Scene 'Level': RayCastPhysics was given the start (nan, 0, 0), which is not finite, and meets "
				"nothing."});
		CHECK(FTestPhysicsRecord::Get().Calls.empty());
	}

	TEST_CASE("RayCastPhysics takes the shortest direction and the shortest distance there are")
	{
		const FRayCastTest Test;
		WEntity* const Crate = CreateBody(*Test.Scene.Get(), "Crate", FVector(0.0), EBodyMotion::Dynamic);
		Test.BeginPlay();
		Test.Scene->StepFrame();
		FTestPhysicsRecord& Physics = FTestPhysicsRecord::Get();
		Physics.RayHit = MakeRayHit(1, FVector(0.0), FVector3f(0.0f, -1.0f, 0.0f), 0.0);
		Physics.Calls.clear();

		const FRayCastResult Hit = Test.Cast(FVector(0.0),
			FVector3f(0.0f, std::numeric_limits<float>::denorm_min(), 0.0f),
			std::numeric_limits<double>::denorm_min());

		CHECK(Hit.bHit);
		CHECK(Hit.Entity == Crate);
		CHECK(Physics.Calls == FCalls{"RayCast (0, 0, 0) (0, 1, 0) 5e-324"});
		CHECK(GetPhysicsWarnings(Test.Capture).empty());
	}

	TEST_CASE("RayCastPhysics meets nothing at the body of an entity that is being destroyed")
	{
		const FRayCastTest Test;
		WEntity* const Crate = Test.Scene->CreateEntity("Crate");
		REQUIRE(Crate != nullptr);
		// The watcher ends play before the rigid body beside it, which then still has its body.
		WTestComponent* const Watcher = Crate->AddComponent<WTestComponent>();
		REQUIRE(Watcher != nullptr);
		Watcher->Label = "Watcher";
		REQUIRE(Crate->AddComponent<WRigidBodyComponent>() != nullptr);
		Test.BeginPlay();
		Test.Scene->StepFrame();
		FTestPhysicsRecord::Get().RayHit = MakeRayHit(1, FVector(0.0), FVector3f(0.0f, 1.0f, 0.0f), 1.0);
		std::optional<FRayCastResult> WhileDestroyed;
		FTestComponentStats::Get().OnEndPlay = [&Test, &WhileDestroyed](WTestComponent& Component, EEndPlayReason)
		{
			if (Component.Label == "Watcher")
			{
				WhileDestroyed = Test.Cast(FVector(0.0, 2.0, 0.0), FVector3f(0.0f, -1.0f, 0.0f), 5.0);
			}
		};

		Crate->Destroy();

		REQUIRE(WhileDestroyed.has_value());
		Test.CheckMissed(*WhileDestroyed);
		CHECK(FTestPhysicsRecord::Get().FindCalls({"RayCast", "RemoveBody"}) ==
			FCalls{"RayCast (0, 2, 0) (0, -1, 0) 5", "RemoveBody 1"});
		FTestComponentStats::Get().OnEndPlay = nullptr;
	}

	TEST_CASE("RayCastPhysics meets nothing as the game ends, also while the body that it would meet is there")
	{
		const FRayCastTest Test;
		CreateBody(*Test.Scene.Get(), "Crate", FVector(0.0), EBodyMotion::Dynamic);
		// Later in the scene, the watcher ends play before the crate's rigid body, which then still has its body.
		WEntity* const Watching = Test.Scene->CreateEntity("Watching");
		REQUIRE(Watching != nullptr);
		WTestComponent* const Watcher = Watching->AddComponent<WTestComponent>();
		REQUIRE(Watcher != nullptr);
		Watcher->Label = "Watcher";
		Test.BeginPlay();
		Test.Scene->StepFrame();
		FTestPhysicsRecord::Get().RayHit = MakeRayHit(1, FVector(0.0), FVector3f(0.0f, 1.0f, 0.0f), 1.0);
		std::optional<FRayCastResult> AsGameEnds;
		FTestComponentStats::Get().OnEndPlay = [&Test, &AsGameEnds](WTestComponent& Component, EEndPlayReason)
		{
			if (Component.Label == "Watcher")
			{
				AsGameEnds = Test.Cast(FVector(0.0, 2.0, 0.0), FVector3f(0.0f, -1.0f, 0.0f), 5.0);
			}
		};

		Test.Scene->EndPlay();

		REQUIRE(AsGameEnds.has_value());
		Test.CheckMissed(*AsGameEnds);
		CHECK(FTestPhysicsRecord::Get().FindCalls({"RayCast", "RemoveBody"}) == FCalls{"RemoveBody 1"});
		FTestComponentStats::Get().OnEndPlay = nullptr;
	}

	TEST_CASE("A ray hit that names a body which the game does not have is a fatal error")
	{
		const FRayCastTest Test;
		CreateBody(*Test.Scene.Get(), "Crate", FVector(0.0), EBodyMotion::Dynamic);
		Test.BeginPlay();
		Test.Scene->StepFrame();
		FTestPhysicsRecord::Get().RayHit = MakeRayHit(9, FVector(0.0), FVector3f(0.0f, 1.0f, 0.0f), 1.0);

		CHECK_THROWS_AS(Test.Cast(FVector(0.0, 2.0, 0.0), FVector3f(0.0f, -1.0f, 0.0f), 5.0), FFatalErrorException);

		CHECK(LastMessageMentions(Test.Capture, "named body 9, which the game does not have"));
	}
}
