#include "Scene/Scene.h"

#include "Math/Quat.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Object/Class.h"
#include "Object/GarbageCollector.h"
#include "Object/ObjectGlobals.h"
#include "Object/WeakObjectPtr.h"
#include "Physics/BodyMotion.h"
#include "Physics/BoxColliderComponent.h"
#include "Physics/CapsuleColliderComponent.h"
#include "Physics/ColliderComponent.h"
#include "Physics/MeshColliderComponent.h"
#include "Physics/PhysicsBackend.h"
#include "Physics/PhysicsBodyDescription.h"
#include "Physics/PhysicsBodyState.h"
#include "Physics/PhysicsMassProperties.h"
#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsShapeKind.h"
#include "Physics/RigidBodyComponent.h"
#include "Physics/SphereColliderComponent.h"
#include "Physics/TestPhysics.h"
#include "Rendering/StaticMesh.h"
#include "Rendering/StaticMeshVertex.h"
#include "Scene/Entity.h"
#include "Scene/PlayServices.h"
#include "Scene/TestSceneObjects.h"
#include "TestSupport/FatalErrorException.h"
#include "TestSupport/ScopedLogCapture.h"

#include <doctest/doctest.h>
#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/trigonometric.hpp>

#include <cmath>
#include <cstddef>
#include <format>
#include <initializer_list>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace
{
	/** The length of a frame in these tests: a quarter of a second, which the calls write as "Step 0.25". */
	constexpr double QuarterSecond = 0.25;

	/** The calls of the tests' physics scenes, or the lines of a test, in order. */
	using FCalls = std::vector<std::string>;

	/** Returns what a game is given to have the tests' recording physics (WTestPhysicsBackend). */
	FPlayServices MakeTestPhysics()
	{
		FPlayServices Services;
		Services.PhysicsBackend = WTestPhysicsBackend::StaticClass();
		return Services;
	}

	/** A test of the physics of a game: the log, the record of the physics and a scene, each emptied for it. */
	struct FPhysicsTest
	{
		const FScopedLogCapture Capture;
		const FScopedSceneTest SceneTest;
		const FScopedPhysicsRecord Record;
		const FScopedTestScene Scene;

		/** Begins the game of the scene in frames of a quarter of a second, with the tests' recording physics. */
		void BeginPlay() const
		{
			Scene->BeginPlay(QuarterSecond, MakeTestPhysics());
		}

		/** Plays frames of the game. */
		void StepFrames(int32 FrameCount) const
		{
			for (int32 Frame = 0; Frame < FrameCount; ++Frame)
			{
				Scene->StepFrame();
			}
		}
	};

	/** Returns a rotation by an angle in degrees about an axis, which need not be of unit length. */
	FQuat Turn(float Degrees, const FVector3f& Axis)
	{
		return glm::angleAxis(glm::radians(Degrees), glm::normalize(Axis));
	}

	/** Creates an entity at a place, below a parent or at the root. */
	WEntity* CreateEntityAt(WScene& Scene, const std::string& Name, const FVector& Location, WEntity* Parent = nullptr)
	{
		WEntity* const Entity = Scene.CreateEntity(Name, Parent);
		REQUIRE(Entity != nullptr);
		FTransform Transform = Entity->GetRelativeTransform();
		Transform.Location = Location;
		Entity->SetRelativeTransform(Transform);
		return Entity;
	}

	/** Gives an entity its rotation and scale, and keeps its location. */
	void TurnAndSize(WEntity& Entity, const FQuat& Rotation, const FVector3f& Scale)
	{
		FTransform Transform = Entity.GetRelativeTransform();
		Transform.Rotation = Rotation;
		Transform.Scale = Scale;
		Entity.SetRelativeTransform(Transform);
	}

	/** Puts an entity at another place relative to its parent, as something other than the physics would. */
	void PutAt(WEntity& Entity, const FVector& Location)
	{
		FTransform Transform = Entity.GetRelativeTransform();
		Transform.Location = Location;
		Entity.SetRelativeTransform(Transform);
	}

	/** Adds a rigid body of a motion to an entity. */
	WRigidBodyComponent* AddRigidBody(WEntity& Entity, EBodyMotion Motion)
	{
		WRigidBodyComponent* const RigidBody = Entity.AddComponent<WRigidBodyComponent>();
		REQUIRE(RigidBody != nullptr);
		RigidBody->Motion = Motion;
		return RigidBody;
	}

	/** Adds a collider of a kind to an entity. */
	template <typename ColliderType>
	ColliderType* AddCollider(WEntity& Entity)
	{
		ColliderType* const Collider = Entity.AddComponent<ColliderType>();
		REQUIRE(Collider != nullptr);
		return Collider;
	}

	/** Adds a test component that ticks, and has it move its entity at a velocity in metres per second. */
	WTestPlayComponent* AddMover(WEntity& Entity, const FVector& Velocity)
	{
		WTestPlayComponent* const Mover = Entity.AddComponent<WTestPlayComponent>();
		REQUIRE(Mover != nullptr);
		Mover->Velocity = Velocity;
		return Mover;
	}

	/** Returns what the body of a number was made from, the bodies being numbered from 1 in the order made. */
	const FPhysicsBodyDescription& GetMadeBody(int64 Number)
	{
		const std::vector<FPhysicsBodyDescription>& MadeBodies = FTestPhysicsRecord::Get().MadeBodies;
		REQUIRE(Number >= 1);
		REQUIRE(static_cast<std::size_t>(Number) <= MadeBodies.size());
		return MadeBodies[static_cast<std::size_t>(Number - 1)];
	}

	/** Returns the calls that the physics scenes were given that begin with one of some texts, in order. */
	FCalls FindCalls(std::initializer_list<std::string_view> Starts)
	{
		return FTestPhysicsRecord::Get().FindCalls(Starts);
	}

	/** Returns the shape that a collider makes at a scale, and fails the test with its problem if it makes none. */
	FPhysicsShape MakeShapeOf(const WColliderComponent& Collider, const FVector3f& Scale)
	{
		std::string Problem;
		const std::optional<FPhysicsShape> Shape = Collider.MakeShape(Scale, Problem);
		REQUIRE_MESSAGE(Shape.has_value(), Problem);
		return *Shape;
	}

	/** Returns a new mesh of one triangle, with its corners at (1, 0, 0), (0, 2, 0) and (0, 0, 3). */
	WStaticMesh* MakeTriangleMesh()
	{
		WStaticMesh* const Mesh = NewObject<WStaticMesh>();
		const FVector3f Normal = FVector3f(6.0f, 3.0f, 2.0f) / 7.0f;
		std::string Error;
		REQUIRE_MESSAGE(Mesh->SetGeometry({FStaticMeshVertex(FVector3f(1.0f, 0.0f, 0.0f), Normal),
											  FStaticMeshVertex(FVector3f(0.0f, 2.0f, 0.0f), Normal),
											  FStaticMeshVertex(FVector3f(0.0f, 0.0f, 3.0f), Normal)},
							{0, 1, 2},
							Error),
			Error);
		return Mesh;
	}

	/** Returns true if two places are no further apart along any axis than a tolerance, in metres. */
	bool IsNear(const FVector& First, const FVector& Second, double Tolerance)
	{
		const FVector Difference = glm::abs(First - Second);
		return Difference.x <= Tolerance && Difference.y <= Tolerance && Difference.z <= Tolerance;
	}

	/** Returns true if two rotations turn things the same way, but for what single precision rounds. */
	bool IsSameRotation(const FQuat& First, const FQuat& Second)
	{
		return std::abs(glm::dot(First, Second)) >= 1.0f - 1.0e-6f;
	}

	/** Returns the warning that the physics gives about a component: after the entity's name, its class and number. */
	std::string MakeWarning(const WComponent& Component, const std::string& Text)
	{
		return std::format("Entity '{}', {} {}: {}.",
			Component.GetOwner()->GetName(),
			Component.GetClass()->GetName(),
			Component.GetId(),
			Text);
	}

	/** The words of the warning about a body whose inputs changed, after what changed. */
	constexpr std::string_view ChangedWords =
		" changed after its body was made, and the body stays as it was made for the rest of the game";

	/**
	 * The words of the warning about a body whose entity is not at a finite place, in the world or measured from the
	 * physics origin, or has a rotation of no length.
	 */
	const std::string UnplacedWords =
		"its entity is not at a place that is finite in the world and measured from the physics origin, or is turned "
		"by a rotation without a length, and no body is made, moved or steered for it until it is placed";
}

TEST_SUITE("WScene physics")
{
	TEST_CASE("A game makes a body for each rigid body in the order of the scene, as its components and place say")
	{
		const FPhysicsTest Test;
		WScene& Scene = *Test.Scene.Get();
		WEntity* const Ground = CreateEntityAt(Scene, "Ground", FVector(2.0, 0.0, 3.0));
		AddRigidBody(*Ground, EBodyMotion::Static);
		AddCollider<WBoxColliderComponent>(*Ground)->HalfExtents = FVector3f(5.0f, 0.5f, 5.0f);
		WEntity* const Crate = CreateEntityAt(Scene, "Crate", FVector(2.5, 4.0, 3.0));
		TurnAndSize(*Crate, Turn(30.0f, FVector3f(0.0f, 1.0f, 0.0f)), FVector3f(1.0f, 2.0f, 1.0f));
		AddRigidBody(*Crate, EBodyMotion::Dynamic)->Mass = 8.0f;
		AddCollider<WBoxColliderComponent>(*Crate);
		WEntity* const Ball = CreateEntityAt(Scene, "Ball", FVector(0.0, 1.0, 0.0), Crate);
		AddRigidBody(*Ball, EBodyMotion::Dynamic);
		AddCollider<WSphereColliderComponent>(*Ball)->Radius = 0.25f;
		WEntity* const Lift = CreateEntityAt(Scene, "Lift", FVector(-1.0, 2.0, 3.0));
		AddRigidBody(*Lift, EBodyMotion::Kinematic);
		AddCollider<WCapsuleColliderComponent>(*Lift);

		// The ball is below the crate, so it comes before the lift, whose entity was made before it.
		const std::vector<WEntity*> Entities = {Ground, Crate, Ball, Lift};
		const std::vector<EBodyMotion> Motions = {
			EBodyMotion::Static, EBodyMotion::Dynamic, EBodyMotion::Dynamic, EBodyMotion::Kinematic};
		const std::vector<float> Masses = {1.0f, 8.0f, 1.0f, 1.0f};
		std::vector<FTransform> Places;
		for (const WEntity* const Entity : Entities)
		{
			Places.push_back(Entity->GetWorldTransform());
		}

		Test.BeginPlay();
		CHECK(FindCalls({"AddBody"}).empty());
		Test.StepFrames(1);

		CHECK(FindCalls({"CreateScene", "AddBody"}) ==
			FCalls{"CreateScene", "AddBody 1", "AddBody 2", "AddBody 3", "AddBody 4"});
		const FVector Origin(2.0, 0.0, 3.0);
		for (std::size_t Index = 0; Index < Entities.size(); ++Index)
		{
			CAPTURE(Entities[Index]->GetName());
			const FPhysicsBodyDescription& Body = GetMadeBody(static_cast<int64>(Index) + 1);
			const WColliderComponent* const Collider = Entities[Index]->FindComponent<WColliderComponent>();
			REQUIRE(Collider != nullptr);
			CHECK(Body.Motion == Motions[Index]);
			CHECK(Body.Location == Places[Index].Location - Origin);
			CHECK(Body.Rotation == Places[Index].Rotation);
			CHECK(Body.Shapes == std::vector<FPhysicsShape>{MakeShapeOf(*Collider, Places[Index].Scale)});
			CHECK(Body.MassProperties == FPhysicsMassProperties::Compute(Masses[Index], Body.Shapes));
		}
		CHECK(GetPhysicsWarnings(Test.Capture).empty());
	}

	TEST_CASE("The physics steps once in every frame, after every component has ticked, for the length of a frame")
	{
		const FPhysicsTest Test;
		AddRigidBody(*CreateEntityAt(*Test.Scene.Get(), "Crate", FVector(0.0)), EBodyMotion::Dynamic);
		WEntity* const Clock = CreateEntityAt(*Test.Scene.Get(), "Clock", FVector(0.0));
		AddMover(*Clock, FVector(0.0))->Label = "Clock";
		FTestComponentStats::Get().OnTick = [](WTestComponent& Component)
		{
			FTestPhysicsRecord::Get().Calls.push_back("Tick " + Component.Label);
		};

		Test.BeginPlay();
		Test.StepFrames(2);

		CHECK(FindCalls({"Tick", "Step"}) == FCalls{"Tick Clock", "Step 0.25", "Tick Clock", "Step 0.25"});
	}

	TEST_CASE("The place of a dynamic body after a step is its entity's place in the world, also below a moved parent")
	{
		const FPhysicsTest Test;
		WEntity* const Cart = CreateEntityAt(*Test.Scene.Get(), "Cart", FVector(10.0, 0.0, 0.0));
		TurnAndSize(*Cart, Turn(90.0f, FVector3f(0.0f, 1.0f, 0.0f)), FVector3f(2.0f));
		AddMover(*Cart, FVector(0.0, 0.0, 4.0));
		WEntity* const Crate = CreateEntityAt(*Test.Scene.Get(), "Crate", FVector(1.0, 0.0, 0.0), Cart);
		AddRigidBody(*Crate, EBodyMotion::Dynamic);
		AddCollider<WSphereColliderComponent>(*Crate);

		// The cart moves a metre along Z in each frame, before the step, and the crate is two metres in front of it.
		// A rotation in single precision turns a little more or less than a quarter, hence the tolerances.
		Test.BeginPlay();
		Test.StepFrames(1);
		const FVector Origin(10.0, 0.0, -1.0);
		CHECK(IsNear(GetMadeBody(1).Location, FVector(0.0), 1.0e-5));

		FPhysicsBodyState Fallen;
		Fallen.Location = FVector(3.0, 5.0, -2.0);
		Fallen.Rotation = Turn(45.0f, FVector3f(1.0f, 0.0f, 0.0f));
		FTestPhysicsRecord::Get().StatesAfterNextStep[1] = Fallen;
		Test.StepFrames(1);

		const FTransform World = Crate->GetWorldTransform();
		CHECK(IsNear(World.Location, Origin + Fallen.Location, 1.0e-5));
		CHECK(IsSameRotation(World.Rotation, Fallen.Rotation));
		CHECK(IsNear(FVector(World.Scale), FVector(2.0), 1.0e-6));
		CHECK(Crate->GetRelativeTransform().Scale == FVector3f(1.0f));
		// The cart took the crate along before the step, which moved its body there.
		CHECK(FindCalls({"MoveBody"}).size() == 1);
		CHECK(GetPhysicsWarnings(Test.Capture).empty());
	}

	TEST_CASE("A dynamic body below a dynamic body is written after its parent, so both are where their bodies are")
	{
		const FPhysicsTest Test;
		WEntity* const Parent = CreateEntityAt(*Test.Scene.Get(), "Parent", FVector(0.0));
		AddRigidBody(*Parent, EBodyMotion::Dynamic);
		WEntity* const Child = CreateEntityAt(*Test.Scene.Get(), "Child", FVector(1.0, 0.0, 0.0), Parent);
		AddRigidBody(*Child, EBodyMotion::Dynamic);

		// The parent's body is 1 and the physics origin, and the child's is 2. A child written before its parent would
		// be carried off its body by the parent's write.
		Test.BeginPlay();
		Test.StepFrames(1);
		FPhysicsBodyState ParentState;
		ParentState.Location = FVector(0.0, 5.0, 0.0);
		FPhysicsBodyState ChildState;
		ChildState.Location = FVector(3.0, 0.0, 0.0);
		FTestPhysicsRecord::Get().StatesAfterNextStep[1] = ParentState;
		FTestPhysicsRecord::Get().StatesAfterNextStep[2] = ChildState;
		Test.StepFrames(1);

		CHECK(Parent->GetWorldLocation() == FVector(0.0, 5.0, 0.0));
		CHECK(Child->GetWorldLocation() == FVector(3.0, 0.0, 0.0));
		CHECK(Child->GetRelativeTransform().Location == FVector(3.0, -5.0, 0.0));
		CHECK(GetPhysicsWarnings(Test.Capture).empty());
	}

	TEST_CASE("A dynamic body below a turned and sized parent is not taken for moved in the next step")
	{
		// The last bit of a place ten billion kilometres away is about two millimetres.
		const FVector NearArm(1000.3, 20.7, -300.1);
		const FVector FarArm(1.0e13 + 0.3, 20.7, -1.0e13 - 0.1);
		for (const FVector& ArmLocation : {NearArm, FarArm})
		{
			CAPTURE(ArmLocation.x);
			const double Tolerance = ArmLocation == NearArm ? 1.0e-6 : 4.0e-3;
			const FPhysicsTest Test;
			WEntity* const Arm = CreateEntityAt(*Test.Scene.Get(), "Arm", ArmLocation);
			TurnAndSize(*Arm, Turn(37.0f, FVector3f(1.0f, 2.0f, 3.0f)), FVector3f(1.5f, 0.75f, 3.0f));
			WEntity* const Hand = CreateEntityAt(*Test.Scene.Get(), "Hand", FVector(0.3, 0.2, 0.1), Arm);
			AddRigidBody(*Hand, EBodyMotion::Dynamic);
			AddCollider<WSphereColliderComponent>(*Hand);
			const FVector Origin = glm::round(Hand->GetWorldLocation());

			Test.BeginPlay();
			Test.StepFrames(1);
			// The physics is given small numbers wherever the body is.
			CHECK(IsNear(GetMadeBody(1).Location, FVector(0.0), 0.5));
			FPhysicsBodyState Moved;
			Moved.Location = FVector(0.123, -0.456, 0.789);
			Moved.Rotation = Turn(20.0f, FVector3f(3.0f, 1.0f, 2.0f));
			FTestPhysicsRecord::Get().StatesAfterNextStep[1] = Moved;
			Test.StepFrames(1);

			// The entity holds its place below the parent a little apart from what was written to it.
			const FTransform Written = Hand->GetWorldTransform();
			REQUIRE((Written.Location != Origin + Moved.Location || Written.Rotation != Moved.Rotation));
			CHECK(IsNear(Written.Location, Origin + Moved.Location, Tolerance));
			Test.StepFrames(2);

			CHECK(FindCalls({"MoveBody"}).empty());
			CHECK(Hand->GetWorldTransform().Location == Written.Location);
			CHECK(Hand->GetWorldTransform().Rotation == Written.Rotation);
		}
	}

	TEST_CASE("A static body is never moved, and a kinematic body is given its entity's place before each step")
	{
		const FPhysicsTest Test;
		WEntity* const Wall = CreateEntityAt(*Test.Scene.Get(), "Wall", FVector(0.0));
		AddRigidBody(*Wall, EBodyMotion::Static);
		AddMover(*Wall, FVector(4.0, 0.0, 0.0));
		WEntity* const Lift = CreateEntityAt(*Test.Scene.Get(), "Lift", FVector(5.0, 0.0, 0.0));
		AddRigidBody(*Lift, EBodyMotion::Kinematic);
		AddMover(*Lift, FVector(0.0, 4.0, 0.0));

		// Each mover moves its entity a metre in a frame, before the step: the wall's first place is the origin.
		Test.BeginPlay();
		Test.StepFrames(2);

		CHECK(FindCalls({"MoveBody", "SetKinematicTarget", "Step"}) ==
			FCalls{"SetKinematicTarget 2 (4, 1, 0) (1, 0, 0, 0)",
				"Step 0.25",
				"SetKinematicTarget 2 (4, 2, 0) (1, 0, 0, 0)",
				"Step 0.25"});
		CHECK(Wall->GetWorldLocation() == FVector(2.0, 0.0, 0.0));
		CHECK(Lift->GetWorldLocation() == FVector(5.0, 2.0, 0.0));
	}

	TEST_CASE("An entity that something else moved between steps moves its dynamic body, which keeps its velocity")
	{
		const FPhysicsTest Test;
		WEntity* const Crate = CreateEntityAt(*Test.Scene.Get(), "Crate", FVector(10.0, 0.0, 0.0));
		WRigidBodyComponent* const Body = AddRigidBody(*Crate, EBodyMotion::Dynamic);

		// The crate's first place is the physics origin, from which the place that it is moved to is measured.
		Test.BeginPlay();
		Body->SetLinearVelocity(FVector3f(0.0f, 0.0f, 2.0f));
		Test.StepFrames(1);
		PutAt(*Crate, FVector(13.0, 0.0, 0.0));
		Test.StepFrames(2);

		CHECK(FindCalls({"MoveBody", "SetLinearVelocity", "Step"}) ==
			FCalls{"SetLinearVelocity 1 (0, 0, 2)",
				"Step 0.25",
				"MoveBody 1 (3, 0, 0) (1, 0, 0, 0)",
				"Step 0.25",
				"Step 0.25"});
		CHECK(Body->GetLinearVelocity() == FVector3f(0.0f, 0.0f, 2.0f));
		CHECK(Crate->GetWorldLocation() == FVector(13.0, 0.0, 0.0));
	}

	TEST_CASE("A body whose entity is put at a place that is not finite is neither moved nor steered there")
	{
		const FPhysicsTest Test;
		WEntity* const Crate = CreateEntityAt(*Test.Scene.Get(), "Crate", FVector(1.0, 0.0, 0.0));
		const WRigidBodyComponent* const CrateBody = AddRigidBody(*Crate, EBodyMotion::Dynamic);
		WEntity* const Lift = CreateEntityAt(*Test.Scene.Get(), "Lift", FVector(2.0, 0.0, 0.0));
		const WRigidBodyComponent* const LiftBody = AddRigidBody(*Lift, EBodyMotion::Kinematic);

		Test.BeginPlay();
		Test.StepFrames(1);
		PutAt(*Crate, FVector(std::numeric_limits<double>::quiet_NaN(), 0.0, 0.0));
		PutAt(*Lift, FVector(0.0, std::numeric_limits<double>::infinity(), 0.0));
		Test.StepFrames(2);

		CHECK(FindCalls({"MoveBody", "SetKinematicTarget"}) == FCalls{"SetKinematicTarget 2 (1, 0, 0) (1, 0, 0, 0)"});
		// The physics still places the dynamic body, and so puts its entity back where the body is.
		CHECK(Crate->GetWorldLocation() == FVector(1.0, 0.0, 0.0));
		CHECK(GetPhysicsWarnings(Test.Capture) ==
			FCalls{MakeWarning(*CrateBody, UnplacedWords), MakeWarning(*LiftBody, UnplacedWords)});
	}

	TEST_CASE("A body moved too far from the physics origin to be measured from it is neither moved nor steered there")
	{
		const FPhysicsTest Test;
		AddRigidBody(*CreateEntityAt(*Test.Scene.Get(), "Anchor", FVector(-1.0e308, 0.0, 0.0)), EBodyMotion::Static);
		WEntity* const Crate = CreateEntityAt(*Test.Scene.Get(), "Crate", FVector(-1.0e308, 1.0, 0.0));
		const WRigidBodyComponent* const CrateBody = AddRigidBody(*Crate, EBodyMotion::Dynamic);
		WEntity* const Lift = CreateEntityAt(*Test.Scene.Get(), "Lift", FVector(-1.0e308, 2.0, 0.0));
		const WRigidBodyComponent* const LiftBody = AddRigidBody(*Lift, EBodyMotion::Kinematic);

		Test.BeginPlay();
		Test.StepFrames(1);
		// Finite places, which measured from the origin at -1e308 metres are further than double precision holds.
		PutAt(*Crate, FVector(1.0e308, 1.0, 0.0));
		PutAt(*Lift, FVector(1.0e308, 2.0, 0.0));
		Test.StepFrames(2);

		CHECK(FindCalls({"MoveBody", "SetKinematicTarget"}) == FCalls{"SetKinematicTarget 3 (0, 2, 0) (1, 0, 0, 0)"});
		CHECK(Crate->GetWorldLocation() == FVector(-1.0e308, 1.0, 0.0));
		CHECK(GetPhysicsWarnings(Test.Capture) ==
			FCalls{MakeWarning(*CrateBody, UnplacedWords), MakeWarning(*LiftBody, UnplacedWords)});
	}

	TEST_CASE("The rotations that a physics scene is given are made of unit length, and the entity's own are compared")
	{
		const FPhysicsTest Test;
		// Entities at the root keep the rotations that they are given: these are 2^100, 5 and 1.00001 long, the first
		// so long that its square is more than single precision holds, the last further from unit length than rounding
		// takes a rotation.
		WEntity* const Wall = CreateEntityAt(*Test.Scene.Get(), "Wall", FVector(0.0));
		TurnAndSize(*Wall, FQuat(0.0f, 0.0f, std::ldexp(1.0f, 100), 0.0f), FVector3f(1.0f));
		AddRigidBody(*Wall, EBodyMotion::Static);
		WEntity* const Crate = CreateEntityAt(*Test.Scene.Get(), "Crate", FVector(1.0, 0.0, 0.0));
		TurnAndSize(*Crate, FQuat(3.0f, 4.0f, 0.0f, 0.0f), FVector3f(1.0f));
		AddRigidBody(*Crate, EBodyMotion::Dynamic);
		WEntity* const Lift = CreateEntityAt(*Test.Scene.Get(), "Lift", FVector(2.0, 0.0, 0.0));
		TurnAndSize(*Lift, FQuat(0.0f, 0.0f, 0.0f, -1.00001f), FVector3f(1.0f));
		AddRigidBody(*Lift, EBodyMotion::Kinematic);

		Test.BeginPlay();
		Test.StepFrames(1);
		CHECK(GetMadeBody(1).Rotation == FQuat(0.0f, 0.0f, 1.0f, 0.0f));
		CHECK(GetMadeBody(2).Rotation == FQuat(0.6f, 0.8f, 0.0f, 0.0f));
		CHECK(GetMadeBody(3).Rotation == FQuat(0.0f, 0.0f, 0.0f, -1.0f));
		// The physics writes the crate's rotation of unit length to its entity, which is no move: what is compared is
		// what the entity gave back. A rotation half a unit long that is given to it after is one.
		CHECK(Crate->GetRelativeTransform().Rotation == FQuat(0.6f, 0.8f, 0.0f, 0.0f));
		Test.StepFrames(1);
		TurnAndSize(*Crate, FQuat(0.0f, 0.0f, 0.0f, 0.5f), FVector3f(1.0f));
		Test.StepFrames(1);

		CHECK(FindCalls({"MoveBody", "SetKinematicTarget", "Step"}) ==
			FCalls{"SetKinematicTarget 3 (2, 0, 0) (0, 0, 0, -1)",
				"Step 0.25",
				"SetKinematicTarget 3 (2, 0, 0) (0, 0, 0, -1)",
				"Step 0.25",
				"MoveBody 2 (1, 0, 0) (0, 0, 0, 1)",
				"SetKinematicTarget 3 (2, 0, 0) (0, 0, 0, -1)",
				"Step 0.25"});
		CHECK(Lift->GetRelativeTransform().Rotation == FQuat(0.0f, 0.0f, 0.0f, -1.00001f));
		CHECK(GetPhysicsWarnings(Test.Capture).empty());
	}

	TEST_CASE("An entity turned by a rotation with an infinite component gets no body until its rotation has a length")
	{
		const FPhysicsTest Test;
		WEntity* const Crate = CreateEntityAt(*Test.Scene.Get(), "Crate", FVector(0.0));
		TurnAndSize(*Crate, FQuat(std::numeric_limits<float>::infinity(), 0.0f, 0.0f, 0.0f), FVector3f(1.0f));
		const WRigidBodyComponent* const Body = AddRigidBody(*Crate, EBodyMotion::Dynamic);

		Test.BeginPlay();
		Test.StepFrames(2);
		CHECK(FindCalls({"AddBody"}).empty());
		TurnAndSize(*Crate, FQuat(1.0f, 0.0f, 0.0f, 0.0f), FVector3f(1.0f));
		Test.StepFrames(1);

		CHECK(FindCalls({"AddBody"}) == FCalls{"AddBody 1"});
		CHECK(GetMadeBody(1).Rotation == FQuat(1.0f, 0.0f, 0.0f, 0.0f));
		CHECK(GetPhysicsWarnings(Test.Capture) == FCalls{MakeWarning(*Body, UnplacedWords)});
	}

	TEST_CASE("A body whose entity is turned by a rotation without a length is neither made, moved nor steered")
	{
		const FPhysicsTest Test;
		const FQuat NoRotation(0.0f, 0.0f, 0.0f, 0.0f);
		WEntity* const Crate = CreateEntityAt(*Test.Scene.Get(), "Crate", FVector(0.0));
		TurnAndSize(*Crate, NoRotation, FVector3f(1.0f));
		const WRigidBodyComponent* const CrateBody = AddRigidBody(*Crate, EBodyMotion::Dynamic);
		WEntity* const Ball = CreateEntityAt(*Test.Scene.Get(), "Ball", FVector(1.0, 0.0, 0.0));
		const WRigidBodyComponent* const BallBody = AddRigidBody(*Ball, EBodyMotion::Dynamic);
		WEntity* const Lift = CreateEntityAt(*Test.Scene.Get(), "Lift", FVector(2.0, 0.0, 0.0));
		const WRigidBodyComponent* const LiftBody = AddRigidBody(*Lift, EBodyMotion::Kinematic);

		// The ball's body is the first that is made, at the physics origin.
		Test.BeginPlay();
		Test.StepFrames(1);
		CHECK(FindCalls({"AddBody"}) == FCalls{"AddBody 1", "AddBody 2"});
		TurnAndSize(*Ball, NoRotation, FVector3f(1.0f));
		TurnAndSize(*Lift, NoRotation, FVector3f(1.0f));
		// A rotation so short that its square is zero in single precision has a length all the same.
		TurnAndSize(*Crate, FQuat(std::ldexp(1.0f, -100), 0.0f, 0.0f, 0.0f), FVector3f(1.0f));
		Test.StepFrames(2);

		CHECK(FindCalls({"AddBody", "MoveBody", "SetKinematicTarget"}) ==
			FCalls{"AddBody 1", "AddBody 2", "SetKinematicTarget 2 (1, 0, 0) (1, 0, 0, 0)", "AddBody 3"});
		CHECK(GetMadeBody(3).Rotation == FQuat(1.0f, 0.0f, 0.0f, 0.0f));
		CHECK(GetMadeBody(3).Location == FVector(-1.0, 0.0, 0.0));
		// The physics still turns the ball, and so gives its entity back the rotation of its body.
		CHECK(Ball->GetRelativeTransform().Rotation == FQuat(1.0f, 0.0f, 0.0f, 0.0f));
		CHECK(GetPhysicsWarnings(Test.Capture) ==
			FCalls{MakeWarning(*CrateBody, UnplacedWords),
				MakeWarning(*BallBody, UnplacedWords),
				MakeWarning(*LiftBody, UnplacedWords)});
	}

	TEST_CASE("A force given in Tick reaches the step of its frame and lasts one step, and an impulse is given once")
	{
		const FPhysicsTest Test;
		WEntity* const Crate = CreateEntityAt(*Test.Scene.Get(), "Crate", FVector(0.0));
		WRigidBodyComponent* const Body = AddRigidBody(*Crate, EBodyMotion::Dynamic);
		AddMover(*Crate, FVector(0.0));
		FTestComponentStats::Get().OnTick = [Body](WTestComponent& Component)
		{
			if (Component.GetScene()->GetPlayedFrameCount() == 2)
			{
				Body->AddForce(FVector3f(0.0f, 10.0f, 0.0f));
				Body->AddForce(FVector3f(1.0f, 0.0f, 0.0f));
				Body->AddImpulse(FVector3f(0.0f, 0.0f, 3.0f));
			}
			FTestPhysicsRecord::Get().Calls.emplace_back("Tick");
		};

		Test.BeginPlay();
		Test.StepFrames(3);

		CHECK(FindCalls({"Tick", "AddForce", "AddImpulse", "Step"}) ==
			FCalls{"Tick",
				"Step 0.25",
				"Tick",
				"AddImpulse 1 (0, 0, 3)",
				"AddForce 1 (1, 10, 0)",
				"Step 0.25",
				"Tick",
				"Step 0.25"});
	}

	TEST_CASE("A velocity set after an impulse takes its place, and an impulse given after a velocity adds to it")
	{
		const FPhysicsTest Test;
		WRigidBodyComponent* const Body =
			AddRigidBody(*CreateEntityAt(*Test.Scene.Get(), "Crate", FVector(0.0)), EBodyMotion::Dynamic);

		Test.BeginPlay();
		Test.StepFrames(1);
		Body->AddImpulse(FVector3f(1.0f, 0.0f, 0.0f));
		Body->SetLinearVelocity(FVector3f(0.0f, 2.0f, 0.0f));
		Body->AddImpulse(FVector3f(0.0f, 0.0f, 3.0f));
		Test.StepFrames(1);

		CHECK(FindCalls({"SetLinearVelocity", "AddImpulse"}) ==
			FCalls{"SetLinearVelocity 1 (0, 2, 0)", "AddImpulse 1 (0, 0, 3)"});
	}

	TEST_CASE("Velocities set in BeginPlay are given to the body when it is made, and said back until then")
	{
		const FPhysicsTest Test;
		WEntity* const Crate = CreateEntityAt(*Test.Scene.Get(), "Crate", FVector(0.0));
		WRigidBodyComponent* const Body = AddRigidBody(*Crate, EBodyMotion::Dynamic);
		Crate->AddComponent<WTestComponent>();
		FTestComponentStats::Get().OnBeginPlay = [Body](WTestComponent&)
		{
			Body->SetLinearVelocity(FVector3f(1.0f, 2.0f, 3.0f));
			Body->SetAngularVelocity(FVector3f(0.0f, 1.0f, 0.0f));
		};

		Test.BeginPlay();
		CHECK(Body->GetLinearVelocity() == FVector3f(1.0f, 2.0f, 3.0f));
		CHECK(Body->GetAngularVelocity() == FVector3f(0.0f, 1.0f, 0.0f));
		Test.StepFrames(1);

		CHECK(FindCalls({"AddBody", "SetLinearVelocity", "SetAngularVelocity", "Step"}) ==
			FCalls{"AddBody 1", "SetLinearVelocity 1 (1, 2, 3)", "SetAngularVelocity 1 (0, 1, 0)", "Step 0.25"});
		CHECK(Body->GetLinearVelocity() == FVector3f(1.0f, 2.0f, 3.0f));
		CHECK(Body->GetAngularVelocity() == FVector3f(0.0f, 1.0f, 0.0f));
	}

	TEST_CASE("The velocities that a rigid body says are its body's after each step")
	{
		const FPhysicsTest Test;
		WRigidBodyComponent* const Body =
			AddRigidBody(*CreateEntityAt(*Test.Scene.Get(), "Crate", FVector(0.0)), EBodyMotion::Dynamic);

		Test.BeginPlay();
		Test.StepFrames(1);
		FPhysicsBodyState Falling;
		Falling.LinearVelocity = FVector3f(0.0f, -2.5f, 0.0f);
		Falling.AngularVelocity = FVector3f(0.5f, 0.0f, 0.0f);
		FTestPhysicsRecord::Get().StatesAfterNextStep[1] = Falling;
		Test.StepFrames(1);

		CHECK(Body->GetLinearVelocity() == Falling.LinearVelocity);
		CHECK(Body->GetAngularVelocity() == Falling.AngularVelocity);
	}

	TEST_CASE("The velocities that a kinematic rigid body says are its body's after each step")
	{
		const FPhysicsTest Test;
		WRigidBodyComponent* const Body =
			AddRigidBody(*CreateEntityAt(*Test.Scene.Get(), "Lift", FVector(0.0)), EBodyMotion::Kinematic);

		Test.BeginPlay();
		Test.StepFrames(1);
		FPhysicsBodyState Rising;
		Rising.LinearVelocity = FVector3f(0.0f, 2.0f, 0.0f);
		Rising.AngularVelocity = FVector3f(0.0f, 0.0f, 1.5f);
		FTestPhysicsRecord::Get().StatesAfterNextStep[1] = Rising;
		Test.StepFrames(1);

		CHECK(Body->GetLinearVelocity() == Rising.LinearVelocity);
		CHECK(Body->GetAngularVelocity() == Rising.AngularVelocity);
	}

	TEST_CASE("What a rigid body is given before a game reaches its body, and what is left is forgotten when it ends")
	{
		const FPhysicsTest Test;
		WRigidBodyComponent* const Body =
			AddRigidBody(*CreateEntityAt(*Test.Scene.Get(), "Crate", FVector(0.0)), EBodyMotion::Dynamic);
		Body->SetLinearVelocity(FVector3f(0.0f, 4.0f, 0.0f));
		Body->AddImpulse(FVector3f(1.0f, 0.0f, 0.0f));

		Test.BeginPlay();
		Test.StepFrames(1);
		CHECK(FindCalls({"SetLinearVelocity", "AddImpulse", "Step"}) ==
			FCalls{"SetLinearVelocity 1 (0, 4, 0)", "AddImpulse 1 (1, 0, 0)", "Step 0.25"});
		CHECK(Body->GetLinearVelocity() == FVector3f(0.0f, 4.0f, 0.0f));

		// What is given after the last step of a game waits for a body that no step makes.
		Body->SetAngularVelocity(FVector3f(0.0f, 0.0f, 2.0f));
		Body->AddForce(FVector3f(0.0f, 1.0f, 0.0f));
		Test.Scene->EndPlay();
		CHECK(Body->GetLinearVelocity() == FVector3f(0.0f));
		CHECK(Body->GetAngularVelocity() == FVector3f(0.0f));

		// So the next game in the scene begins with nothing of the last.
		FTestPhysicsRecord::Get().Calls.clear();
		Test.BeginPlay();
		Test.StepFrames(1);
		CHECK(FindCalls({"SetLinearVelocity", "SetAngularVelocity", "AddImpulse", "AddForce"}).empty());
		CHECK(FindCalls({"AddBody"}) == FCalls{"AddBody 1"});
	}

	TEST_CASE(
		"Impulses and velocities given before an entity is placed reach the body that is made, and a force does not")
	{
		const FPhysicsTest Test;
		WEntity* const Crate =
			CreateEntityAt(*Test.Scene.Get(), "Crate", FVector(std::numeric_limits<double>::quiet_NaN(), 0.0, 0.0));
		WRigidBodyComponent* const Body = AddRigidBody(*Crate, EBodyMotion::Dynamic);

		// The entity is not placed for two steps, which make no body: the force lasts the first of them only.
		Test.BeginPlay();
		Body->SetLinearVelocity(FVector3f(0.0f, 4.0f, 0.0f));
		Body->SetAngularVelocity(FVector3f(0.0f, 0.0f, 2.0f));
		Body->AddImpulse(FVector3f(1.0f, 0.0f, 0.0f));
		Body->AddForce(FVector3f(0.0f, 9.0f, 0.0f));
		Test.StepFrames(2);
		CHECK(FindCalls({"AddBody"}).empty());
		PutAt(*Crate, FVector(1.0, 2.0, 3.0));
		Test.StepFrames(1);

		CHECK(FindCalls({"AddBody", "SetLinearVelocity", "SetAngularVelocity", "AddImpulse", "AddForce", "Step"}) ==
			FCalls{"Step 0.25",
				"Step 0.25",
				"AddBody 1",
				"SetLinearVelocity 1 (0, 4, 0)",
				"SetAngularVelocity 1 (0, 0, 2)",
				"AddImpulse 1 (1, 0, 0)",
				"Step 0.25"});
		CHECK(GetPhysicsWarnings(Test.Capture) == FCalls{MakeWarning(*Body, UnplacedWords)});
	}

	TEST_CASE("What a static or a kinematic rigid body is pushed with and given as velocities is dropped at the step")
	{
		const FPhysicsTest Test;
		WRigidBodyComponent* const Wall =
			AddRigidBody(*CreateEntityAt(*Test.Scene.Get(), "Wall", FVector(0.0)), EBodyMotion::Static);
		WRigidBodyComponent* const Lift =
			AddRigidBody(*CreateEntityAt(*Test.Scene.Get(), "Lift", FVector(2.0, 0.0, 0.0)), EBodyMotion::Kinematic);

		Test.BeginPlay();
		Test.StepFrames(1);
		for (WRigidBodyComponent* const Body : {Wall, Lift})
		{
			Body->AddForce(FVector3f(0.0f, 1.0f, 0.0f));
			Body->AddImpulse(FVector3f(1.0f, 0.0f, 0.0f));
			Body->SetLinearVelocity(FVector3f(0.0f, 2.0f, 0.0f));
			Body->SetAngularVelocity(FVector3f(0.0f, 0.0f, 3.0f));
		}
		Test.StepFrames(2);

		CHECK(FindCalls({"AddForce", "AddImpulse", "SetLinearVelocity", "SetAngularVelocity"}) == FCalls{});
		CHECK(GetPhysicsWarnings(Test.Capture).empty());
	}

	TEST_CASE("The motion and mass that a script sets in BeginPlay reach the body")
	{
		const FPhysicsTest Test;
		WEntity* const Lift = CreateEntityAt(*Test.Scene.Get(), "Lift", FVector(0.0));
		WRigidBodyComponent* const Body = AddRigidBody(*Lift, EBodyMotion::Dynamic);
		Lift->AddComponent<WTestComponent>();
		FTestComponentStats::Get().OnBeginPlay = [Body](WTestComponent&)
		{
			Body->Motion = EBodyMotion::Kinematic;
			Body->Mass = 30.0f;
		};

		Test.BeginPlay();
		Test.StepFrames(2);

		CHECK(GetMadeBody(1).Motion == EBodyMotion::Kinematic);
		CHECK(GetMadeBody(1).MassProperties.Mass == 30.0);
		CHECK(GetPhysicsWarnings(Test.Capture).empty());
	}

	TEST_CASE("A change to motion, mass, colliders or scale after the body is made is warned once, and the body stays")
	{
		const FPhysicsTest Test;
		WScene& Scene = *Test.Scene.Get();
		WRigidBodyComponent* const Spinner =
			AddRigidBody(*CreateEntityAt(Scene, "Spinner", FVector(0.0)), EBodyMotion::Dynamic);
		WRigidBodyComponent* const Anvil =
			AddRigidBody(*CreateEntityAt(Scene, "Anvil", FVector(2.0, 0.0, 0.0)), EBodyMotion::Dynamic);
		WEntity* const Crate = CreateEntityAt(Scene, "Crate", FVector(4.0, 0.0, 0.0));
		const WRigidBodyComponent* const CrateBody = AddRigidBody(*Crate, EBodyMotion::Dynamic);
		WBoxColliderComponent* const CrateBox = AddCollider<WBoxColliderComponent>(*Crate);
		WEntity* const Giant = CreateEntityAt(Scene, "Giant", FVector(6.0, 0.0, 0.0));
		const WRigidBodyComponent* const GiantBody = AddRigidBody(*Giant, EBodyMotion::Dynamic);
		AddCollider<WBoxColliderComponent>(*Giant);
		WEntity* const Lamp = CreateEntityAt(Scene, "Lamp", FVector(8.0, 0.0, 0.0));
		const WRigidBodyComponent* const LampBody = AddRigidBody(*Lamp, EBodyMotion::Static);
		AddRigidBody(*CreateEntityAt(Scene, "Steady", FVector(10.0, 0.0, 0.0)), EBodyMotion::Dynamic);

		Test.BeginPlay();
		Test.StepFrames(1);
		const std::vector<FPhysicsBodyDescription> MadeBodies = FTestPhysicsRecord::Get().MadeBodies;
		Spinner->Motion = EBodyMotion::Static;
		Anvil->Mass = 50.0f;
		CrateBox->HalfExtents = FVector3f(2.0f);
		TurnAndSize(*Giant, Giant->GetRelativeTransform().Rotation, FVector3f(3.0f));
		AddCollider<WSphereColliderComponent>(*Lamp);
		Test.StepFrames(1);
		Spinner->Mass = 2.0f;
		Test.StepFrames(2);

		CHECK(GetPhysicsWarnings(Test.Capture) ==
			FCalls{MakeWarning(*Spinner, std::string("its motion").append(ChangedWords)),
				MakeWarning(*Anvil, std::string("its mass").append(ChangedWords)),
				MakeWarning(*CrateBody, std::string("its colliders").append(ChangedWords)),
				MakeWarning(*GiantBody, std::string("the scale of its entity").append(ChangedWords)),
				MakeWarning(*LampBody, std::string("its colliders").append(ChangedWords))});
		CHECK(FindCalls({"AddBody", "RemoveBody"}).size() == 6);
		CHECK(FTestPhysicsRecord::Get().MadeBodies == MadeBodies);
	}

	TEST_CASE("Several changes to one body are named in one warning")
	{
		const FPhysicsTest Test;
		WEntity* const Crate = CreateEntityAt(*Test.Scene.Get(), "Crate", FVector(0.0));
		WRigidBodyComponent* const Body = AddRigidBody(*Crate, EBodyMotion::Dynamic);

		Test.BeginPlay();
		Test.StepFrames(1);
		Body->Motion = EBodyMotion::Kinematic;
		Body->Mass = 3.0f;
		AddCollider<WSphereColliderComponent>(*Crate);
		TurnAndSize(*Crate, Crate->GetRelativeTransform().Rotation, FVector3f(2.0f));
		Test.StepFrames(1);

		CHECK(GetPhysicsWarnings(Test.Capture) ==
			FCalls{MakeWarning(*Body,
				std::string("its motion, its mass, its colliders and the scale of its entity").append(ChangedWords))});
	}

	TEST_CASE("A body whose motion is changed during a game goes on with the motion that it was made with")
	{
		const FPhysicsTest Test;
		WEntity* const Crate = CreateEntityAt(*Test.Scene.Get(), "Crate", FVector(0.0));
		WRigidBodyComponent* const CrateBody = AddRigidBody(*Crate, EBodyMotion::Dynamic);
		WEntity* const Lift = CreateEntityAt(*Test.Scene.Get(), "Lift", FVector(2.0, 0.0, 0.0));
		WRigidBodyComponent* const LiftBody = AddRigidBody(*Lift, EBodyMotion::Kinematic);

		// The crate's body, 1, is the physics origin. After the change the dynamic crate is still written where its
		// body falls to, and is given no target, and the kinematic lift is still given one and not written.
		Test.BeginPlay();
		Test.StepFrames(1);
		CrateBody->Motion = EBodyMotion::Kinematic;
		LiftBody->Motion = EBodyMotion::Dynamic;
		FPhysicsBodyState Fallen;
		Fallen.Location = FVector(0.0, -1.0, 0.0);
		FPhysicsBodyState Thrown;
		Thrown.Location = FVector(5.0, 5.0, 5.0);
		FTestPhysicsRecord::Get().StatesAfterNextStep[1] = Fallen;
		FTestPhysicsRecord::Get().StatesAfterNextStep[2] = Thrown;
		Test.StepFrames(1);

		CHECK(FindCalls({"MoveBody", "SetKinematicTarget", "Step"}) ==
			FCalls{"SetKinematicTarget 2 (2, 0, 0) (1, 0, 0, 0)",
				"Step 0.25",
				"SetKinematicTarget 2 (2, 0, 0) (1, 0, 0, 0)",
				"Step 0.25"});
		CHECK(Crate->GetWorldLocation() == FVector(0.0, -1.0, 0.0));
		CHECK(Lift->GetWorldLocation() == FVector(2.0, 0.0, 0.0));
		CHECK(GetPhysicsWarnings(Test.Capture) ==
			FCalls{MakeWarning(*CrateBody, std::string("its motion").append(ChangedWords)),
				MakeWarning(*LiftBody, std::string("its motion").append(ChangedWords))});
	}

	TEST_CASE("A change to a mesh collider's mesh, to the geometry of its mesh or to its own values is warned once")
	{
		const FPhysicsTest Test;
		std::vector<WMeshColliderComponent*> Colliders;
		for (const std::string_view Name : {"Swapped", "Rebuilt", "Slippery"})
		{
			WEntity* const Floor = CreateEntityAt(
				*Test.Scene.Get(), std::string(Name), FVector(5.0 * static_cast<double>(Colliders.size()), 0.0, 0.0));
			AddRigidBody(*Floor, EBodyMotion::Static);
			WMeshColliderComponent* const Collider = AddCollider<WMeshColliderComponent>(*Floor);
			Collider->Mesh = MakeTriangleMesh();
			Colliders.push_back(Collider);
		}

		Test.BeginPlay();
		Test.StepFrames(1);
		// Another mesh of the same triangles, and the same geometry given again, are changes too: which mesh a collider
		// has and which version of its geometry is what is compared, never the corners, which making a shape copies.
		Colliders[0]->Mesh = MakeTriangleMesh();
		WStaticMesh* const Rebuilt = Colliders[1]->Mesh.Get();
		const std::vector<FStaticMeshVertex> Vertices = Rebuilt->GetVertices();
		const std::vector<uint32> Indices = Rebuilt->GetIndices();
		std::string Error;
		REQUIRE_MESSAGE(Rebuilt->SetGeometry(Vertices, Indices, Error), Error);
		Colliders[2]->Friction = 0.9f;
		Test.StepFrames(1);
		// Changed again, each is not warned about again.
		Colliders[0]->Mesh = MakeTriangleMesh();
		REQUIRE_MESSAGE(Rebuilt->SetGeometry(Vertices, Indices, Error), Error);
		Colliders[2]->Friction = 0.1f;
		Test.StepFrames(1);

		std::vector<std::string> Expected;
		for (const WMeshColliderComponent* const Collider : Colliders)
		{
			const WRigidBodyComponent* const RigidBody = Collider->GetOwner()->FindComponent<WRigidBodyComponent>();
			REQUIRE(RigidBody != nullptr);
			Expected.push_back(MakeWarning(*RigidBody, std::string("its colliders").append(ChangedWords)));
		}
		CHECK(GetPhysicsWarnings(Test.Capture) == Expected);
	}

	TEST_CASE("A rigid body attached during a game gets a body in the next step, and loses it when it is removed")
	{
		const FPhysicsTest Test;
		AddRigidBody(*CreateEntityAt(*Test.Scene.Get(), "Ground", FVector(0.0)), EBodyMotion::Static);
		WEntity* const Crate = CreateEntityAt(*Test.Scene.Get(), "Crate", FVector(0.0, 2.0, 0.0));
		Crate->AddComponent<WTestComponent>()->Label = "Watcher";

		Test.BeginPlay();
		Test.StepFrames(1);
		WRigidBodyComponent* const Body = AddRigidBody(*Crate, EBodyMotion::Dynamic);
		CHECK(FindCalls({"AddBody"}) == FCalls{"AddBody 1"});
		Test.StepFrames(1);
		CHECK(FindCalls({"AddBody"}) == FCalls{"AddBody 1", "AddBody 2"});

		FTestComponentStats::Get().Events.clear();
		REQUIRE(Crate->RemoveComponent(Body));
		CHECK(FindCalls({"RemoveBody"}) == FCalls{"RemoveBody 2"});
		Test.StepFrames(1);

		CHECK(FindCalls({"AddBody", "RemoveBody"}) == FCalls{"AddBody 1", "AddBody 2", "RemoveBody 2"});
		CHECK(FTestComponentStats::Get().Events.empty());
		REQUIRE(FTestPhysicsRecord::Get().LiveScenes.size() == 1);
		CHECK(FTestPhysicsRecord::Get().LiveScenes.front()->GetBodyCount() == 1);
	}

	TEST_CASE("A rigid body attached in a Tick gets its body in the step of the next frame, once it has begun play")
	{
		const FPhysicsTest Test;
		WEntity* const Crate = CreateEntityAt(*Test.Scene.Get(), "Crate", FVector(0.0));
		AddMover(*Crate, FVector(0.0));
		FTestComponentStats::Get().OnTick = [Crate](WTestComponent&)
		{
			if (Crate->FindComponent<WRigidBodyComponent>() == nullptr)
			{
				Crate->AddComponent<WRigidBodyComponent>();
			}
			FTestPhysicsRecord::Get().Calls.emplace_back("Tick");
		};

		// It begins play at the start of the second frame, so that what its BeginPlay would set reaches the body.
		Test.BeginPlay();
		Test.StepFrames(2);

		CHECK(FindCalls({"Tick", "AddBody", "Step"}) == FCalls{"Tick", "Step 0.25", "Tick", "AddBody 1", "Step 0.25"});
		CHECK(GetPhysicsWarnings(Test.Capture).empty());
	}

	TEST_CASE("A collider on an entity without a rigid body is warned about once and makes nothing")
	{
		const FPhysicsTest Test;
		WEntity* const Rock = CreateEntityAt(*Test.Scene.Get(), "Rock", FVector(0.0));
		const WSphereColliderComponent* const Collider = AddCollider<WSphereColliderComponent>(*Rock);

		Test.BeginPlay();
		Test.StepFrames(2);

		CHECK(FindCalls({"AddBody"}).empty());
		CHECK(GetPhysicsWarnings(Test.Capture) ==
			FCalls{MakeWarning(*Collider, "the collider does nothing, because its entity has no rigid body")});
	}

	TEST_CASE("A second rigid body of an entity is warned about once and does nothing")
	{
		const FPhysicsTest Test;
		WEntity* const Crate = CreateEntityAt(*Test.Scene.Get(), "Crate", FVector(0.0));
		AddRigidBody(*Crate, EBodyMotion::Dynamic);
		WRigidBodyComponent* const Second = AddRigidBody(*Crate, EBodyMotion::Static);
		Second->Mass = 5.0f;

		Test.BeginPlay();
		Second->AddForce(FVector3f(0.0f, 1.0f, 0.0f));
		Test.StepFrames(2);

		CHECK(FindCalls({"AddBody", "AddForce"}) == FCalls{"AddBody 1"});
		CHECK(GetMadeBody(1).Motion == EBodyMotion::Dynamic);
		CHECK(GetMadeBody(1).MassProperties.Mass == 1.0);
		CHECK(GetPhysicsWarnings(Test.Capture) ==
			FCalls{MakeWarning(*Second, "the rigid body does nothing, because its entity has a rigid body before it")});
	}

	TEST_CASE("A mesh collider is left out of a dynamic body with a warning, and gives a static body its triangles")
	{
		const FPhysicsTest Test;
		WStaticMesh* const Mesh = MakeTriangleMesh();
		WEntity* const Floor = CreateEntityAt(*Test.Scene.Get(), "Floor", FVector(0.0));
		TurnAndSize(*Floor, FQuat(1.0f, 0.0f, 0.0f, 0.0f), FVector3f(2.0f, 1.0f, 2.0f));
		AddRigidBody(*Floor, EBodyMotion::Static);
		AddCollider<WMeshColliderComponent>(*Floor)->Mesh = Mesh;
		WEntity* const Bowl = CreateEntityAt(*Test.Scene.Get(), "Bowl", FVector(0.0, 3.0, 0.0));
		AddRigidBody(*Bowl, EBodyMotion::Dynamic);
		WMeshColliderComponent* const BowlMesh = AddCollider<WMeshColliderComponent>(*Bowl);
		BowlMesh->Mesh = Mesh;
		AddCollider<WSphereColliderComponent>(*Bowl);

		Test.BeginPlay();
		Test.StepFrames(1);

		const FPhysicsBodyDescription& FloorBody = GetMadeBody(1);
		REQUIRE(FloorBody.Shapes.size() == 1);
		CHECK(FloorBody.Shapes[0].Kind == EPhysicsShapeKind::Mesh);
		CHECK(FloorBody.Shapes[0].Vertices ==
			std::vector<FVector3f>{
				FVector3f(2.0f, 0.0f, 0.0f), FVector3f(0.0f, 2.0f, 0.0f), FVector3f(0.0f, 0.0f, 6.0f)});
		CHECK(FloorBody.Shapes[0].Indices == std::vector<uint32>{0, 1, 2});
		const FPhysicsBodyDescription& BowlBody = GetMadeBody(2);
		REQUIRE(BowlBody.Shapes.size() == 1);
		CHECK(BowlBody.Shapes[0].Kind == EPhysicsShapeKind::Sphere);
		CHECK(GetPhysicsWarnings(Test.Capture) ==
			FCalls{MakeWarning(*BowlMesh,
				"the collider is left out: a mesh has no inside, and shapes only a body that is static or kinematic")});
	}

	TEST_CASE("A mesh collider gives a kinematic body its triangles, as it gives a static one")
	{
		const FPhysicsTest Test;
		WEntity* const Lift = CreateEntityAt(*Test.Scene.Get(), "Lift", FVector(0.0));
		AddRigidBody(*Lift, EBodyMotion::Kinematic);
		AddCollider<WMeshColliderComponent>(*Lift)->Mesh = MakeTriangleMesh();

		Test.BeginPlay();
		Test.StepFrames(1);

		const FPhysicsBodyDescription& LiftBody = GetMadeBody(1);
		REQUIRE(LiftBody.Shapes.size() == 1);
		CHECK(LiftBody.Shapes[0].Kind == EPhysicsShapeKind::Mesh);
		CHECK(LiftBody.Shapes[0].Vertices ==
			std::vector<FVector3f>{
				FVector3f(1.0f, 0.0f, 0.0f), FVector3f(0.0f, 2.0f, 0.0f), FVector3f(0.0f, 0.0f, 3.0f)});
		CHECK(LiftBody.Shapes[0].Indices == std::vector<uint32>{0, 1, 2});
		CHECK(GetPhysicsWarnings(Test.Capture).empty());
	}

	TEST_CASE("Colliders are sized by the world scale of their entity without its sign, and stay round")
	{
		const FPhysicsTest Test;
		WEntity* const Stretch = CreateEntityAt(*Test.Scene.Get(), "Stretch", FVector(0.0));
		TurnAndSize(*Stretch, FQuat(1.0f, 0.0f, 0.0f, 0.0f), FVector3f(2.0f, 1.0f, 1.0f));
		WEntity* const Thing = CreateEntityAt(*Test.Scene.Get(), "Thing", FVector(0.0), Stretch);
		TurnAndSize(*Thing, FQuat(1.0f, 0.0f, 0.0f, 0.0f), FVector3f(-1.0f, 3.0f, 0.5f));
		AddRigidBody(*Thing, EBodyMotion::Dynamic);
		AddCollider<WBoxColliderComponent>(*Thing)->HalfExtents = FVector3f(1.0f);
		AddCollider<WSphereColliderComponent>(*Thing)->Radius = 1.0f;
		WCapsuleColliderComponent* const Capsule = AddCollider<WCapsuleColliderComponent>(*Thing);
		Capsule->Radius = 1.0f;
		Capsule->Height = 2.0f;

		Test.BeginPlay();
		Test.StepFrames(1);

		const FPhysicsBodyDescription& Body = GetMadeBody(1);
		REQUIRE(Body.Shapes.size() == 3);
		CHECK(Body.Shapes[0].HalfExtents == FVector3f(2.0f, 3.0f, 0.5f));
		CHECK(Body.Shapes[1].Radius == 3.0f);
		CHECK(Body.Shapes[2].Radius == 2.0f);
		CHECK(Body.Shapes[2].Height == 6.0f);
	}

	TEST_CASE("A size that is not finite and above zero leaves its collider out, and such a mass is a kilogram")
	{
		const FPhysicsTest Test;
		WEntity* const Feather = CreateEntityAt(*Test.Scene.Get(), "Feather", FVector(0.0));
		WRigidBodyComponent* const FeatherBody = AddRigidBody(*Feather, EBodyMotion::Dynamic);
		FeatherBody->Mass = 0.0f;
		WBoxColliderComponent* const Flat = AddCollider<WBoxColliderComponent>(*Feather);
		Flat->HalfExtents = FVector3f(0.0f, 1.0f, 1.0f);
		const WSphereColliderComponent* const Ball = AddCollider<WSphereColliderComponent>(*Feather);
		WEntity* const Lead = CreateEntityAt(*Test.Scene.Get(), "Lead", FVector(2.0, 0.0, 0.0));
		WRigidBodyComponent* const LeadBody = AddRigidBody(*Lead, EBodyMotion::Dynamic);
		LeadBody->Mass = std::numeric_limits<float>::infinity();
		std::string Problem;
		REQUIRE_FALSE(Flat->MakeShape(FVector3f(1.0f), Problem).has_value());

		Test.BeginPlay();
		Test.StepFrames(2);

		const FPhysicsBodyDescription& Body = GetMadeBody(1);
		CHECK(Body.Shapes == std::vector<FPhysicsShape>{MakeShapeOf(*Ball, FVector3f(1.0f))});
		CHECK(Body.MassProperties == FPhysicsMassProperties::Compute(1.0f, Body.Shapes));
		CHECK(GetMadeBody(2).MassProperties.Mass == 1.0);
		CHECK(GetPhysicsWarnings(Test.Capture) ==
			FCalls{MakeWarning(*FeatherBody,
					   "its mass is 0 kilograms, and has to be finite and above zero: the body weighs a kilogram"),
				MakeWarning(*Flat, "the collider is left out: " + Problem),
				MakeWarning(*LeadBody,
					"its mass is inf kilograms, and has to be finite and above zero: the body weighs a kilogram")});
	}

	TEST_CASE("A mass below zero or that is not a number is a kilogram, as zero and infinity are")
	{
		const FPhysicsTest Test;
		WRigidBodyComponent* const Negative =
			AddRigidBody(*CreateEntityAt(*Test.Scene.Get(), "Negative", FVector(0.0)), EBodyMotion::Dynamic);
		Negative->Mass = -1.0f;
		WRigidBodyComponent* const NotANumber = AddRigidBody(
			*CreateEntityAt(*Test.Scene.Get(), "NotANumber", FVector(2.0, 0.0, 0.0)), EBodyMotion::Dynamic);
		NotANumber->Mass = std::numeric_limits<float>::quiet_NaN();

		Test.BeginPlay();
		Test.StepFrames(1);

		CHECK(GetMadeBody(1).MassProperties == FPhysicsMassProperties::Compute(1.0f, {}));
		CHECK(GetMadeBody(2).MassProperties == FPhysicsMassProperties::Compute(1.0f, {}));
		CHECK(GetPhysicsWarnings(Test.Capture) ==
			FCalls{MakeWarning(*Negative,
					   "its mass is -1 kilograms, and has to be finite and above zero: the body weighs a kilogram"),
				MakeWarning(*NotANumber,
					"its mass is nan kilograms, and has to be finite and above zero: the body weighs a kilogram")});
	}

	TEST_CASE("An entity that is not at a finite place gets no body until it is, and is warned about once")
	{
		const FPhysicsTest Test;
		WEntity* const Crate =
			CreateEntityAt(*Test.Scene.Get(), "Crate", FVector(std::numeric_limits<double>::quiet_NaN(), 0.0, 0.0));
		const WRigidBodyComponent* const Body = AddRigidBody(*Crate, EBodyMotion::Dynamic);

		Test.BeginPlay();
		Test.StepFrames(2);
		CHECK(FindCalls({"AddBody"}).empty());
		PutAt(*Crate, FVector(1.0, 2.0, 3.0));
		Test.StepFrames(2);

		CHECK(FindCalls({"AddBody"}) == FCalls{"AddBody 1"});
		CHECK(GetMadeBody(1).Location == FVector(0.0));
		CHECK(GetPhysicsWarnings(Test.Capture) == FCalls{MakeWarning(*Body, UnplacedWords)});
	}

	TEST_CASE("An entity too far from the physics origin to be measured from it gets no body, and is warned about once")
	{
		const FPhysicsTest Test;
		AddRigidBody(*CreateEntityAt(*Test.Scene.Get(), "West", FVector(-1.0e308, 0.0, 0.0)), EBodyMotion::Static);
		// A finite place, which measured from the origin at -1e308 metres is further than double precision holds.
		WEntity* const East = CreateEntityAt(*Test.Scene.Get(), "East", FVector(1.0e308, 0.0, 0.0));
		const WRigidBodyComponent* const EastBody = AddRigidBody(*East, EBodyMotion::Dynamic);

		Test.BeginPlay();
		Test.StepFrames(2);

		CHECK(FindCalls({"AddBody"}) == FCalls{"AddBody 1"});
		CHECK(GetMadeBody(1).Location == FVector(0.0));
		CHECK(East->GetWorldLocation() == FVector(1.0e308, 0.0, 0.0));
		CHECK(GetPhysicsWarnings(Test.Capture) == FCalls{MakeWarning(*EastBody, UnplacedWords)});
	}

	TEST_CASE("A push or a velocity that is not finite is refused with a warning, and the body is given nothing")
	{
		const FPhysicsTest Test;
		WRigidBodyComponent* const Body =
			AddRigidBody(*CreateEntityAt(*Test.Scene.Get(), "Crate", FVector(0.0)), EBodyMotion::Dynamic);
		const float NotANumber = std::numeric_limits<float>::quiet_NaN();
		const float Infinity = std::numeric_limits<float>::infinity();

		Test.BeginPlay();
		Body->AddForce(FVector3f(NotANumber, 0.0f, 0.0f));
		Body->AddImpulse(FVector3f(0.0f, Infinity, 0.0f));
		Body->SetLinearVelocity(FVector3f(0.0f, 0.0f, NotANumber));
		Body->SetAngularVelocity(FVector3f(-Infinity, 0.0f, 0.0f));
		Test.StepFrames(1);

		CHECK(FindCalls({"AddForce", "AddImpulse", "SetLinearVelocity", "SetAngularVelocity"}).empty());
		CHECK(Body->GetLinearVelocity() == FVector3f(0.0f));
		CHECK(Body->GetAngularVelocity() == FVector3f(0.0f));
		CHECK(GetPhysicsWarnings(Test.Capture) ==
			FCalls{MakeWarning(*Body, "AddForce was given (nan, 0, 0), which is not finite, and does nothing"),
				MakeWarning(*Body, "AddImpulse was given (0, inf, 0), which is not finite, and does nothing"),
				MakeWarning(*Body, "SetLinearVelocity was given (0, 0, nan), which is not finite, and does nothing"),
				MakeWarning(
					*Body, "SetAngularVelocity was given (-inf, 0, 0), which is not finite, and does nothing")});
	}

	TEST_CASE("A push that makes the pushes of a step add up to what is not finite is refused, and the sum is kept")
	{
		const FPhysicsTest Test;
		WRigidBodyComponent* const Body =
			AddRigidBody(*CreateEntityAt(*Test.Scene.Get(), "Crate", FVector(0.0)), EBodyMotion::Dynamic);
		// Each is finite, and two of them are more than single precision holds.
		const float Huge = 3.0e38f;

		Test.BeginPlay();
		Body->AddForce(FVector3f(Huge, 0.0f, 0.0f));
		Body->AddForce(FVector3f(Huge, 0.0f, 0.0f));
		Body->AddForce(FVector3f(0.0f, 1.0f, 0.0f));
		Body->AddImpulse(FVector3f(0.0f, 0.0f, -Huge));
		Body->AddImpulse(FVector3f(0.0f, 0.0f, -Huge));
		Test.StepFrames(1);

		CHECK(
			FindCalls({"AddForce", "AddImpulse"}) == FCalls{"AddImpulse 1 (0, 0, -3e+38)", "AddForce 1 (3e+38, 1, 0)"});
		CHECK(GetPhysicsWarnings(Test.Capture) ==
			FCalls{MakeWarning(*Body,
					   "AddForce was given (3e+38, 0, 0), which makes the force of the next step (inf, 0, 0), which is "
					   "not finite, and does nothing"),
				MakeWarning(*Body,
					"AddImpulse was given (0, 0, -3e+38), which makes the impulse of the next step (0, 0, -inf), which "
					"is not finite, and does nothing")});
	}

	TEST_CASE("The physics origin is the place of the first body in the order of the scene, rounded to whole metres")
	{
		const FPhysicsTest Test;
		CreateEntityAt(*Test.Scene.Get(), "Marker", FVector(50.0, 50.0, 50.0));
		WEntity* const Far = CreateEntityAt(*Test.Scene.Get(), "Far", FVector(1000.6, -2.4, 3.5));
		AddRigidBody(*Far, EBodyMotion::Dynamic);
		AddRigidBody(*CreateEntityAt(*Test.Scene.Get(), "Near", FVector(1001.25, 0.0, 0.0)), EBodyMotion::Static);

		Test.BeginPlay();
		Test.StepFrames(1);
		const FVector Origin(1001.0, -2.0, 4.0);
		CHECK(GetMadeBody(1).Location == FVector(1000.6, -2.4, 3.5) - Origin);
		CHECK(GetMadeBody(2).Location == FVector(1001.25, 0.0, 0.0) - Origin);

		// What the physics says is measured from the origin, which is added back.
		FTestPhysicsRecord::Get().StatesAfterNextStep[1] = FPhysicsBodyState();
		Test.StepFrames(1);
		CHECK(Far->GetWorldLocation() == Origin);
	}

	TEST_CASE("The physics scene of a game is made when it begins and destroyed when it ends, also by destruction")
	{
		const FPhysicsTest Test;
		AddRigidBody(*CreateEntityAt(*Test.Scene.Get(), "Crate", FVector(0.0)), EBodyMotion::Dynamic);

		Test.BeginPlay();
		REQUIRE(Test.Scene->GetPhysicsBackend() != nullptr);
		CHECK(Test.Scene->GetPhysicsBackend()->GetClass() == WTestPhysicsBackend::StaticClass());
		CHECK(FTestPhysicsRecord::Get().LiveScenes.size() == 1);
		Test.StepFrames(1);
		Test.Scene->EndPlay();

		CHECK(FTestPhysicsRecord::Get().Calls ==
			FCalls{"CreateScene", "AddBody 1", "Step 0.25", "RemoveBody 1", "DestroyScene"});
		CHECK(FTestPhysicsRecord::Get().LiveScenes.empty());
		CHECK(Test.Scene->GetPhysicsBackend() == nullptr);

		// A game that the scene plays again has a physics scene of its own, which destroying the scene ends.
		FTestPhysicsRecord::Get().Calls.clear();
		Test.BeginPlay();
		Test.StepFrames(1);
		Test.Scene->Destroy();

		CHECK(FTestPhysicsRecord::Get().Calls ==
			FCalls{"CreateScene", "AddBody 1", "Step 0.25", "RemoveBody 1", "DestroyScene"});
		CHECK(FTestPhysicsRecord::Get().LiveScenes.empty());
	}

	TEST_CASE("A playing scene collected without being destroyed destroys its physics scene and calls no component")
	{
		const FScopedLogCapture Capture;
		const FScopedSceneTest SceneTest;
		const FScopedPhysicsRecord Record;
		WScene* const Scene = NewObject<WScene>();
		Scene->AddToRoot();
		WEntity* const Crate = CreateEntityAt(*Scene, "Crate", FVector(0.0));
		AddRigidBody(*Crate, EBodyMotion::Dynamic);
		Crate->AddComponent<WTestComponent>()->Label = "Watcher";
		Scene->BeginPlay(QuarterSecond, MakeTestPhysics());
		Scene->StepFrame();
		const TWeakObjectPtr<WScene> Played = Scene;
		FTestComponentStats::Get().Events.clear();
		const int32 ObjectCount = FGarbageCollector::GetObjectCount();

		Scene->RemoveFromRoot();
		CollectGarbage();

		CHECK_FALSE(Played.IsValid());
		CHECK(FTestPhysicsRecord::Get().Calls.back() == "DestroyScene");
		// In the scene's BeginDestroy, while every object of the collection is still there, not in its destructor.
		CHECK(FGarbageCollector::GetObjectCount() < ObjectCount);
		CHECK(FTestPhysicsRecord::Get().ObjectCountWhenLastDestroyed == ObjectCount);
		CHECK(FindCalls({"RemoveBody"}).empty());
		CHECK(FTestPhysicsRecord::Get().LiveScenes.empty());
		CHECK(FTestComponentStats::Get().Events.empty());
	}

	TEST_CASE("A game with rigid bodies and no physics backend warns once that they do not move, and plays")
	{
		const FPhysicsTest Test;
		Test.Scene->SetName("Level");
		WEntity* const Crate = CreateEntityAt(*Test.Scene.Get(), "Crate", FVector(0.0));

		Test.Scene->BeginPlay(QuarterSecond);
		Test.StepFrames(1);
		CHECK(GetPhysicsWarnings(Test.Capture).empty());
		WRigidBodyComponent* const Body = AddRigidBody(*Crate, EBodyMotion::Dynamic);
		Body->SetLinearVelocity(FVector3f(0.0f, 1.0f, 0.0f));
		Body->AddForce(FVector3f(0.0f, 1.0f, 0.0f));
		Test.StepFrames(2);

		CHECK(GetPhysicsWarnings(Test.Capture) ==
			FCalls{"The game of scene 'Level' has rigid bodies, but no physics plugin is enabled: rigid bodies do not "
				   "move; enable ChronoPhysics with Edit > Plugins... or with the command Plugin.Enable."});
		CHECK(Test.Scene->GetPlayedFrameCount() == 3);
		CHECK(Test.Scene->GetPhysicsBackend() == nullptr);
		CHECK(FTestPhysicsRecord::Get().Calls.empty());
		CHECK(Body->GetLinearVelocity() == FVector3f(0.0f, 1.0f, 0.0f));
		CHECK(Crate->GetWorldLocation() == FVector(0.0));
	}

	TEST_CASE("Beginning play with a class that is no backend, an abstract one or one that makes no scene is fatal")
	{
		const FPhysicsTest Test;

		for (WClass* const Class :
			{WTestComponent::StaticClass(), WPhysicsBackend::StaticClass(), WTestBrokenPhysicsBackend::StaticClass()})
		{
			CAPTURE(Class->GetName());
			FPlayServices Services;
			Services.PhysicsBackend = Class;
			CHECK_THROWS_AS(Test.Scene->BeginPlay(QuarterSecond, Services), FFatalErrorException);
			CHECK_FALSE(Test.Scene->IsPlaying());
			CHECK(Test.Scene->GetPhysicsBackend() == nullptr);
		}
		CHECK(FTestPhysicsRecord::Get().Calls.empty());
	}
}
