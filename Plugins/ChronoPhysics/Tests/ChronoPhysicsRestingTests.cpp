#include "Math/Vector.h"
#include "Physics/BodyMotion.h"
#include "Physics/BoxColliderComponent.h"
#include "Physics/RigidBodyComponent.h"
#include "TestChronoPhysics.h"

#include <doctest/doctest.h>

#include <cmath>
#include <vector>

namespace
{
	/** Returns how far a body has gone across the floor from a place, in metres, leaving out its height. */
	double MeasureSideways(const WRigidBodyComponent& RigidBody, const FVector& From)
	{
		const FVector Location = GetLocation(RigidBody);
		return std::hypot(Location.x - From.x, Location.z - From.z);
	}

	/**
	 * Adds a column of dynamic cubes of a metre and a kilogram to a game, each resting on the one below, the lowest on
	 * the floor, and returns the highest.
	 */
	const WRigidBodyComponent* AddColumn(const FChronoGame& Game, double X, int32 CubeCount)
	{
		const WRigidBodyComponent* Top = nullptr;
		for (int32 Index = 0; Index < CubeCount; ++Index)
		{
			Top = Game.AddBody(FVector(X, FloorTop + 0.5 + Index, 0.0), EBodyMotion::Dynamic);
			FChronoGame::AddBox(*Top, FVector3f(0.5f));
		}
		return Top;
	}
}

TEST_SUITE("FChronoPhysicsScene")
{
	TEST_CASE("A stack of six cubes stays where it was put and a tower of ten stands, for a second")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		Game.AddFloor();
		const WRigidBodyComponent* const TopOfSix = AddColumn(Game, -2.0, 6);
		const WRigidBodyComponent* const TopOfTen = AddColumn(Game, 2.0, 10);

		Game.BeginPlay();
		Game.StepFrames(60);

		// With PSOR the top of six had gone 3.7 millimetres aside and the top of ten 21, on its way down (D-125).
		CHECK(MeasureSideways(*TopOfSix, FVector(-2.0, 0.0, 0.0)) < 1.0e-4);
		CheckNear(GetLocation(*TopOfSix).y, FloorTop + 5.5, 1.0e-4);
		// The tower leans a little and slowly, 29 millimetres at its top in a minute.
		CHECK(MeasureSideways(*TopOfTen, FVector(2.0, 0.0, 0.0)) < 0.005);
		CheckNear(GetLocation(*TopOfTen).y, FloorTop + 9.5, 1.0e-3);
		CHECK(CountProblems(Game.GetMessages()) == 0);
	}

	TEST_CASE("A cube of a tonne rests on a cube of a kilogram on a box, and neither sinks nor slides")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		Game.AddFloor();
		const WRigidBodyComponent* const Light = Game.AddBody(FVector(0.0, FloorTop + 0.5, 0.0), EBodyMotion::Dynamic);
		FChronoGame::AddBox(*Light, FVector3f(0.5f));
		const WRigidBodyComponent* const Heavy =
			Game.AddBody(FVector(0.0, FloorTop + 1.5, 0.0), EBodyMotion::Dynamic, 1000.0f);
		FChronoGame::AddBox(*Heavy, FVector3f(0.5f));

		Game.BeginPlay();
		Game.StepFrames(120);

		// With PSOR the light cube was pushed 0.3 metres aside in these two seconds, and the heavy one sank 0.7
		// (D-125).
		CheckNear(GetLocation(*Light), FVector(0.0, FloorTop + 0.5, 0.0), 1.0e-3);
		CheckNear(GetLocation(*Heavy), FVector(0.0, FloorTop + 1.5, 0.0), 1.0e-3);
		CHECK(CountProblems(Game.GetMessages()) == 0);
	}

	TEST_CASE("A table stays where it was put beside a cube of a tonne on a cube of 100 kg on a cube of a kilogram")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		Game.AddFloor();
		for (int32 Index = 0; Index < 3; ++Index)
		{
			const float Mass = std::pow(100.0f, static_cast<float>(Index));
			const WRigidBodyComponent* const Cube =
				Game.AddBody(FVector(-2.5, FloorTop + 0.5 + Index, 0.0), EBodyMotion::Dynamic, Mass);
			FChronoGame::AddBox(*Cube, FVector3f(0.5f));
		}
		// A table of a top and four legs, which its own island holds up.
		const FVector TableLocation(2.5, FloorTop + 0.25, 0.0);
		const WRigidBodyComponent* const Table = Game.AddBody(TableLocation, EBodyMotion::Dynamic);
		FChronoGame::AddBox(*Table, FVector3f(0.5f, 0.05f, 0.5f))->Offset = FVector3f(0.0f, 0.3f, 0.0f);
		for (const float X : {-0.4f, 0.4f})
		{
			for (const float Z : {-0.4f, 0.4f})
			{
				FChronoGame::AddBox(*Table, FVector3f(0.04f, 0.25f, 0.04f))->Offset = FVector3f(X, 0.0f, Z);
			}
		}

		Game.BeginPlay();
		Game.StepFrames(120);

		// Solved with the stack, the table walked 14 millimetres in ten seconds and was thrown 5 up (D-125).
		CheckNear(GetLocation(*Table), TableLocation, 1.0e-5);
		CHECK(CountProblems(Game.GetMessages()) == 0);
	}

	TEST_CASE("Cubes of 3 mm and of 1 mm and sticks of a metre, 1 cm and 3 mm thick, rest on a box where they are put")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FChronoGame Game;
		Game.AddFloor();
		// A body, where it was put and how far from that height it may rest.
		struct FResting
		{
			const WRigidBodyComponent* Body = nullptr;
			FVector Location;
			double Tolerance = 0.0;
		};
		std::vector<FResting> Resting;
		for (const float HalfSize : {0.0015f, 0.0005f})
		{
			const FVector Location(-2.0 + 1000.0 * HalfSize, FloorTop + HalfSize, 2.0);
			const WRigidBodyComponent* const Cube = Game.AddBody(Location, EBodyMotion::Dynamic);
			FChronoGame::AddBox(*Cube, FVector3f(HalfSize));
			// A fifth of the cube's half size is its margin, into which the solver lets it sink or float.
			Resting.push_back({Cube, Location, HalfSize * 0.6});
		}
		for (const float HalfThickness : {0.005f, 0.0015f})
		{
			const FVector Location(0.0, FloorTop + HalfThickness, -2.0 + 400.0 * HalfThickness);
			const WRigidBodyComponent* const Stick = Game.AddBody(Location, EBodyMotion::Dynamic);
			FChronoGame::AddBox(*Stick, FVector3f(0.5f, HalfThickness, HalfThickness));
			Resting.push_back({Stick, Location, 1.0e-4});
		}

		Game.BeginPlay();
		Game.StepFrames(120);

		// With PSOR the cube of a millimetre fell through the box and both sticks went to where no number is (D-125).
		for (const FResting& Each : Resting)
		{
			CAPTURE(Each.Location);
			const FVector Location = GetLocation(*Each.Body);
			CheckNear(Location.y, Each.Location.y, Each.Tolerance);
			CHECK(MeasureSideways(*Each.Body, Each.Location) < 1.0e-4);
		}
		CHECK(CountProblems(Game.GetMessages()) == 0);
	}
}
