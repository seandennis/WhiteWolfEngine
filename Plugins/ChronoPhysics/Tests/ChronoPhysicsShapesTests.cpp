#include "Assets/AssetManager.h"
#include "Math/Quat.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Object/ObjectGlobals.h"
#include "Physics/BodyMotion.h"
#include "Physics/BoxColliderComponent.h"
#include "Physics/MeshColliderComponent.h"
#include "Physics/RigidBodyComponent.h"
#include "Rendering/MeshShapes.h"
#include "Rendering/StaticMesh.h"
#include "Rendering/StaticMeshVertex.h"
#include "Scene/Entity.h"
#include "TestChronoPhysics.h"

#include <doctest/doctest.h>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cmath>
#include <format>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
	/** The radius of the capsules of the tests, in metres. */
	constexpr float CapsuleRadius = 0.5f;

	/** The height of the straight part of the capsules of the tests, in metres. */
	constexpr float CapsuleHeight = 1.0f;

	/** Returns the plane of one metre that the engine has built in, which lies in the XZ plane and faces up. */
	WStaticMesh* LoadPlane()
	{
		std::string Error;
		WStaticMesh* const Plane = FAssetManager::Load<WStaticMesh>(FAssetManager::PlaneShape, Error);
		REQUIRE(Plane != nullptr);
		return Plane;
	}

	/** Sets the scale of the entity of a rigid body. */
	void SetScale(const WRigidBodyComponent& RigidBody, const FVector3f& Scale)
	{
		WEntity* const Entity = RigidBody.GetOwner();
		FTransform Transform = Entity->GetRelativeTransform();
		Transform.Scale = Scale;
		Entity->SetRelativeTransform(Transform);
	}

	/**
	 * Adds a static floor to a game that is the engine's plane at the height FloorTop, made 10 by 10 metres by the
	 * scale of its entity, and returns its rigid body.
	 */
	WRigidBodyComponent* AddPlaneFloor(const FChronoGame& Game)
	{
		WRigidBodyComponent* const Floor = Game.AddBody(FVector(0.0, FloorTop, 0.0), EBodyMotion::Static);
		SetScale(*Floor, FVector3f(10.0f, 1.0f, 10.0f));
		FChronoGame::AddMesh(*Floor, LoadPlane());
		return Floor;
	}

	/** Returns the direction of the Y axis of a body, along which the straight part of its capsule lies. */
	FVector3f GetUpAxis(const WRigidBodyComponent& RigidBody)
	{
		return GetRotation(RigidBody) * FVector3f(0.0f, 1.0f, 0.0f);
	}

	/**
	 * Returns a mesh of the corners of a square of 10 by 10 metres in the XZ plane around its origin, and its middle,
	 * with triangles of these indices: {0, 3, 2, 0, 2, 1} is the square, facing up.
	 */
	WStaticMesh* MakeSquareMesh(std::vector<uint32> Indices)
	{
		WStaticMesh* const Mesh = NewObject<WStaticMesh>();
		const FVector3f Up(0.0f, 1.0f, 0.0f);
		std::vector<FStaticMeshVertex> Vertices = {FStaticMeshVertex(FVector3f(-5.0f, 0.0f, -5.0f), Up),
			FStaticMeshVertex(FVector3f(5.0f, 0.0f, -5.0f), Up),
			FStaticMeshVertex(FVector3f(5.0f, 0.0f, 5.0f), Up),
			FStaticMeshVertex(FVector3f(-5.0f, 0.0f, 5.0f), Up),
			FStaticMeshVertex(FVector3f(0.0f), Up)};
		std::string Error;
		REQUIRE_MESSAGE(Mesh->SetGeometry(std::move(Vertices), std::move(Indices), Error), Error);
		return Mesh;
	}

	/**
	 * The indices of two triangles without an area: the first names a corner twice, and the corners of the second lie
	 * in one line, along a diagonal of the square of MakeSquareMesh through its middle.
	 */
	const std::vector<uint32> TrianglesWithoutArea = {0, 0, 2, 0, 4, 2};
}

TEST_SUITE("FChronoPhysicsScene")
{
	TEST_CASE("A capsule standing upright on a static box rests with its centre half its height plus its radius above")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		Game.AddFloor();
		const WRigidBodyComponent* const Capsule = Game.AddBody(FVector(0.0, 2.0, 0.0), EBodyMotion::Dynamic);
		FChronoGame::AddCapsule(*Capsule, CapsuleRadius, CapsuleHeight);

		Game.BeginPlay();
		Game.StepFrames(120);

		// Neither on its side, at its radius, as Chrono's algorithm for its own capsule against a box left it, nor
		// higher, as a capsule of Chrono's length would rest (D-126).
		CheckNear(GetLocation(*Capsule), FVector(0.0, FloorTop + CapsuleHeight / 2.0 + CapsuleRadius, 0.0), 1.0e-3);
		CheckNear(std::abs(glm::dot(GetRotation(*Capsule), FQuat(1.0f, 0.0f, 0.0f, 0.0f))), 1.0, 1.0e-6);
		CHECK(CountProblems(Game.GetMessages()) == 0);
	}

	TEST_CASE("A capsule standing upright on a static mesh collider made of the engine's plane rests the same")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		AddPlaneFloor(Game);
		const WRigidBodyComponent* const Capsule = Game.AddBody(FVector(0.0, 2.0, 0.0), EBodyMotion::Dynamic);
		FChronoGame::AddCapsule(*Capsule, CapsuleRadius, CapsuleHeight);

		Game.BeginPlay();
		Game.StepFrames(120);

		CheckNear(GetLocation(*Capsule), FVector(0.0, FloorTop + CapsuleHeight / 2.0 + CapsuleRadius, 0.0), 1.0e-3);
		CheckNear(std::abs(glm::dot(GetRotation(*Capsule), FQuat(1.0f, 0.0f, 0.0f, 0.0f))), 1.0, 1.0e-6);
		CHECK(CountProblems(Game.GetMessages()) == 0);
	}

	TEST_CASE("A plank 5 cm thick dropped turned onto a mesh of two triangles rests on it from 1 m wherever it lands "
			  "and from "
			  "up to 5 m at the middle of the plane, and stays at finite places from up to 10 m")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		// From 2 m it comes down at 6 m/s, 2.6 cm in a sub-step, about its half thickness, and its middle may pass the
		// surface before the solver stops it, where Bullet finds contacts on the other side of the mesh too (D-126).
		// Given both sides, the solver was asked to push the plank up and down at once, and its place was no longer
		// finite in 10 of these drops. Of the four places, on the commit that made this test, it passed through from 3
		// m at three and from 5 m at three, and from 2 m at one (through the editor's commands); only from 1 m does it
		// rest wherever it lands. At the middle of the plane, on its diagonal, its far end, which lands after its near
		// end, is held by contacts that do not bear yet (FMeshContactChoice), and it rests from up to 5 m; without them
		// it passed through from 5 m there, and from 1 m it rests either way.
		const std::pair<double, double> Middle = {0.0, 0.0};
		const std::pair<double, double> Places[] = {Middle, {0.3, 0.2}, {1.1, -0.7}, {-2.5, 4.0}};
		for (const std::pair<double, double>& Place : Places)
		{
			for (const double Height : {1.0, 3.0, 5.0, 8.0, 10.0})
			{
				for (const float Degrees : {6.0f, 10.0f, 14.0f, 22.0f})
				{
					CAPTURE(Place.first);
					CAPTURE(Place.second);
					CAPTURE(Height);
					CAPTURE(Degrees);
					const FChronoGame Game;
					WRigidBodyComponent* const Floor = Game.AddBody(FVector(0.0, FloorTop, 0.0), EBodyMotion::Static);
					SetScale(*Floor, FVector3f(60.0f, 1.0f, 60.0f));
					FChronoGame::AddMesh(*Floor, LoadPlane());
					const WRigidBodyComponent* const Plank =
						Game.AddBody(FVector(Place.first, FloorTop + Height, Place.second),
							EBodyMotion::Dynamic,
							1.0f,
							Turn(Degrees, FVector3f(0.6f, 0.0f, 0.8f)));
					FChronoGame::AddBox(*Plank, FVector3f(1.0f, 0.025f, 0.25f));

					Game.BeginPlay();
					for (int32 Frame = 0; Frame < 240; ++Frame)
					{
						Game.StepFrames(1);
						CAPTURE(Frame);
						REQUIRE(std::isfinite(glm::length(GetLocation(*Plank))));
					}
					CHECK(CountProblems(Game.GetMessages()) == 0);
					const bool bShouldRest = Height <= 1.0 || (Place == Middle && Height <= 5.0);
					if (bShouldRest)
					{
						CheckNear(GetLocation(*Plank).y, FloorTop + 0.025, 1.0e-3);
					}
				}
			}
		}
	}

	TEST_CASE("A capsule lying on its side, turned by its entity, rests on a box with its centre its radius above")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		Game.AddFloor();
		const WRigidBodyComponent* const Capsule =
			Game.AddBody(FVector(0.0, 1.5, 0.0), EBodyMotion::Dynamic, 1.0f, Turn(90.0f, FVector3f(0.0f, 0.0f, 1.0f)));
		FChronoGame::AddCapsule(*Capsule, CapsuleRadius, CapsuleHeight);

		Game.BeginPlay();
		Game.StepFrames(120);

		CheckNear(GetLocation(*Capsule).y, FloorTop + CapsuleRadius, 1.0e-3);
		// Still on its side: its straight part lies along the floor.
		CheckNear(GetUpAxis(*Capsule).y, 0.0, 1.0e-3);
		CHECK(CountProblems(Game.GetMessages()) == 0);
	}

	TEST_CASE("A sphere comes to rest on the straight part of a capsule lying on its side, away from its half balls")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		// Lying along X, its half balls are a metre to either side of its middle.
		const WRigidBodyComponent* const Capsule =
			Game.AddBody(FVector(0.0), EBodyMotion::Static, 1.0f, Turn(90.0f, FVector3f(0.0f, 0.0f, 1.0f)));
		FChronoGame::AddCapsule(*Capsule, 0.25f, 2.0f);
		const WRigidBodyComponent* const Ball = Game.AddBody(FVector(0.6, 2.0, 0.0), EBodyMotion::Dynamic);
		FChronoGame::AddBall(*Ball, 0.25f);

		Game.BeginPlay();
		Game.StepFrames(120);

		CheckNear(GetLocation(*Ball), FVector(0.6, 0.5, 0.0), 1.0e-3);
		CHECK(CountProblems(Game.GetMessages()) == 0);
	}

	TEST_CASE("A capsule whose straight part is shorter than two envelopes rests at its height as well")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		Game.AddFloor();
		// The envelope of Chrono's collision models is 3 cm (D-125).
		constexpr float ShortHeight = 0.02f;
		const WRigidBodyComponent* const Capsule = Game.AddBody(FVector(0.0, 1.0, 0.0), EBodyMotion::Dynamic);
		FChronoGame::AddCapsule(*Capsule, CapsuleRadius, ShortHeight);

		Game.BeginPlay();
		Game.StepFrames(120);

		CheckNear(GetLocation(*Capsule), FVector(0.0, FloorTop + ShortHeight / 2.0 + CapsuleRadius, 0.0), 1.0e-3);
		CHECK(CountProblems(Game.GetMessages()) == 0);
	}

	TEST_CASE("A sphere comes to rest on a static mesh collider made of the engine's plane")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		AddPlaneFloor(Game);
		const WRigidBodyComponent* const Ball = Game.AddBody(FVector(0.3, 2.0, -0.2), EBodyMotion::Dynamic);
		FChronoGame::AddBall(*Ball, BallRadius);

		Game.BeginPlay();
		Game.StepFrames(120);

		CheckNear(GetLocation(*Ball), FVector(0.3, FloorTop + BallRadius, -0.2), 1.0e-3);
		CheckNear(Ball->GetLinearVelocity().y, 0.0, 1.0e-3);
		CHECK(CountProblems(Game.GetMessages()) == 0);
	}

	TEST_CASE("A sphere comes to rest on each of the two colliders of a static body of a mesh and a box")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		// A plane of 10 by 10 metres at the floor's height, and beside its middle a box of a metre that stands on it.
		const WRigidBodyComponent* const Ground = Game.AddBody(FVector(0.0, FloorTop, 0.0), EBodyMotion::Static);
		FChronoGame::AddMesh(*Ground, FMeshShapes::CreatePlane(10.0f, 10.0f));
		WBoxColliderComponent* const Step = FChronoGame::AddBox(*Ground, FVector3f(0.5f));
		Step->Offset = FVector3f(3.0f, 0.5f, 0.0f);
		const WRigidBodyComponent* const OnPlane = Game.AddBody(FVector(-2.0, 2.0, 0.0), EBodyMotion::Dynamic);
		FChronoGame::AddBall(*OnPlane, BallRadius);
		const WRigidBodyComponent* const OnBox = Game.AddBody(FVector(3.0, 3.0, 0.0), EBodyMotion::Dynamic);
		FChronoGame::AddBall(*OnBox, BallRadius);

		Game.BeginPlay();
		Game.StepFrames(120);

		CheckNear(GetLocation(*OnPlane), FVector(-2.0, FloorTop + BallRadius, 0.0), 1.0e-3);
		CheckNear(GetLocation(*OnBox), FVector(3.0, FloorTop + 1.0 + BallRadius, 0.0), 1.0e-3);
		CHECK(CountProblems(Game.GetMessages()) == 0);
	}

	TEST_CASE("A mesh collider of a turned, offset and scaled entity is where the entity puts it")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		// Turned upside down, the plane faces down and collides all the same. Its offset, 0.25 metres up its entity,
		// is half a metre at the entity's scale, which the half turn takes down: the plane lies at 1.5 - 0.5 metres.
		const WRigidBodyComponent* const Ground =
			Game.AddBody(FVector(0.0, 1.5, 0.0), EBodyMotion::Static, 1.0f, Turn(180.0f, FVector3f(1.0f, 0.0f, 0.0f)));
		SetScale(*Ground, FVector3f(10.0f, 2.0f, 10.0f));
		WMeshColliderComponent* const Plane = FChronoGame::AddMesh(*Ground, LoadPlane());
		Plane->Offset = FVector3f(0.0f, 0.25f, 0.0f);
		const WRigidBodyComponent* const Ball = Game.AddBody(FVector(2.0, 3.0, 1.0), EBodyMotion::Dynamic);
		FChronoGame::AddBall(*Ball, BallRadius);

		Game.BeginPlay();
		Game.StepFrames(120);

		CheckNear(GetLocation(*Ball), FVector(2.0, 1.0 + BallRadius, 1.0), 1.0e-3);
		CHECK(CountProblems(Game.GetMessages()) == 0);
	}

	TEST_CASE("A sphere comes to rest on a mesh whose triangles without an area are left out, without a warning")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		std::vector<uint32> Indices = TrianglesWithoutArea;
		Indices.insert(Indices.end(), {0, 3, 2, 0, 2, 1});
		const WRigidBodyComponent* const Ground = Game.AddBody(FVector(0.0, FloorTop, 0.0), EBodyMotion::Static);
		FChronoGame::AddMesh(*Ground, MakeSquareMesh(Indices));
		const WRigidBodyComponent* const Ball = Game.AddBody(FVector(0.3, 2.0, -0.2), EBodyMotion::Dynamic);
		FChronoGame::AddBall(*Ball, BallRadius);

		Game.BeginPlay();
		Game.StepFrames(120);

		CheckNear(GetLocation(*Ball), FVector(0.3, FloorTop + BallRadius, -0.2), 1.0e-3);
		CHECK(CountProblems(Game.GetMessages()) == 0);
	}

	TEST_CASE("A ball rests on a static plate a centimetre or a millimetre thick at its radius above it, unturned")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		float HalfThickness = 0.0f;
		SUBCASE("A centimetre")
		{
			HalfThickness = 0.005f;
		}
		SUBCASE("A millimetre")
		{
			HalfThickness = 0.0005f;
		}
		const WRigidBodyComponent* const Plate =
			Game.AddBody(FVector(0.0, FloorTop - HalfThickness, 0.0), EBodyMotion::Static);
		FChronoGame::AddBox(*Plate, FVector3f(3.0f, HalfThickness, 3.0f));
		const WRigidBodyComponent* const Ball = Game.AddBody(FVector(0.0, 0.6, 0.0), EBodyMotion::Dynamic);
		FChronoGame::AddBall(*Ball, BallRadius);

		Game.BeginPlay();
		Game.StepFrames(300);

		// A margin of a centimetre turned the plate's box inside out, on which the ball rested 5 and 9 mm
		// too high (D-125).
		CheckNear(GetLocation(*Ball), FVector(0.0, FloorTop + BallRadius, 0.0), 1.0e-5);
		CheckNear(std::abs(glm::dot(GetRotation(*Ball), FQuat(1.0f, 0.0f, 0.0f, 0.0f))), 1.0, 1.0e-6);
		CHECK(CountProblems(Game.GetMessages()) == 0);
	}

	TEST_CASE("A capsule of 5 mm radius lying on its side rests on a box and on a mesh at its radius above them")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		SUBCASE("A box")
		{
			Game.AddFloor();
		}
		SUBCASE("A mesh")
		{
			AddPlaneFloor(Game);
		}
		constexpr float ThinRadius = 0.005f;
		const WRigidBodyComponent* const Capsule =
			Game.AddBody(FVector(0.0, 0.1, 0.0), EBodyMotion::Dynamic, 1.0f, Turn(90.0f, FVector3f(1.0f, 0.0f, 0.0f)));
		FChronoGame::AddCapsule(*Capsule, ThinRadius, 0.2f);

		Game.BeginPlay();
		Game.StepFrames(300);

		// Its cylinder, turned inside out by a margin of a centimetre, threw it to where no number is (D-125).
		CheckNear(GetLocation(*Capsule).y, FloorTop + ThinRadius, 1.0e-4);
		CheckNear(GetUpAxis(*Capsule).y, 0.0, 1.0e-3);
		CHECK(CountProblems(Game.GetMessages()) == 0);
	}

	TEST_CASE("A box whose half extents are above half the largest float collides, and a ball does not fall through")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		// Twice the half extent is beyond the largest number of single precision, 3.4e38.
		constexpr float HugeHalfExtent = 2.0e38f;
		const WRigidBodyComponent* const Floor = Game.AddBody(FVector(0.0, FloorTop - 0.5, 0.0), EBodyMotion::Static);
		FChronoGame::AddBox(*Floor, FVector3f(HugeHalfExtent, 0.5f, 1.0f));
		const WRigidBodyComponent* const Ball = Game.AddBody(FVector(0.0, 1.0, 0.0), EBodyMotion::Dynamic);
		FChronoGame::AddBall(*Ball, BallRadius);

		Game.BeginPlay();
		Game.StepFrames(120);

		// Its whole lengths were infinite in single precision, and the ball fell through it as through air. Bullet
		// finds where a shape of that size touches another only roughly, so the ball rests on it, but lower than on a
		// box of a size that a game has.
		const FVector Location = GetLocation(*Ball);
		CHECK(std::isfinite(Location.y));
		CHECK(Location.y > FloorTop - 0.5);
		CHECK(Location.y < FloorTop + BallRadius + 1.0e-3);
		CHECK(CountProblems(Game.GetMessages()) == 0);
	}

	TEST_CASE("A crate in one triangle of a mesh stays within a millimetre for 20 s, and a ball and a capsule stay")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		// Two triangles, whose shared side runs from the corner (-5, 5) to the corner (5, -5).
		AddPlaneFloor(Game);
		const FVector CratePlace(2.5, FloorTop + 0.5, 2.5);
		const WRigidBodyComponent* const Crate = Game.AddBody(CratePlace, EBodyMotion::Dynamic);
		FChronoGame::AddBox(*Crate, FVector3f(0.5f));
		const FVector BallPlace(-2.5, FloorTop + BallRadius, -2.5);
		const WRigidBodyComponent* const Ball = Game.AddBody(BallPlace, EBodyMotion::Dynamic);
		FChronoGame::AddBall(*Ball, BallRadius);
		const FVector CapsulePlace(-3.5, FloorTop + CapsuleHeight / 2.0 + CapsuleRadius, 0.5);
		const WRigidBodyComponent* const Capsule = Game.AddBody(CapsulePlace, EBodyMotion::Dynamic);
		FChronoGame::AddCapsule(*Capsule, CapsuleRadius, CapsuleHeight);

		Game.BeginPlay();
		Game.StepFrames(120);

		// The extra points are for a box: given to every pair, they rolled the ball 16 millimetres away in a second and
		// tipped the capsule by 6 degrees in two. Standing on a half ball, the capsule falls over within 20 seconds on
		// a mesh all the same, as Bullet's one point under it wanders, so it is looked at only here (D-125).
		CheckNear(GetLocation(*Ball), BallPlace, 1.0e-3);
		CheckNear(GetLocation(*Capsule), CapsulePlace, 1.0e-3);
		CheckNear(GetUpAxis(*Capsule).y, 1.0, 1.0e-6);

		Game.StepFrames(1080);

		// Bullet found one point of a box on a triangle in a step, on which the crate wandered 21 millimetres in these
		// 20 seconds and turned 9 degrees (D-125).
		CheckNear(GetLocation(*Crate), CratePlace, 1.0e-3);
		CheckNear(std::abs(glm::dot(GetRotation(*Crate), FQuat(1.0f, 0.0f, 0.0f, 0.0f))), 1.0, 1.0e-6);
		CheckNear(GetLocation(*Ball), BallPlace, 1.0e-3);
		CHECK(CountProblems(Game.GetMessages()) == 0);
	}

	TEST_CASE("Cubes of 3 and 5 millimetres and of 2 centimetres rest on a static mesh where they are put")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		AddPlaneFloor(Game);
		/** A cube to rest on the mesh, and how far it may move sideways in five seconds. */
		struct FMeshCube
		{
			float HalfSize = 0.0f;
			double Sideways = 0.0;
		};
		// A cube of 2 centimetres is held at several points and does not move; the smaller cubes are held at one and
		// move a few millimetres aside, as on a mesh before the extra points (D-125).
		const FMeshCube MeshCubes[] = {{0.0015f, 0.01}, {0.0025f, 0.01}, {0.01f, 1.0e-4}};
		std::vector<std::pair<const WRigidBodyComponent*, FVector>> Cubes;
		for (const FMeshCube& MeshCube : MeshCubes)
		{
			const FVector Place(1.0 + 0.5 * static_cast<double>(Cubes.size()), FloorTop + MeshCube.HalfSize, 3.5);
			const WRigidBodyComponent* const Cube = Game.AddBody(Place, EBodyMotion::Dynamic);
			FChronoGame::AddBox(*Cube, FVector3f(MeshCube.HalfSize));
			Cubes.emplace_back(Cube, Place);
		}

		Game.BeginPlay();
		Game.StepFrames(300);

		// Given the extra points too, the small cubes were thrown up and fell through the mesh (D-125).
		for (std::size_t Index = 0; Index < Cubes.size(); ++Index)
		{
			const auto& [Cube, Place] = Cubes[Index];
			const FVector Location = GetLocation(*Cube);
			CheckNear(Location.y, Place.y, 5.0e-4);
			CHECK(glm::length(FVector(Location.x - Place.x, 0.0, Location.z - Place.z)) < MeshCubes[Index].Sideways);
		}
		CHECK(CountProblems(Game.GetMessages()) == 0);
	}

	TEST_CASE("A crate with a knob of a centimetre on its top stays where it was put on a mesh for 10 s, unturned")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		AddPlaneFloor(Game);
		const FVector CratePlace(2.5, FloorTop + 0.5, 2.5);
		const WRigidBodyComponent* const Crate = Game.AddBody(CratePlace, EBodyMotion::Dynamic);
		FChronoGame::AddBox(*Crate, FVector3f(0.5f));
		FChronoGame::AddBox(*Crate, FVector3f(0.005f))->Offset = FVector3f(0.0f, 0.505f, 0.0f);

		Game.BeginPlay();
		Game.StepFrames(600);

		// Held at several points only where every box of a body was of 1.5 centimetres or more, the crate was held at
		// one for its knob, and wandered 66 millimetres in these 10 seconds and turned 2.4 degrees (D-125).
		CheckNear(GetLocation(*Crate), CratePlace, 1.0e-3);
		CheckNear(std::abs(glm::dot(GetRotation(*Crate), FQuat(1.0f, 0.0f, 0.0f, 0.0f))), 1.0, 1.0e-6);
		CHECK(CountProblems(Game.GetMessages()) == 0);
	}

	TEST_CASE("A plate a centimetre thick and a cube of a centimetre rest on a static mesh at half their thickness")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		AddPlaneFloor(Game);
		constexpr float HalfThickness = 0.005f;
		const WRigidBodyComponent* const Plate = Game.AddBody(FVector(-2.0, 0.1, 0.0), EBodyMotion::Dynamic);
		FChronoGame::AddBox(*Plate, FVector3f(0.25f, HalfThickness, 0.25f));
		const WRigidBodyComponent* const Cube = Game.AddBody(FVector(2.0, 0.1, 0.0), EBodyMotion::Dynamic);
		FChronoGame::AddBox(*Cube, FVector3f(HalfThickness));

		Game.BeginPlay();
		Game.StepFrames(300);

		// On the one point that Bullet found of a box on a triangle the plate tipped 43 millimetres into the mesh, and
		// with a margin of a centimetre it rested 29 millimetres too high and the cube fell through (D-125).
		CheckNear(GetLocation(*Plate).y, FloorTop + HalfThickness, 1.0e-4);
		CheckNear(std::abs(glm::dot(GetRotation(*Plate), FQuat(1.0f, 0.0f, 0.0f, 0.0f))), 1.0, 1.0e-6);
		CheckNear(GetLocation(*Cube).y, FloorTop + HalfThickness, 5.0e-4);
		CHECK(CountProblems(Game.GetMessages()) == 0);
	}

	TEST_CASE("A mesh collider whose mesh has no triangles is left out with a warning, and nothing reaches Chrono")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		const WRigidBodyComponent* const Ground = Game.AddBody(FVector(0.0, FloorTop, 0.0), EBodyMotion::Static);
		std::string_view Problem;
		SUBCASE("A mesh without geometry")
		{
			FChronoGame::AddMesh(*Ground, NewObject<WStaticMesh>());
			Problem = "it has no mesh with triangles";
		}
		SUBCASE("A mesh of triangles without an area")
		{
			FChronoGame::AddMesh(*Ground, MakeSquareMesh(TrianglesWithoutArea));
			Problem = "no triangle of its mesh has an area";
		}
		const WRigidBodyComponent* const Ball = Game.AddBody(FVector(0.0, 1.0, 0.0), EBodyMotion::Dynamic);
		FChronoGame::AddBall(*Ball, BallRadius);

		Game.BeginPlay();
		Game.StepFrames(60);

		CHECK(CountWarnings(Game.GetMessages(), Problem) == 1);
		CHECK(CountProblems(Game.GetMessages()) == 1);
		// The ball fell through where the mesh would be as through air.
		CheckNear(GetLocation(*Ball).y, 1.0 + FallDistance(0.0, 60 * SubStepsPerFrame), 1.0e-9);
	}
}
