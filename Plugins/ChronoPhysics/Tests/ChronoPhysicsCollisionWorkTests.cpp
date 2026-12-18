#include "ChronoCollisionStatistics.h"
#include "ChronoPhysicsScene.h"
#include "Math/Vector.h"
#include "Physics/BodyMotion.h"
#include "Physics/PhysicsBodyDescription.h"
#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsShapeKind.h"
#include "TestChronoPhysics.h"

#include <doctest/doctest.h>

#include <cmath>

namespace
{
	/**
	 * Returns a mesh of a flat square grid in the XZ plane of its body, facing up, as wide as twice HalfSize along each
	 * of its sides, with two triangles in each square cell, whose corners the triangles share.
	 */
	FPhysicsShape MakeLatticeShape(float HalfSize, float CellSize)
	{
		FPhysicsShape Shape;
		Shape.Kind = EPhysicsShapeKind::Mesh;
		Shape.Friction = 0.5f;
		const int32 CellCount = static_cast<int32>(std::lround(2.0f * HalfSize / CellSize));
		const uint32 Side = static_cast<uint32>(CellCount + 1);
		for (int32 Row = 0; Row <= CellCount; ++Row)
		{
			for (int32 Column = 0; Column <= CellCount; ++Column)
			{
				Shape.Vertices.emplace_back(static_cast<float>(Column) * CellSize - HalfSize,
					0.0f,
					static_cast<float>(Row) * CellSize - HalfSize);
			}
		}
		for (uint32 Row = 0; Row < static_cast<uint32>(CellCount); ++Row)
		{
			for (uint32 Column = 0; Column < static_cast<uint32>(CellCount); ++Column)
			{
				// Counter-clockwise seen from above.
				const uint32 Near = Row * Side + Column;
				const uint32 Far = Near + Side;
				Shape.Indices.insert(Shape.Indices.end(), {Near, Far, Near + 1, Near + 1, Far, Far + 1});
			}
		}
		return Shape;
	}

	/** Returns a static body of a grid of 3,200 triangles, 20 metres wide, whose top is at its origin. */
	FPhysicsBodyDescription MakeLevel()
	{
		return MakeBody(EBodyMotion::Static, FVector(0.0), {MakeLatticeShape(10.0f, 0.5f)});
	}

	/** Returns a box shape of the half extents, a trigger or not. */
	FPhysicsShape MakeBox(float HalfExtent, bool bIsTrigger)
	{
		FPhysicsShape Shape = MakeBoxShape(FVector3f(HalfExtent));
		Shape.bIsTrigger = bIsTrigger;
		return Shape;
	}

	/** Returns a dynamic cube resting on the top of MakeLevel, off the edges of its cells. */
	FPhysicsBodyDescription MakeCubeOnLevel(float HalfSize)
	{
		return MakeBody(EBodyMotion::Dynamic, FVector(0.1, HalfSize, 0.2), {MakeBoxShape(FVector3f(HalfSize))});
	}
}

TEST_SUITE("FChronoPhysicsScene")
{
	TEST_CASE("Looks at the shapes of a crate and a mesh of 3,200 triangles once, not in every sub-step it rests")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		FChronoPhysicsScene Scene;
		Scene.AddBody(MakeLevel());
		Scene.AddBody(MakeCubeOnLevel(0.5f));
		// The mesh's compound, its triangles and the crate's box.
		const int64 Judged = Scene.GetCollisionStatistics().JudgedShapeCount;
		CHECK(Judged == 3202);
		StepFrames(Scene, 60);
		const FChronoCollisionStatistics& Statistics = Scene.GetCollisionStatistics();
		CHECK(Statistics.JudgedShapeCount == Judged);
		// The crate lay on the mesh all through, and was held on it.
		CHECK(Statistics.NarrowphasePairCount == 1);
		CHECK(Statistics.HeldBoxPairCount == 1);
	}

	TEST_CASE("Judges a body that takes the place of one that was removed by its own shapes, small cube or crate")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		// A cube of 5 millimetres is not held at several points on a mesh, and a crate of a metre is.
		constexpr float CubeHalfSize = 0.0025f;
		constexpr float CrateHalfSize = 0.5f;
		for (const bool bIsCrateFirst : {true, false})
		{
			CAPTURE(bIsCrateFirst);
			FChronoPhysicsScene Scene;
			Scene.AddBody(MakeLevel());
			const int64 First = Scene.AddBody(MakeCubeOnLevel(bIsCrateFirst ? CrateHalfSize : CubeHalfSize));
			StepFrames(Scene, 10);
			CHECK(Scene.GetCollisionStatistics().NarrowphasePairCount == 1);
			CHECK(Scene.GetCollisionStatistics().HeldBoxPairCount == (bIsCrateFirst ? 1 : 0));
			Scene.RemoveBody(First);
			Scene.AddBody(MakeCubeOnLevel(bIsCrateFirst ? CubeHalfSize : CrateHalfSize));
			StepFrames(Scene, 10);
			CHECK(Scene.GetCollisionStatistics().NarrowphasePairCount == 1);
			CHECK(Scene.GetCollisionStatistics().HeldBoxPairCount == (bIsCrateFirst ? 0 : 1));
		}
	}

	TEST_CASE("Gives the narrowphase no pair of two static meshes a centimetre apart, and a pair of each with a crate "
			  "on them")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		FChronoPhysicsScene Scene;
		Scene.AddBody(MakeLevel());
		Scene.AddBody(MakeBody(EBodyMotion::Static, FVector(0.0, 0.01, 0.0), {MakeLatticeShape(10.0f, 0.5f)}));
		StepFrames(Scene, 2);
		CHECK(Scene.GetCollisionStatistics().NarrowphasePairCount == 0);
		// A dynamic body on them is paired with each.
		Scene.AddBody(MakeCubeOnLevel(0.5f));
		StepFrames(Scene, 2);
		CHECK(Scene.GetCollisionStatistics().NarrowphasePairCount == 2);
	}

	TEST_CASE("Gives the narrowphase a kinematic box inside a static one only where one of the two is a trigger")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		struct FCase
		{
			EBodyMotion OuterMotion;
			bool bIsOuterTrigger;
			EBodyMotion InnerMotion;
			bool bIsInnerTrigger;
			int32 PairCount;
		};
		const FCase Cases[] = {
			{EBodyMotion::Static, false, EBodyMotion::Kinematic, false, 0},
			{EBodyMotion::Static, false, EBodyMotion::Kinematic, true, 1},
			{EBodyMotion::Static, true, EBodyMotion::Kinematic, false, 1},
			{EBodyMotion::Kinematic, false, EBodyMotion::Kinematic, false, 0},
			{EBodyMotion::Kinematic, false, EBodyMotion::Kinematic, true, 1},
			{EBodyMotion::Static, false, EBodyMotion::Static, true, 0},
			{EBodyMotion::Static, true, EBodyMotion::Static, true, 0},
		};
		for (const FCase& Case : Cases)
		{
			CAPTURE(Case.OuterMotion);
			CAPTURE(Case.bIsOuterTrigger);
			CAPTURE(Case.InnerMotion);
			CAPTURE(Case.bIsInnerTrigger);
			FChronoPhysicsScene Scene;
			Scene.AddBody(MakeBody(Case.OuterMotion, FVector(0.0, 5.0, 0.0), {MakeBox(1.0f, Case.bIsOuterTrigger)}));
			Scene.AddBody(MakeBody(Case.InnerMotion, FVector(0.0, 5.0, 0.0), {MakeBox(0.25f, Case.bIsInnerTrigger)}));
			StepFrames(Scene, 2);
			CHECK(Scene.GetCollisionStatistics().NarrowphasePairCount == Case.PairCount);
		}
	}
}
