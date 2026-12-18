#include "ChronoCollisionStatistics.h"
#include "ChronoPhysicsScene.h"
#include "Math/Quat.h"
#include "Math/Vector.h"
#include "Physics/BodyMotion.h"
#include "Physics/PhysicsBodyDescription.h"
#include "Physics/PhysicsBodyState.h"
#include "Physics/PhysicsContact.h"
#include "Physics/PhysicsRayHit.h"
#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsShapeKind.h"
#include "TestChronoPhysics.h"

#include <doctest/doctest.h>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cmath>
#include <optional>
#include <vector>

namespace
{
	/** The friction of the ramps of the tests and of what slides down them. */
	constexpr float RampFriction = 0.2f;

	/** How steep the ramps of the tests are, in degrees. */
	constexpr float RampDegrees = 20.0f;

	/** How far up its ramp, from the ramp's middle, a body begins to slide or roll, in metres. */
	constexpr double RampStart = 0.85;

	/** How many frames a body slides or rolls down its ramp: a second and a half. */
	constexpr int32 RampFrames = 90;

	/**
	 * Returns a mesh of a flat square grid in the XZ plane of its body, facing up, centred on its origin, of cells of a
	 * quarter of a metre with two triangles each, whose triangles share their corners. Grids of every size lie on one
	 * lattice, so that the triangles under a place are the same in each.
	 *
	 * @param CellCount How many cells along each side, an even number.
	 */
	FPhysicsShape MakeGridShape(uint32 CellCount)
	{
		constexpr float CellSize = 0.25f;
		const float HalfSize = static_cast<float>(CellCount) * CellSize / 2.0f;
		FPhysicsShape Shape;
		Shape.Kind = EPhysicsShapeKind::Mesh;
		Shape.Friction = RampFriction;
		const uint32 Side = CellCount + 1;
		for (uint32 Row = 0; Row <= CellCount; ++Row)
		{
			for (uint32 Column = 0; Column <= CellCount; ++Column)
			{
				Shape.Vertices.emplace_back(static_cast<float>(Column) * CellSize - HalfSize,
					0.0f,
					static_cast<float>(Row) * CellSize - HalfSize);
			}
		}
		for (uint32 Row = 0; Row < CellCount; ++Row)
		{
			for (uint32 Column = 0; Column < CellCount; ++Column)
			{
				// Counter-clockwise seen from above.
				const uint32 Near = Row * Side + Column;
				const uint32 Far = Near + Side;
				Shape.Indices.insert(Shape.Indices.end(), {Near, Far, Near + 1, Near + 1, Far, Far + 1});
			}
		}
		return Shape;
	}

	/**
	 * Returns a grid 20 metres wide, of 12,800 triangles, which the scene splits into four parts of 3,200, whose
	 * borders are along X = 0 and Z = 0: in two halves across X, the first of two sides that are as long, and each of
	 * them in two across Z.
	 */
	FPhysicsShape MakeSplitGridShape()
	{
		FPhysicsShape Shape = MakeGridShape(80);
		REQUIRE(Shape.Indices.size() / 3 > static_cast<std::size_t>(FChronoPhysicsScene::MeshPartTriangleCount));
		return Shape;
	}

	/** Returns a grid 4 metres wide, of 512 triangles, which the scene keeps whole. */
	FPhysicsShape MakeWholeGridShape()
	{
		FPhysicsShape Shape = MakeGridShape(16);
		REQUIRE(Shape.Indices.size() / 3 <= static_cast<std::size_t>(FChronoPhysicsScene::MeshPartTriangleCount));
		return Shape;
	}

	/** Returns a static floor of a box of 6 by 1 by 6 metres whose top is at its body's origin. */
	FPhysicsShape MakeBoxFloorShape()
	{
		FPhysicsShape Shape = MakeBoxShape(FVector3f(3.0f, 0.5f, 3.0f));
		Shape.Offset = FVector3f(0.0f, -0.5f, 0.0f);
		Shape.Friction = RampFriction;
		return Shape;
	}

	/** Returns a shape of the ramps' friction, of a box of the half extents or of a ball of the radius. */
	FPhysicsShape MakeSlider(EPhysicsShapeKind Kind, float Size)
	{
		FPhysicsShape Shape = Kind == EPhysicsShapeKind::Box ? MakeBoxShape(FVector3f(Size)) : MakeBallShape(Size);
		Shape.Friction = RampFriction;
		return Shape;
	}

	/**
	 * Lets a body slide or roll down a ramp of RampDegrees toward +X, from RampStart up from its middle, at Z across
	 * it, for RampFrames, and returns how far it went.
	 *
	 * @param Floor The shape of the ramp, as it would lie flat with its top at the origin of its body.
	 * @param Body The shape of what slides or rolls, whose origin is as high as Size above the ramp.
	 */
	double MeasureSlide(const FPhysicsShape& Floor, const FPhysicsShape& Body, float Size, double Z)
	{
		FChronoPhysicsScene Scene;
		const FQuat Tilt = Turn(-RampDegrees, FVector3f(0.0f, 0.0f, 1.0f));
		FPhysicsBodyDescription Ramp = MakeBody(EBodyMotion::Static, FVector(0.0), {Floor});
		Ramp.Rotation = Tilt;
		Scene.AddBody(Ramp);
		const FVector Start = glm::dquat(Tilt) * FVector(-RampStart, Size, Z);
		FPhysicsBodyDescription Slider = MakeBody(EBodyMotion::Dynamic, Start, {Body});
		Slider.Rotation = Tilt;
		const int64 Number = Scene.AddBody(Slider);
		StepFrames(Scene, RampFrames);
		return glm::length(Scene.GetBodyState(Number).Location - Start);
	}

	/** Returns a crate of a metre at rest on the top of a floor whose top is at Y = 0, at a place across it. */
	FPhysicsBodyDescription MakeCrate(double X, double Z)
	{
		return MakeBody(EBodyMotion::Dynamic, FVector(X, 0.5, Z), {MakeBoxShape(FVector3f(0.5f))});
	}

	/** Steps a frame, and returns how many of its contacts are of the two bodies. */
	int32 StepAndCountContacts(FChronoPhysicsScene& Scene, int64 First, int64 Second)
	{
		std::vector<FPhysicsContact> Contacts;
		Scene.Step(FrameSeconds, Contacts);
		int32 Count = 0;
		for (const FPhysicsContact& Contact : Contacts)
		{
			const bool bIsPair = (Contact.FirstBody == First && Contact.SecondBody == Second) ||
				(Contact.FirstBody == Second && Contact.SecondBody == First);
			Count += bIsPair ? 1 : 0;
		}
		return Count;
	}
}

TEST_SUITE("FChronoPhysicsScene")
{
	TEST_CASE("A crate slides across the borders of the parts of a split mesh as far as down a ramp of a box")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FPhysicsShape Crate = MakeSlider(EPhysicsShapeKind::Box, 0.4f);
		const double OnBox = MeasureSlide(MakeBoxFloorShape(), Crate, 0.4f, 0.0);
		const FPhysicsShape Grid = MakeSplitGridShape();
		// Across the border at X = 0, away from the border at Z = 0 and along it.
		for (const double Z : {5.0, 0.0})
		{
			CAPTURE(Z);
			const double OnGrid = MeasureSlide(Grid, Crate, 0.4f, Z);
			INFO("On a box ", OnBox, " m, on the split mesh ", OnGrid, " m");
			CHECK(OnGrid == doctest::Approx(OnBox).epsilon(0.02));
		}
	}

	TEST_CASE("A ball rolls along the border between two parts of a split mesh as far as down a ramp of a box")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FPhysicsShape Ball = MakeSlider(EPhysicsShapeKind::Sphere, 0.4f);
		const double OnBox = MeasureSlide(MakeBoxFloorShape(), Ball, 0.4f, 0.0);
		const double OnGrid = MeasureSlide(MakeSplitGridShape(), Ball, 0.4f, 0.0);
		INFO("On a box ", OnBox, " m, on the split mesh ", OnGrid, " m");
		CHECK(OnGrid == doctest::Approx(OnBox).epsilon(0.02));
	}

	TEST_CASE(
		"A crate at rest across the corner of four parts of a split mesh is one pair, of as many contacts as whole")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		// The place across the corner of the four parts, and inside one.
		const FVector Corner(0.1, 0.5, 0.2);
		const FVector Inside(5.1, 0.5, 5.2);
		// The contacts that the solver is given of a crate at the corner's place on a grid that is not split, whose
		// triangles under the crate are those under it on the split grid.
		int32 WholeContacts = 0;
		{
			FChronoPhysicsScene Scene;
			Scene.AddBody(MakeBody(EBodyMotion::Static, FVector(0.0), {MakeWholeGridShape()}));
			const int64 Crate = Scene.AddBody(MakeCrate(Corner.x, Corner.z));
			StepFrames(Scene, 31);
			CheckNear(Scene.GetBodyState(Crate).Location, Corner, 1.0e-3);
			WholeContacts = Scene.GetSolverContactCount();
		}
		for (const FVector& Place : {Inside, Corner})
		{
			CAPTURE(Place);
			FChronoPhysicsScene Scene;
			const int64 Grid = Scene.AddBody(MakeBody(EBodyMotion::Static, FVector(0.0), {MakeSplitGridShape()}));
			const int64 Crate = Scene.AddBody(MakeCrate(Place.x, Place.z));
			StepFrames(Scene, 30);
			// Reported once, as of the mesh's body, by whichever parts it touches.
			CHECK(StepAndCountContacts(Scene, Crate, Grid) == 1);
			CheckNear(Scene.GetBodyState(Crate).Location, Place, 1.0e-3);
			// Bullet pairs the crate with the part under it alone, so that it looks at no triangle of the others, and
			// with each of the four under the corner.
			CHECK(Scene.GetCollisionStatistics().NarrowphasePairCount == (Place == Corner ? 4 : 1));
			// The contacts of all four parts are chosen from together, as of one mesh (FMeshContactChoice).
			const int32 Contacts = Scene.GetSolverContactCount();
			INFO("The solver was given ", Contacts, " contacts, and ", WholeContacts, " on the whole grid");
			CHECK(Contacts >= 4);
			if (Place == Corner)
			{
				CHECK(Contacts == WholeContacts);
			}
		}
	}

	TEST_CASE("A static body of a split mesh that is moved or removed during a game takes all its parts")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		// A crate on each of the four parts.
		const FVector Places[] = {
			FVector(-5.1, 0.5, -5.2), FVector(5.1, 0.5, -5.2), FVector(-5.1, 0.5, 5.2), FVector(5.1, 0.5, 5.2)};
		for (const bool bIsRemoved : {false, true})
		{
			CAPTURE(bIsRemoved);
			FChronoPhysicsScene Scene;
			const int64 Grid = Scene.AddBody(MakeBody(EBodyMotion::Static, FVector(0.0), {MakeSplitGridShape()}));
			std::vector<int64> Crates;
			for (const FVector& Place : Places)
			{
				Crates.push_back(Scene.AddBody(MakeCrate(Place.x, Place.z)));
			}
			StepFrames(Scene, 10);
			if (bIsRemoved)
			{
				Scene.RemoveBody(Grid);
			}
			else
			{
				Scene.MoveBody(Grid, FVector(0.0, -2.0, 0.0), FQuat(1.0f, 0.0f, 0.0f, 0.0f));
			}
			StepFrames(Scene, 60);
			for (std::size_t Index = 0; Index < Crates.size(); ++Index)
			{
				CAPTURE(Index);
				const FVector Location = Scene.GetBodyState(Crates[Index]).Location;
				if (bIsRemoved)
				{
					// A second of free fall is 4.9 metres.
					CHECK(Location.y < -4.0);
				}
				else
				{
					CheckNear(Location, Places[Index] - FVector(0.0, 2.0, 0.0), 1.0e-3);
				}
			}
		}
	}

	TEST_CASE("A ray meets a split mesh once, as its body, also where it goes down the corner of four parts")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		FChronoPhysicsScene Scene;
		const int64 Grid = Scene.AddBody(MakeBody(EBodyMotion::Static, FVector(0.0), {MakeSplitGridShape()}));
		StepFrames(Scene, 1);
		for (const FVector& Start : {FVector(0.0, 5.0, 0.0), FVector(5.1, 5.0, 5.2)})
		{
			CAPTURE(Start);
			const std::optional<FPhysicsRayHit> Hit = Scene.RayCast(Start, FVector3f(0.0f, -1.0f, 0.0f), 10.0);
			REQUIRE(Hit.has_value());
			CHECK(Hit->Body == Grid);
			CheckNear(Hit->Point, FVector(Start.x, 0.0, Start.z), 1.0e-9);
		}
	}

	TEST_CASE("A split mesh played twice comes out the same to the last bit")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FPhysicsShape Grid = MakeSplitGridShape();
		const FPhysicsShape Crate = MakeSlider(EPhysicsShapeKind::Box, 0.4f);
		// Down the corner of the four parts.
		const double First = MeasureSlide(Grid, Crate, 0.4f, 0.1);
		const double Second = MeasureSlide(Grid, Crate, 0.4f, 0.1);
		CHECK(First == Second);
	}
}
