#include "Physics/PhysicsBackends.h"

#include "Math/Quat.h"
#include "Math/Vector.h"
#include "Object/Class.h"
#include "Object/ObjectGlobals.h"
#include "Object/TestObjects.h"
#include "Physics/BodyMotion.h"
#include "Physics/PhysicsBackend.h"
#include "Physics/PhysicsBodyDescription.h"
#include "Physics/PhysicsBodyState.h"
#include "Physics/PhysicsContact.h"
#include "Physics/PhysicsRayHit.h"
#include "Physics/PhysicsScene.h"
#include "Physics/TestPhysics.h"
#include "Plugins/PluginManager.h"
#include "TestSupport/FatalErrorException.h"
#include "TestSupport/ScopedLogCapture.h"
#include "TestSupport/ScopedTestPlugins.h"

#include <doctest/doctest.h>

#include <initializer_list>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace
{
	/** Activates plugins, and fails the test with the manager's reason if it cannot. */
	void ActivatePlugins(const std::vector<std::string>& Names)
	{
		std::string Error;
		REQUIRE_MESSAGE(FPluginManager::Activate(Names, Error), Error);
	}

	/**
	 * Returns a scene of the backend of the plugin TestPluginBase, which has to be active, made as the engine makes
	 * one: through reflection, as the test executable does not link the plugin.
	 */
	std::unique_ptr<IPhysicsScene> CreateStillScene()
	{
		WClass* const Class = WClass::FindByName("WTestPluginStillBackend");
		REQUIRE(Class != nullptr);
		const WPhysicsBackend* const Backend = Cast<WPhysicsBackend>(NewObject(Class));
		REQUIRE(Backend != nullptr);
		std::unique_ptr<IPhysicsScene> Scene = Backend->CreateScene();
		REQUIRE(Scene != nullptr);
		return Scene;
	}

	/** Returns a scene of the test executable's own backend. */
	std::unique_ptr<IPhysicsScene> CreateTestScene()
	{
		const WTestPhysicsBackend* const Backend = NewObject<WTestPhysicsBackend>();
		std::unique_ptr<IPhysicsScene> Scene = Backend->CreateScene();
		REQUIRE(Scene != nullptr);
		return Scene;
	}

	/** Returns a description of a body of a motion, at a place, without shapes. */
	FPhysicsBodyDescription DescribeBody(EBodyMotion Motion, const FVector& Location)
	{
		FPhysicsBodyDescription Description;
		Description.Motion = Motion;
		Description.Location = Location;
		Description.Rotation = FQuat(0.0f, 0.0f, 1.0f, 0.0f);
		return Description;
	}

	/**
	 * Checks a scene in which nothing moves by itself, as the scenes of the test plugins' backend and of the tests' own
	 * backend are: it keeps its bodies where they were made or put, takes a kinematic body and no other to its target
	 * in the next step, keeps the velocities that a dynamic body and no other is given, reports no contact and no ray
	 * hit, and never names two bodies alike, also after one is removed.
	 */
	void CheckKeepsBodiesStill(IPhysicsScene& Scene)
	{
		const FQuat Turned(0.0f, 1.0f, 0.0f, 0.0f);

		const int64 Dynamic = Scene.AddBody(DescribeBody(EBodyMotion::Dynamic, FVector(1.0, 2.0, 3.0)));
		const int64 Kinematic = Scene.AddBody(DescribeBody(EBodyMotion::Kinematic, FVector(4.0, 5.0, 6.0)));
		const int64 Static = Scene.AddBody(DescribeBody(EBodyMotion::Static, FVector(7.0, 8.0, 9.0)));
		CHECK(Dynamic > 0);
		CHECK(Kinematic > 0);
		CHECK(Static > 0);
		CHECK(Dynamic != Kinematic);
		CHECK(Kinematic != Static);
		CHECK(Static != Dynamic);

		Scene.AddForce(Dynamic, FVector3f(0.0f, 100.0f, 0.0f));
		Scene.AddImpulse(Dynamic, FVector3f(10.0f, 0.0f, 0.0f));
		Scene.SetLinearVelocity(Dynamic, FVector3f(0.0f, 1.0f, 0.0f));
		Scene.SetAngularVelocity(Dynamic, FVector3f(0.0f, 0.0f, 2.0f));
		Scene.SetLinearVelocity(Static, FVector3f(0.0f, 1.0f, 0.0f));
		Scene.SetAngularVelocity(Kinematic, FVector3f(3.0f, 0.0f, 0.0f));
		Scene.SetKinematicTarget(Kinematic, FVector(-4.0, -5.0, -6.0), Turned);
		Scene.SetKinematicTarget(Static, FVector(-7.0, -8.0, -9.0), Turned);
		Scene.SetKinematicTarget(Dynamic, FVector(-1.0, -2.0, -3.0), Turned);
		CHECK(Scene.GetBodyState(Kinematic).Location == FVector(4.0, 5.0, 6.0));
		std::vector<FPhysicsContact> Contacts(2);
		Scene.Step(1.0 / 60.0, Contacts);

		CHECK(Contacts.empty());
		const FPhysicsBodyState DynamicState = Scene.GetBodyState(Dynamic);
		CHECK(DynamicState.Location == FVector(1.0, 2.0, 3.0));
		CHECK(DynamicState.Rotation == FQuat(0.0f, 0.0f, 1.0f, 0.0f));
		CHECK(DynamicState.LinearVelocity == FVector3f(0.0f, 1.0f, 0.0f));
		CHECK(DynamicState.AngularVelocity == FVector3f(0.0f, 0.0f, 2.0f));
		const FPhysicsBodyState KinematicState = Scene.GetBodyState(Kinematic);
		CHECK(KinematicState.Location == FVector(-4.0, -5.0, -6.0));
		CHECK(KinematicState.Rotation == Turned);
		CHECK(KinematicState.AngularVelocity == FVector3f(0.0f));
		const FPhysicsBodyState StaticState = Scene.GetBodyState(Static);
		CHECK(StaticState.Location == FVector(7.0, 8.0, 9.0));
		CHECK(StaticState.LinearVelocity == FVector3f(0.0f));

		// A target is reached once: the next step leaves the body where it is.
		Scene.MoveBody(Kinematic, FVector(0.25, 0.25, 0.25), Turned);
		Scene.Step(1.0 / 60.0, Contacts);
		CHECK(Scene.GetBodyState(Kinematic).Location == FVector(0.25, 0.25, 0.25));

		Scene.MoveBody(Static, FVector(0.5, 0.5, 0.5), Turned);
		CHECK(Scene.GetBodyState(Static).Location == FVector(0.5, 0.5, 0.5));
		CHECK(Scene.GetBodyState(Static).Rotation == Turned);
		CHECK_FALSE(Scene.RayCast(FVector(1.0, 10.0, 3.0), FVector3f(0.0f, -1.0f, 0.0f), 100.0).has_value());

		Scene.RemoveBody(Kinematic);
		const int64 Another = Scene.AddBody(DescribeBody(EBodyMotion::Dynamic, FVector(0.0)));
		CHECK(Another > 0);
		CHECK(Another != Dynamic);
		CHECK(Another != Kinematic);
		CHECK(Another != Static);
		CHECK(Scene.GetBodyState(Another).Location == FVector(0.0));
	}

	/**
	 * Checks that a scene takes every use of a body that it does not have, a removed one or one that it never made, and
	 * a step that does not last a finite time above zero, for a fatal error.
	 */
	void CheckRefusesWhatItDoesNotHave(IPhysicsScene& Scene)
	{
		const int64 Removed = Scene.AddBody(DescribeBody(EBodyMotion::Dynamic, FVector(0.0)));
		Scene.RemoveBody(Removed);
		const FScopedLogCapture LogCapture;
		const FQuat Unturned(1.0f, 0.0f, 0.0f, 0.0f);

		for (const int64 Body : {Removed, Removed + 1, int64{0}})
		{
			CAPTURE(Body);
			CHECK_THROWS_AS(Scene.RemoveBody(Body), FFatalErrorException);
			CHECK_THROWS_AS(Scene.MoveBody(Body, FVector(0.0), Unturned), FFatalErrorException);
			CHECK_THROWS_AS(Scene.SetKinematicTarget(Body, FVector(0.0), Unturned), FFatalErrorException);
			CHECK_THROWS_AS(Scene.AddForce(Body, FVector3f(1.0f)), FFatalErrorException);
			CHECK_THROWS_AS(Scene.AddImpulse(Body, FVector3f(1.0f)), FFatalErrorException);
			CHECK_THROWS_AS(Scene.SetLinearVelocity(Body, FVector3f(1.0f)), FFatalErrorException);
			CHECK_THROWS_AS(Scene.SetAngularVelocity(Body, FVector3f(1.0f)), FFatalErrorException);
			CHECK_THROWS_AS(Scene.GetBodyState(Body), FFatalErrorException);
		}

		std::vector<FPhysicsContact> Contacts;
		for (const double Seconds :
			{0.0, -1.0 / 60.0, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()})
		{
			CAPTURE(Seconds);
			CHECK_THROWS_AS(Scene.Step(Seconds, Contacts), FFatalErrorException);
		}
	}
}

TEST_SUITE("FPhysicsBackends")
{
	TEST_CASE("FindActive finds no backend while no plugin is active")
	{
		const FScopedTestPlugins Plugins;
		const FScopedLogCapture LogCapture;
		ActivatePlugins({});

		CHECK(FPhysicsBackends::FindActive() == nullptr);
		CHECK(GetPhysicsWarnings(LogCapture).empty());
	}

	TEST_CASE("FindActive finds the backend of TestPluginBase while that plugin is active, and none once it is not")
	{
		const FScopedTestPlugins Plugins;
		const FScopedLogCapture LogCapture;
		ActivatePlugins({"TestPluginBase"});

		const WClass* const Backend = FPhysicsBackends::FindActive();

		REQUIRE(Backend != nullptr);
		CHECK(Backend->GetName() == "WTestPluginStillBackend");
		CHECK(Backend->GetPluginName() == "TestPluginBase");
		CHECK(Backend->IsChildOf(WPhysicsBackend::StaticClass()));

		ActivatePlugins({});
		CHECK(FPhysicsBackends::FindActive() == nullptr);
		CHECK(GetPhysicsWarnings(LogCapture).empty());
	}

	TEST_CASE("FindActive warns while both test plugins have a backend, and gives the first of them by name")
	{
		const FScopedTestPlugins Plugins;
		const FScopedLogCapture LogCapture;
		ActivatePlugins({"TestPluginBase", "TestPluginDependent"});

		const WClass* const Backend = FPhysicsBackends::FindActive();

		REQUIRE(Backend != nullptr);
		CHECK(Backend->GetName() == "WTestPluginDependentBackend");
		CHECK(Backend->GetPluginName() == "TestPluginDependent");
		CHECK(GetPhysicsWarnings(LogCapture) ==
			std::vector<std::string>{
				"Several physics backends belong to active plugins: WTestPluginDependentBackend of the plugin "
				"TestPluginDependent, WTestPluginStillBackend of the plugin TestPluginBase. Games use the first by "
				"name, WTestPluginDependentBackend, and none of the others."});
	}

	TEST_CASE("FindActive passes over a backend class that belongs to no plugin, also where its name comes first")
	{
		const FScopedTestPlugins Plugins;
		const FScopedLogCapture LogCapture;
		const WClass* const TestBackend = WTestPhysicsBackend::StaticClass();
		REQUIRE(WClass::FindByName("WTestPhysicsBackend") == TestBackend);
		REQUIRE(TestBackend->GetPluginName().empty());
		REQUIRE_FALSE(TestBackend->IsAbstract());
		REQUIRE(TestBackend->GetName() < std::string("WTestPluginAbstractBackend"));

		ActivatePlugins({});
		CHECK(FPhysicsBackends::FindActive() == nullptr);

		ActivatePlugins({"TestPluginBase"});
		const WClass* const Backend = FPhysicsBackends::FindActive();
		REQUIRE(Backend != nullptr);
		CHECK(Backend->GetName() == "WTestPluginStillBackend");
		CHECK(GetPhysicsWarnings(LogCapture).empty());
	}

	TEST_CASE("FindActive passes over an abstract backend of an active plugin, also where its name comes first")
	{
		const FScopedTestPlugins Plugins;
		const FScopedLogCapture LogCapture;
		ActivatePlugins({"TestPluginBase"});
		const WClass* const AbstractBackend = WClass::FindByName("WTestPluginAbstractBackend");
		REQUIRE(AbstractBackend != nullptr);
		REQUIRE(AbstractBackend->IsAbstract());
		REQUIRE(AbstractBackend->IsChildOf(WPhysicsBackend::StaticClass()));
		REQUIRE(AbstractBackend->GetPluginName() == "TestPluginBase");
		REQUIRE(AbstractBackend->GetName() < std::string("WTestPluginStillBackend"));

		const WClass* const Backend = FPhysicsBackends::FindActive();

		REQUIRE(Backend != nullptr);
		CHECK(Backend->GetName() == "WTestPluginStillBackend");
		CHECK(GetPhysicsWarnings(LogCapture).empty());
	}
}

TEST_SUITE("WTestPluginStillBackend")
{
	TEST_CASE("A scene of the backend of TestPluginBase keeps its bodies where they were put, and nothing touches")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedTestPlugins Plugins;
		ActivatePlugins({"TestPluginBase"});
		const std::unique_ptr<IPhysicsScene> Scene = CreateStillScene();

		CheckKeepsBodiesStill(*Scene);
	}

	TEST_CASE("A scene of the backend of TestPluginBase takes an unknown body or a step of no time for a fatal error")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedTestPlugins Plugins;
		ActivatePlugins({"TestPluginBase"});
		const std::unique_ptr<IPhysicsScene> Scene = CreateStillScene();

		CheckRefusesWhatItDoesNotHave(*Scene);
	}
}

TEST_SUITE("WTestPhysicsBackend")
{
	TEST_CASE("A scene of the tests' own backend keeps its bodies where they were put, as that of TestPluginBase does")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedPhysicsRecord Record;
		const std::unique_ptr<IPhysicsScene> Scene = CreateTestScene();

		CheckKeepsBodiesStill(*Scene);
	}

	TEST_CASE("A scene of the tests' own backend takes an unknown body or a step of no time for a fatal error")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedPhysicsRecord Record;
		const std::unique_ptr<IPhysicsScene> Scene = CreateTestScene();

		CheckRefusesWhatItDoesNotHave(*Scene);
	}

	TEST_CASE("A scene of the tests' own backend writes down its calls, and a step leaves bodies where a test says")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedPhysicsRecord Record;
		std::unique_ptr<IPhysicsScene> Scene = CreateTestScene();
		FPhysicsBodyDescription Description;
		Description.Location = FVector(1.0, 2.5, -3.0);
		const int64 Body = Scene->AddBody(Description);
		Scene->MoveBody(Body, FVector(0.5, 0.0, 0.0), FQuat(0.0f, 1.0f, 0.0f, 0.0f));
		Scene->AddForce(Body, FVector3f(0.0f, 5.0f, 0.0f));
		Scene->AddImpulse(Body, FVector3f(0.0f, 0.0f, -1.5f));
		Scene->SetLinearVelocity(Body, FVector3f(2.0f, 0.0f, 0.0f));
		Scene->SetAngularVelocity(Body, FVector3f(0.0f, 0.25f, 0.0f));
		Scene->SetKinematicTarget(Body, FVector(1.0, 1.0, 1.0), FQuat(1.0f, 0.0f, 0.0f, 0.0f));
		FPhysicsBodyState Given;
		Given.Location = FVector(7.0, 8.0, 9.0);
		FTestPhysicsRecord::Get().StatesAfterNextStep[Body] = Given;
		std::vector<FPhysicsContact> Contacts;
		Scene->Step(0.5, Contacts);
		const FPhysicsBodyState AfterStep = Scene->GetBodyState(Body);
		Scene->Step(0.5, Contacts);
		const FPhysicsBodyState AfterNextStep = Scene->GetBodyState(Body);
		Scene->RemoveBody(Body);
		Scene.reset();

		CHECK(AfterStep == Given);
		CHECK(AfterNextStep == Given);
		CHECK(FTestPhysicsRecord::Get().StatesAfterNextStep.empty());
		CHECK(FTestPhysicsRecord::Get().MadeBodies == std::vector<FPhysicsBodyDescription>{Description});
		CHECK(FTestPhysicsRecord::Get().LiveScenes.empty());
		CHECK(FTestPhysicsRecord::Get().Calls ==
			std::vector<std::string>{"CreateScene",
				"AddBody 1",
				"MoveBody 1 (0.5, 0, 0) (0, 1, 0, 0)",
				"AddForce 1 (0, 5, 0)",
				"AddImpulse 1 (0, 0, -1.5)",
				"SetLinearVelocity 1 (2, 0, 0)",
				"SetAngularVelocity 1 (0, 0.25, 0)",
				"SetKinematicTarget 1 (1, 1, 1) (1, 0, 0, 0)",
				"Step 0.5",
				"Step 0.5",
				"RemoveBody 1",
				"DestroyScene"});
	}

	TEST_CASE(
		"The tests' own scene reports the contacts and the ray hits that a test sets, leaving out a removed body's")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedPhysicsRecord Record;
		const std::unique_ptr<IPhysicsScene> Scene = CreateTestScene();
		const int64 First = Scene->AddBody(DescribeBody(EBodyMotion::Dynamic, FVector(0.0)));
		const int64 Second = Scene->AddBody(DescribeBody(EBodyMotion::Static, FVector(0.0, -1.0, 0.0)));
		const int64 Third = Scene->AddBody(DescribeBody(EBodyMotion::Static, FVector(0.0, 1.0, 0.0)));
		FTestPhysicsRecord& Physics = FTestPhysicsRecord::Get();
		FPhysicsContact Collision;
		Collision.FirstBody = First;
		Collision.SecondBody = Second;
		Collision.Point = FVector(0.0, -0.5, 0.0);
		Collision.Normal = FVector3f(0.0f, 1.0f, 0.0f);
		FPhysicsContact Trigger;
		Trigger.FirstBody = Third;
		Trigger.SecondBody = First;
		Trigger.bInvolvesTrigger = true;
		// A body that the scene never made is reported, so that a test can see the engine refuse it.
		FPhysicsContact Unknown;
		Unknown.FirstBody = First;
		Unknown.SecondBody = 9;
		Physics.Contacts = {Collision, Trigger, Unknown};
		FPhysicsRayHit Hit;
		Hit.Body = Second;
		Hit.Point = FVector(0.0, -0.5, 0.0);
		Hit.Normal = FVector3f(0.0f, 1.0f, 0.0f);
		Hit.Distance = 2.5;
		Physics.RayHit = Hit;
		Physics.Calls.clear();

		const FVector RayStart(0.0, 2.0, 0.0);
		const FVector3f Down(0.0f, -1.0f, 0.0f);

		std::vector<FPhysicsContact> FirstContacts;
		Scene->Step(0.5, FirstContacts);
		std::vector<FPhysicsContact> SecondContacts{Unknown};
		Scene->Step(0.5, SecondContacts);
		const std::optional<FPhysicsRayHit> BeforeRemoval = Scene->RayCast(RayStart, Down, 10.0);
		Scene->RemoveBody(Second);
		std::vector<FPhysicsContact> AfterRemoval;
		Scene->Step(0.5, AfterRemoval);
		const std::optional<FPhysicsRayHit> OfRemoved = Scene->RayCast(RayStart, Down, 10.0);
		// A body that the scene never made is met, so that a test can see the engine refuse it.
		FPhysicsRayHit UnknownHit = Hit;
		UnknownHit.Body = 9;
		Physics.RayHit = UnknownHit;
		const std::optional<FPhysicsRayHit> OfUnknown = Scene->RayCast(RayStart, Down, 10.0);
		Physics.RayHit.reset();
		const std::optional<FPhysicsRayHit> Miss = Scene->RayCast(FVector(1.0), FVector3f(1.0f, 0.0f, 0.0f), 0.5);

		CHECK(FirstContacts == std::vector<FPhysicsContact>{Collision, Trigger, Unknown});
		CHECK(SecondContacts == FirstContacts);
		CHECK(AfterRemoval == std::vector<FPhysicsContact>{Trigger, Unknown});
		CHECK(BeforeRemoval == Hit);
		CHECK_FALSE(OfRemoved.has_value());
		CHECK(OfUnknown == UnknownHit);
		CHECK_FALSE(Miss.has_value());
		CHECK(Physics.Calls ==
			std::vector<std::string>{"Step 0.5",
				"Step 0.5",
				"RayCast (0, 2, 0) (0, -1, 0) 10",
				"RemoveBody 2",
				"Step 0.5",
				"RayCast (0, 2, 0) (0, -1, 0) 10",
				"RayCast (0, 2, 0) (0, -1, 0) 10",
				"RayCast (1, 1, 1) (1, 0, 0) 0.5"});
	}

	TEST_CASE("A scene of the tests' own backend gives the next body the number that a test sets, and then its own")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedPhysicsRecord Record;
		const std::unique_ptr<IPhysicsScene> Scene = CreateTestScene();
		FTestPhysicsRecord& Physics = FTestPhysicsRecord::Get();

		const int64 First = Scene->AddBody(DescribeBody(EBodyMotion::Dynamic, FVector(0.0)));
		Physics.NextBodyNumber = First;
		const int64 Again = Scene->AddBody(DescribeBody(EBodyMotion::Static, FVector(0.0, -1.0, 0.0)));
		const int64 Next = Scene->AddBody(DescribeBody(EBodyMotion::Static, FVector(0.0, 1.0, 0.0)));

		CHECK(First == 1);
		CHECK(Again == 1);
		CHECK(Next == 2);
		CHECK_FALSE(Physics.NextBodyNumber.has_value());
		CHECK(Physics.FindCalls({"AddBody"}) == std::vector<std::string>{"AddBody 1", "AddBody 1", "AddBody 2"});
	}
}
