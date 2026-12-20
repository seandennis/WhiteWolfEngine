#include "ChronoPhysicsScene.h"
#include "Math/Quat.h"
#include "Math/Vector.h"
#include "MeshContactChoice.h"
#include "Physics/BodyMotion.h"
#include "Physics/PhysicsBodyDescription.h"
#include "Physics/PhysicsBodyState.h"
#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsShapeKind.h"
#include "TestChronoPhysics.h"

#include <doctest/doctest.h>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/trigonometric.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace
{
	/** Whether the triangles of a test's mesh share their corners or each has corners of its own, as a model's may. */
	enum class EMeshCorners : uint8
	{
		Shared,
		Split,
	};

	/** The friction of the ramps of the tests and of what slides down them. */
	constexpr float RampFriction = 0.2f;

	/** How steep the ramps of the tests are, in degrees. */
	constexpr float RampDegrees = 20.0f;

	/** How far up its ramp, from the ramp's middle, a body begins to slide or roll, in metres. */
	constexpr double RampStart = 0.85;

	/** How many frames a body slides or rolls down its ramp: a second and a half. */
	constexpr int32 RampFrames = 90;

	/** No turn. */
	const FQuat Unturned(1.0f, 0.0f, 0.0f, 0.0f);

	/**
	 * Adds a quadrilateral to a mesh as two triangles, counter-clockwise seen from the side that its corners run
	 * counter-clockwise round, which share their corners or each have corners of their own.
	 */
	void AddQuad(FPhysicsShape& Shape, const std::array<FVector3f, 4>& Corners, EMeshCorners Sharing)
	{
		const uint32 First = static_cast<uint32>(Shape.Vertices.size());
		if (Sharing == EMeshCorners::Shared)
		{
			Shape.Vertices.insert(Shape.Vertices.end(), Corners.begin(), Corners.end());
			Shape.Indices.insert(Shape.Indices.end(), {First, First + 1, First + 2, First, First + 2, First + 3});
			return;
		}
		for (const std::size_t Corner : {0u, 1u, 2u, 0u, 2u, 3u})
		{
			Shape.Indices.push_back(static_cast<uint32>(Shape.Vertices.size()));
			Shape.Vertices.push_back(Corners[Corner]);
		}
	}

	/**
	 * Returns a mesh of a square grid in the XZ plane of its body, facing up, as wide as twice HalfSize along each of
	 * its sides and turned about Y by Degrees, with two triangles in each square cell, which meet along the diagonal
	 * from the corner of the cell nearest to -X and -Z before it is turned. Its triangles share their corners, or each
	 * has corners of its own, so that a corner is at the same place up to six times.
	 */
	FPhysicsShape MakeGridShape(float HalfSize, float CellSize, float Degrees, EMeshCorners Sharing)
	{
		FPhysicsShape Shape;
		Shape.Kind = EPhysicsShapeKind::Mesh;
		Shape.Friction = RampFriction;
		const FQuat Yaw = Turn(Degrees, FVector3f(0.0f, 1.0f, 0.0f));
		const int32 CellCount = static_cast<int32>(std::lround(2.0f * HalfSize / CellSize));
		const auto Place = [&](int32 Column, int32 Row)
		{
			return Yaw *
				FVector3f(static_cast<float>(Column) * CellSize - HalfSize,
					0.0f,
					static_cast<float>(Row) * CellSize - HalfSize);
		};
		for (int32 Row = 0; Row < CellCount; ++Row)
		{
			for (int32 Column = 0; Column < CellCount; ++Column)
			{
				AddQuad(Shape,
					{Place(Column, Row), Place(Column, Row + 1), Place(Column + 1, Row + 1), Place(Column + 1, Row)},
					EMeshCorners::Split);
			}
		}
		if (Sharing == EMeshCorners::Split)
		{
			return Shape;
		}
		// The same triangles, each corner once.
		FPhysicsShape Shared = Shape;
		Shared.Vertices.clear();
		Shared.Indices.clear();
		for (const FVector3f& Corner : Shape.Vertices)
		{
			const auto Found = std::ranges::find(Shared.Vertices, Corner);
			Shared.Indices.push_back(static_cast<uint32>(Found - Shared.Vertices.begin()));
			if (Found == Shared.Vertices.end())
			{
				Shared.Vertices.push_back(Corner);
			}
		}
		return Shared;
	}

	/** Returns a static floor of a box of 6 by 1 by 6 metres whose top is at its body's origin. */
	FPhysicsShape MakeBoxFloorShape()
	{
		FPhysicsShape Shape = MakeBoxShape(FVector3f(3.0f, 0.5f, 3.0f));
		Shape.Offset = FVector3f(0.0f, -0.5f, 0.0f);
		Shape.Friction = RampFriction;
		return Shape;
	}

	/** Returns a capsule along its body's Y axis. */
	FPhysicsShape MakeCapsuleShape(float Radius, float Height)
	{
		FPhysicsShape Shape;
		Shape.Kind = EPhysicsShapeKind::Capsule;
		Shape.Radius = Radius;
		Shape.Height = Height;
		Shape.Friction = RampFriction;
		return Shape;
	}

	/**
	 * Lets a body slide or roll down a ramp of RampDegrees, from RampStart up from its middle, for RampFrames, and
	 * returns how far it went.
	 *
	 * @param Floor The shape of the ramp, as it would lie flat with its top at the origin of its body.
	 * @param Body The shape of what slides or rolls.
	 * @param High How high above the ramp the origin of the body is, measured square to the ramp.
	 * @param Lying How the body is turned on the ramp, as it would be on the ramp lying flat.
	 */
	double MeasureSlide(const FPhysicsShape& Floor, const FPhysicsShape& Body, double High, const FQuat& Lying)
	{
		FChronoPhysicsScene Scene;
		// Turned about -Z, so that the ramp goes down toward +X.
		const FQuat Tilt = Turn(-RampDegrees, FVector3f(0.0f, 0.0f, 1.0f));
		FPhysicsBodyDescription Ramp = MakeBody(EBodyMotion::Static, FVector(0.0), {Floor});
		Ramp.Rotation = Tilt;
		Scene.AddBody(Ramp);
		const FVector Start = glm::dquat(Tilt) * FVector(-RampStart, High, 0.0);
		FPhysicsBodyDescription Slider = MakeBody(EBodyMotion::Dynamic, Start, {Body});
		Slider.Rotation = glm::normalize(Tilt * Lying);
		const int64 Number = Scene.AddBody(Slider);
		StepFrames(Scene, RampFrames);
		return glm::length(Scene.GetBodyState(Number).Location - Start);
	}

	/**
	 * Lets a body slide or roll down a ramp of a mesh and checks that it goes as far as on a ramp of a box.
	 *
	 * @param OnBox How far the body went on a ramp of a box, which MeasureSlide gave.
	 */
	void CheckSlideAsOnBox(
		double OnBox, const FPhysicsShape& Grid, const FPhysicsShape& Body, double High, const FQuat& Lying)
	{
		const double OnGrid = MeasureSlide(Grid, Body, High, Lying);
		INFO("On a box ", OnBox, " m, on a mesh ", OnGrid, " m");
		CHECK(OnGrid == doctest::Approx(OnBox).epsilon(0.02));
	}

	/**
	 * Returns a static mesh of a floor at y = 0 up to a wall across X at StepX, as high as StepHeight, and the top of
	 * the step beyond it, 2 metres deep along Z, each of the three a quadrilateral with corners of its own, as a model
	 * has.
	 */
	FPhysicsShape MakeStepShape(float StepX, float StepHeight)
	{
		FPhysicsShape Shape;
		Shape.Kind = EPhysicsShapeKind::Mesh;
		Shape.Friction = 0.5f;
		AddQuad(Shape,
			{FVector3f(-3.0f, 0.0f, -1.0f),
				FVector3f(-3.0f, 0.0f, 1.0f),
				FVector3f(StepX, 0.0f, 1.0f),
				FVector3f(StepX, 0.0f, -1.0f)},
			EMeshCorners::Split);
		AddQuad(Shape,
			{FVector3f(StepX, 0.0f, -1.0f),
				FVector3f(StepX, 0.0f, 1.0f),
				FVector3f(StepX, StepHeight, 1.0f),
				FVector3f(StepX, StepHeight, -1.0f)},
			EMeshCorners::Split);
		AddQuad(Shape,
			{FVector3f(StepX, StepHeight, -1.0f),
				FVector3f(StepX, StepHeight, 1.0f),
				FVector3f(StepX + 2.0f, StepHeight, 1.0f),
				FVector3f(StepX + 2.0f, StepHeight, -1.0f)},
			EMeshCorners::Split);
		return Shape;
	}

	/**
	 * Returns a static mesh of two slopes of 20 degrees that meet along Z at x = 0, whose normals are 40 degrees apart,
	 * each of two triangles that face up.
	 */
	FPhysicsShape MakeSmallValleyShape()
	{
		const float Rise = 2.0f * std::tan(glm::radians(20.0f));
		FPhysicsShape Shape;
		Shape.Kind = EPhysicsShapeKind::Mesh;
		Shape.Friction = 0.5f;
		AddQuad(Shape,
			{FVector3f(-2.0f, Rise, -1.0f),
				FVector3f(-2.0f, Rise, 1.0f),
				FVector3f(0.0f, 0.0f, 1.0f),
				FVector3f(0.0f, 0.0f, -1.0f)},
			EMeshCorners::Shared);
		AddQuad(Shape,
			{FVector3f(0.0f, 0.0f, -1.0f),
				FVector3f(0.0f, 0.0f, 1.0f),
				FVector3f(2.0f, Rise, 1.0f),
				FVector3f(2.0f, Rise, -1.0f)},
			EMeshCorners::Shared);
		return Shape;
	}
}

TEST_SUITE("FChronoPhysicsScene")
{
	TEST_CASE("Slides a crate down a mesh of many triangles as far as down a box, along and across their edges")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		for (const float HalfSize : {0.4f, 0.1f})
		{
			CAPTURE(HalfSize);
			FPhysicsShape Crate = MakeBoxShape(FVector3f(HalfSize));
			Crate.Friction = RampFriction;
			const double OnBox = MeasureSlide(MakeBoxFloorShape(), Crate, HalfSize, Unturned);
			// Along the edges of the cells and across their diagonals, and with the grid turned, across both.
			for (const float Degrees : {0.0f, 45.0f})
			{
				for (const EMeshCorners Sharing : {EMeshCorners::Shared, EMeshCorners::Split})
				{
					CAPTURE(Degrees);
					CAPTURE(static_cast<int32>(Sharing));
					CheckSlideAsOnBox(OnBox, MakeGridShape(2.0f, 0.5f, Degrees, Sharing), Crate, HalfSize, Unturned);
				}
			}
		}
	}

	TEST_CASE("Rolls a ball and a capsule down a mesh of many triangles as far as down a box")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FPhysicsShape Grid = MakeGridShape(2.0f, 0.5f, 0.0f, EMeshCorners::Split);
		FPhysicsShape Ball = MakeBallShape(0.4f);
		Ball.Friction = RampFriction;
		CheckSlideAsOnBox(MeasureSlide(MakeBoxFloorShape(), Ball, 0.4, Unturned), Grid, Ball, 0.4, Unturned);
		// Lying across the ramp, so that it rolls.
		const FPhysicsShape Capsule = MakeCapsuleShape(0.2f, 0.4f);
		const FQuat Across = Turn(90.0f, FVector3f(1.0f, 0.0f, 0.0f));
		CheckSlideAsOnBox(MeasureSlide(MakeBoxFloorShape(), Capsule, 0.2, Across), Grid, Capsule, 0.2, Across);
	}

	TEST_CASE("Gives the solver no more contacts of a crate that rests on many triangles of a mesh than of one group")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		FChronoPhysicsScene Scene;
		// The crate is a metre wide, over 32 triangles.
		const FPhysicsShape Grid = MakeGridShape(2.0f, 0.25f, 0.0f, EMeshCorners::Split);
		Scene.AddBody(MakeBody(EBodyMotion::Static, FVector(0.0), {Grid}));
		Scene.AddBody(MakeBody(EBodyMotion::Dynamic, FVector(0.0, 0.5, 0.0), {MakeBoxShape(FVector3f(0.5f))}));
		StepFrames(Scene, 60);
		const int32 Count = Scene.GetSolverContactCount();
		// Seventeen in Debug and Release: those that bear, and those of the rounded edges of the crate, which Bullet
		// finds within its envelope of the triangles beside it and which do not bear.
		INFO("The solver was given ", Count, " contacts");
		CHECK(Count >= 4);
		CHECK(Count <= FMeshContactChoice::MostChosenOfGroup);
	}

	TEST_CASE(
		"Gives the solver no more contacts of each crate where one slides over many triangles past another than of "
		"one group")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		FChronoPhysicsScene Scene;
		Scene.AddBody(
			MakeBody(EBodyMotion::Static, FVector(0.0), {MakeGridShape(2.0f, 0.25f, 0.0f, EMeshCorners::Split)}));
		const int64 Slider =
			Scene.AddBody(MakeBody(EBodyMotion::Dynamic, FVector(-1.2, 0.5, -0.6), {MakeBoxShape(FVector3f(0.5f))}));
		Scene.AddBody(MakeBody(EBodyMotion::Dynamic, FVector(0.6, 0.5, 0.9), {MakeBoxShape(FVector3f(0.5f))}));
		StepFrames(Scene, 30);
		// Bullet reports the contacts of the crate on the triangles that it comes onto after those of the other crate,
		// and those of the triangles that it still lies on before them: each crate's are still chosen together.
		Scene.SetLinearVelocity(Slider, FVector3f(2.0f, 0.0f, 0.0f));
		int32 MostCount = 0;
		for (int32 Frame = 0; Frame < 60; ++Frame)
		{
			StepFrames(Scene, 1);
			MostCount = std::max(MostCount, Scene.GetSolverContactCount());
		}
		INFO("The solver was given at most ", MostCount, " contacts");
		CHECK(MostCount >= 8);
		CHECK(MostCount <= 2 * FMeshContactChoice::MostChosenOfGroup);
	}

	TEST_CASE("Rests a plank 5 cm thick that is dropped flat from 20 cm onto a mesh of two triangles")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		FChronoPhysicsScene Scene;
		Scene.AddBody(
			MakeBody(EBodyMotion::Static, FVector(0.0), {MakeGridShape(30.0f, 60.0f, 0.0f, EMeshCorners::Shared)}));
		const int64 Plank = Scene.AddBody(
			MakeBody(EBodyMotion::Dynamic, FVector(0.3, 0.225, -0.2), {MakeBoxShape(FVector3f(1.0f, 0.025f, 0.25f))}));
		StepFrames(Scene, 120);
		CheckNear(Scene.GetBodyState(Plank).Location, FVector(0.3, 0.025, -0.2), 1.0e-3);
	}

	TEST_CASE("Rests a plate 1 cm thick that is dropped turned from 1 to 10 m onto a mesh of two triangles, wherever "
			  "it lands")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		// The engine's plane scaled 60 times, with the friction of a collider's default.
		FPhysicsShape Plane = MakeGridShape(30.0f, 60.0f, 0.0f, EMeshCorners::Shared);
		Plane.Friction = 0.5f;
		for (const FVector Place :
			{FVector(0.0), FVector(0.3, 0.0, 0.2), FVector(1.1, 0.0, -0.7), FVector(-2.5, 0.0, 4.0)})
		{
			for (const double Height : {1.0, 4.0, 10.0})
			{
				for (const float Degrees : {3.0f, 8.0f, 18.0f, 30.0f})
				{
					CAPTURE(Place.x);
					CAPTURE(Place.z);
					CAPTURE(Height);
					CAPTURE(Degrees);
					FChronoPhysicsScene Scene;
					Scene.AddBody(MakeBody(EBodyMotion::Static, FVector(0.0), {Plane}));
					FPhysicsBodyDescription Description = MakeBody(EBodyMotion::Dynamic,
						Place + FVector(0.0, Height, 0.0),
						{MakeBoxShape(FVector3f(0.5f, 0.005f, 0.5f))});
					Description.Rotation = Turn(Degrees, FVector3f(0.6f, 0.0f, 0.8f));
					const int64 Plate = Scene.AddBody(Description);
					// It lands on one corner and swings the far side down over the same triangle, whose corners are
					// held before they are in the mesh (D-126); without them it passed through from 1 m at every place.
					StepFrames(Scene, static_cast<int32>(std::lround(60.0 * std::sqrt(2.0 * Height / 9.81))) + 120);
					CheckNear(Scene.GetBodyState(Plate).Location.y, 0.005, 1.0e-3);
				}
			}
		}
	}

	TEST_CASE(
		"Rests a plank 5 cm thick that is dropped turned from 3 to 10 m onto a mesh of triangles of half a metre, "
		"wherever it lands")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		// Of 3,200 triangles, 20 metres wide, with the friction of a collider's default.
		FPhysicsShape Grid = MakeGridShape(10.0f, 0.5f, 0.0f, EMeshCorners::Shared);
		Grid.Friction = 0.5f;
		// The places of the drops onto two large triangles in ChronoPhysicsShapesTests.cpp, of which it passes through
		// at three from 3 m.
		for (const FVector Place :
			{FVector(0.0), FVector(0.3, 0.0, 0.2), FVector(1.1, 0.0, -0.7), FVector(-2.5, 0.0, 4.0)})
		{
			for (const double Height : {3.0, 5.0, 8.0, 10.0})
			{
				for (const float Degrees : {6.0f, 10.0f, 14.0f, 22.0f})
				{
					CAPTURE(Place.x);
					CAPTURE(Place.z);
					CAPTURE(Height);
					CAPTURE(Degrees);
					FChronoPhysicsScene Scene;
					Scene.AddBody(MakeBody(EBodyMotion::Static, FVector(0.0), {Grid}));
					FPhysicsBodyDescription Description = MakeBody(EBodyMotion::Dynamic,
						Place + FVector(0.0, Height, 0.0),
						{MakeBoxShape(FVector3f(1.0f, 0.025f, 0.25f))});
					Description.Rotation = Turn(Degrees, FVector3f(0.6f, 0.0f, 0.8f));
					const int64 Plank = Scene.AddBody(Description);
					// From 10 m it comes down at 14 m/s, 6 cm in a sub-step, more than its half thickness: its far end,
					// which lands after its near end, is held by contacts that do not bear yet (FMeshContactChoice). It
					// rests within a micrometre in Debug and Release, also with the scene 3.7 m along X.
					StepFrames(Scene, static_cast<int32>(std::lround(60.0 * std::sqrt(2.0 * Height / 9.81))) + 120);
					CheckNear(Scene.GetBodyState(Plank).Location.y, 0.025, 1.0e-3);
				}
			}
		}
	}

	TEST_CASE("Gives a crate on a mesh nothing of a triangle without an area, at rest and sliding over it")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		// A grid of triangles of half a metre, and the same grid with one more triangle, of three of its corners in one
		// line along X, which the engine leaves out of a mesh and the scene does not (D-126).
		FPhysicsShape Grid = MakeGridShape(2.0f, 0.5f, 0.0f, EMeshCorners::Shared);
		Grid.Friction = 0.5f;
		FPhysicsShape WithSliver = Grid;
		for (const float X : {-0.5f, 0.0f, 0.5f})
		{
			const auto Found = std::ranges::find(WithSliver.Vertices, FVector3f(X, 0.0f, 0.0f));
			REQUIRE(Found != WithSliver.Vertices.end());
			WithSliver.Indices.push_back(static_cast<uint32>(Found - WithSliver.Vertices.begin()));
		}
		// A crate of a metre over the line, at rest, and one that slides along it.
		const auto Play = [](const FPhysicsShape& Floor, const FVector3f& Velocity, int32& OutCount)
		{
			FChronoPhysicsScene Scene;
			Scene.AddBody(MakeBody(EBodyMotion::Static, FVector(0.0), {Floor}));
			const int64 Crate =
				Scene.AddBody(MakeBody(EBodyMotion::Dynamic, FVector(-0.6, 0.5, 0.1), {MakeBoxShape(FVector3f(0.5f))}));
			StepFrames(Scene, 30);
			Scene.SetLinearVelocity(Crate, Velocity);
			OutCount = 0;
			for (int32 Frame = 0; Frame < 90; ++Frame)
			{
				StepFrames(Scene, 1);
				OutCount = std::max(OutCount, Scene.GetSolverContactCount());
			}
			return Scene.GetBodyState(Crate).Location;
		};
		for (const FVector3f& Velocity : {FVector3f(0.0f), FVector3f(2.0f, 0.0f, 0.0f)})
		{
			CAPTURE(Velocity.x);
			int32 Count = 0;
			int32 CountWithSliver = 0;
			const FVector End = Play(Grid, Velocity, Count);
			const FVector EndWithSliver = Play(WithSliver, Velocity, CountWithSliver);
			// The same to the last bit in Debug and Release. Its points given to the solver, the sliding crate ended
			// 0.40 m away; its corners left out and Bullet's points given, 2.4 mm; its edges taken for the grid's,
			// 3.4 um, as the edges under it were outer.
			CHECK(CountWithSliver == Count);
			CheckNear(EndWithSliver, End, 1.0e-9);
		}
	}

	TEST_CASE("Rests a crate in a valley of a mesh on the rounded edges of its box, where Bullet's box rests")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		// Two slopes of 30 degrees that meet along Z at x = 0, each of two triangles that face up.
		const float Rise = 2.0f * std::tan(glm::radians(30.0f));
		FPhysicsShape Valley;
		Valley.Kind = EPhysicsShapeKind::Mesh;
		Valley.Friction = 0.5f;
		AddQuad(Valley,
			{FVector3f(-2.0f, Rise, -1.0f),
				FVector3f(-2.0f, Rise, 1.0f),
				FVector3f(0.0f, 0.0f, 1.0f),
				FVector3f(0.0f, 0.0f, -1.0f)},
			EMeshCorners::Shared);
		AddQuad(Valley,
			{FVector3f(0.0f, 0.0f, -1.0f),
				FVector3f(0.0f, 0.0f, 1.0f),
				FVector3f(2.0f, Rise, 1.0f),
				FVector3f(2.0f, Rise, -1.0f)},
			EMeshCorners::Shared);
		FChronoPhysicsScene Scene;
		Scene.AddBody(MakeBody(EBodyMotion::Static, FVector(0.0), {Valley}));
		// A level crate of a metre rests on its two bottom edges, which Bullet rounds by the body's margin of a
		// centimetre: its middle is then the core's half size of 0.49 m and (0.01 + 0.49 sin 30) / cos 30 above the
		// line, 0.78445 m, where its sharp corners would hold it at 0.5 + 0.5 tan 30, 0.78868 m.
		const double Half = 0.5;
		const double Margin = 0.01;
		const double Core = Half - Margin;
		const double Sine = std::sin(glm::radians(30.0));
		const double Cosine = std::cos(glm::radians(30.0));
		const double Resting = Core + (Margin + Core * Sine) / Cosine;
		const int64 Crate = Scene.AddBody(MakeBody(EBodyMotion::Dynamic,
			FVector(0.0, Half + Half * Sine / Cosine + 0.01, 0.0),
			{MakeBoxShape(FVector3f(0.5f))}));
		StepFrames(Scene, 120);
		// Within 0.4 micrometres in Debug and Release, also without the corners that the scene adds, and 4.2 mm higher
		// with sharp corners in their place.
		CheckNear(Scene.GetBodyState(Crate).Location, FVector(0.0, Resting, 0.0), 1.0e-3);
	}

	TEST_CASE("Gives the solver a small cube's corner over the line of a valley for each side, as the two push apart")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		for (const double Shift : {0.0, 3.7})
		{
			CAPTURE(Shift);
			FChronoPhysicsScene Scene;
			Scene.AddBody(MakeBody(EBodyMotion::Static, FVector(Shift, 0.0, 0.0), {MakeSmallValleyShape()}));
			// A cube of a centimetre, whose margin is a millimetre, begun with corners of its core over the line, where
			// it comes to rest on the slope at -X with two of its upper corners, which bear nothing, over the line.
			// Each is over both triangles, and its points as Bullet rounds the cube, moved by the margin against each
			// side's normal, are 0.68 millimetres apart, closer than FMeshContactChoice::TouchDistance, and push 40
			// degrees apart: one contact does not give the other.
			constexpr double Half = 0.005;
			const int64 Cube = Scene.AddBody(MakeBody(EBodyMotion::Dynamic,
				FVector(Shift + 0.003, Half + 0.003 * std::tan(glm::radians(20.0)), 0.1),
				{MakeBoxShape(FVector3f(static_cast<float>(Half)))}));
			StepFrames(Scene, 30);
			const int32 Count = Scene.GetSolverContactCount();
			// Eleven in Debug and Release, also with the scene 3.7 m along X; nine where the point over the second
			// triangle is taken to be given by that over the first, as it is if their normals are not compared. Ten
			// is between the two, a contact from each: only one compiler has played this scene.
			INFO("The solver was given ", Count, " contacts");
			CHECK(Count >= 10);
			CHECK(Count <= 2 * FMeshContactChoice::MostChosenOfGroup);
			CHECK(Scene.GetBodyState(Cube).Location.y < 0.02);
		}
	}

	TEST_CASE("Keeps crates at rest on a mesh of many triangles where their edges and corners lie on its edges")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		FChronoPhysicsScene Scene;
		Scene.AddBody(
			MakeBody(EBodyMotion::Static, FVector(0.0), {MakeGridShape(2.0f, 0.5f, 0.0f, EMeshCorners::Shared)}));
		// A side of the small crate lies along an edge of the grid, and a corner of it on a diagonal.
		const std::vector<FVector> Starts = {FVector(-0.1, 0.1, 0.2), FVector(1.0, 0.5, -1.0)};
		const std::vector<int64> Crates = {
			Scene.AddBody(MakeBody(EBodyMotion::Dynamic, Starts[0], {MakeBoxShape(FVector3f(0.1f))})),
			Scene.AddBody(MakeBody(EBodyMotion::Dynamic, Starts[1], {MakeBoxShape(FVector3f(0.5f))}))};
		// They settle by a fraction of a millimetre as they are first held up, and then stay: the small one, of whose
		// four corners Bullet finds three in turn, creeps by a tenth of a millimetre in the four seconds.
		StepFrames(Scene, 60);
		std::vector<FVector> Settled;
		for (const int64 Crate : Crates)
		{
			Settled.push_back(Scene.GetBodyState(Crate).Location);
		}
		StepFrames(Scene, 240);
		for (std::size_t Index = 0; Index < Crates.size(); ++Index)
		{
			CAPTURE(Index);
			CheckNear(Settled[Index], Starts[Index], 1.0e-3);
			CheckNear(Scene.GetBodyState(Crates[Index]).Location, Settled[Index], 5.0e-4);
		}
	}

	TEST_CASE("Keeps a small crate at rest on a mesh of many triangles, giving the solver each of its corners once")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		FPhysicsShape Grid = MakeGridShape(2.0f, 0.5f, 0.0f, EMeshCorners::Shared);
		Grid.Friction = 0.5f;
		for (const FVector Start : {FVector(0.12, 0.1, 0.37), FVector(0.62, 0.1, -0.13)})
		{
			CAPTURE(Start.x);
			CAPTURE(Start.z);
			FChronoPhysicsScene Scene;
			Scene.AddBody(MakeBody(EBodyMotion::Static, FVector(0.0), {Grid}));
			const int64 Crate = Scene.AddBody(MakeBody(EBodyMotion::Dynamic, Start, {MakeBoxShape(FVector3f(0.1f))}));
			StepFrames(Scene, 900);
			// A corner of the box that Bullet finds a point at too is given once, as Bullet's (D-126): it moved 19
			// micrometres in 15 seconds at worst, in Debug and Release and with the scene 3.7 m along X. Given twice,
			// the corner is pushed twice as hard as the others, and the crate crept 1.4 to 2.4 millimetres.
			const FVector End = Scene.GetBodyState(Crate).Location;
			CheckNear(FVector(End.x, Start.y, End.z), Start, 1.0e-4);
		}
	}

	TEST_CASE("Stops a crate that slides into a step of a mesh, low or high, without lifting it onto the step's edge")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		constexpr float StepX = 1.0f;
		constexpr float HalfSize = 0.25f;
		// The lowest step is a little higher than the crate is rounded, so that the crate meets the step's edge with a
		// rounded edge of its own, which pushes it back along a normal that leans up, and must not be lifted by it.
		for (const float StepHeight : {0.012f, 0.1f, 0.3f})
		{
			CAPTURE(StepHeight);
			FChronoPhysicsScene Scene;
			Scene.AddBody(MakeBody(EBodyMotion::Static, FVector(0.0), {MakeStepShape(StepX, StepHeight)}));
			const int64 Crate = Scene.AddBody(
				MakeBody(EBodyMotion::Dynamic, FVector(0.45, HalfSize, 0.0), {MakeBoxShape(FVector3f(HalfSize))}));
			// Fast enough to reach the step at about a metre a second.
			Scene.SetLinearVelocity(Crate, FVector3f(2.0f, 0.0f, 0.0f));
			StepFrames(Scene, 120);
			const FPhysicsBodyState State = Scene.GetBodyState(Crate);
			CHECK(State.Location.x <= StepX - HalfSize + 0.005);
			CheckNear(State.Location.y, HalfSize, 0.001);
		}
	}

	TEST_CASE("Slides a crate without friction over the ridges of a mesh that bends away at each edge as fast as the "
			  "height that it lost says")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		for (const float Bend : {1.5f, 3.0f})
		{
			// A flat run of 4 metres, then strips of a metre, each bending away from the one before by Bend, to 30
			// degrees, 6 metres wide and without friction.
			FPhysicsShape Arc;
			Arc.Kind = EPhysicsShapeKind::Mesh;
			Arc.Friction = 0.0f;
			std::vector<FVector3f> Profile = {FVector3f(-4.0f, 0.0f, 0.0f), FVector3f(0.0f)};
			const int32 StripCount = static_cast<int32>(std::lround(30.0f / Bend));
			for (int32 Strip = 1; Strip <= StripCount; ++Strip)
			{
				const float Angle = glm::radians(Bend * static_cast<float>(Strip));
				Profile.push_back(Profile.back() + FVector3f(std::cos(Angle), -std::sin(Angle), 0.0f));
			}
			for (std::size_t Index = 0; Index + 1 < Profile.size(); ++Index)
			{
				const FVector3f Across(0.0f, 0.0f, 3.0f);
				AddQuad(Arc,
					{Profile[Index] - Across,
						Profile[Index] + Across,
						Profile[Index + 1] + Across,
						Profile[Index + 1] - Across},
					EMeshCorners::Shared);
			}
			for (const float HalfSize : {0.1f, 0.4f})
			{
				CAPTURE(Bend);
				CAPTURE(HalfSize);
				FChronoPhysicsScene Scene;
				Scene.AddBody(MakeBody(EBodyMotion::Static, FVector(0.0), {Arc}));
				FPhysicsShape Box = MakeBoxShape(FVector3f(HalfSize));
				Box.Friction = 0.0f;
				const int64 Crate = Scene.AddBody(MakeBody(EBodyMotion::Dynamic, FVector(-3.0, HalfSize, 0.0), {Box}));
				StepFrames(Scene, 30);
				Scene.SetLinearVelocity(Crate, FVector3f(1.0f, 0.0f, 0.0f));
				StepFrames(Scene, 1);
				const double StartHeight = Scene.GetBodyState(Crate).Location.y;
				// Until its middle is half a metre from the end of the arc, where it is on the last strip.
				int32 Frame = 0;
				while (
					Scene.GetBodyState(Crate).Location.x < static_cast<double>(Profile.back().x) - 0.5 && Frame < 600)
				{
					StepFrames(Scene, 1);
					++Frame;
				}
				// Bullet's normals at the ridges, which lean past the next strip's, took a quarter of the crate of 0.2
				// metres' speed at 1.5 degrees and a third at 3; held between the normals of the two strips, it loses
				// 0.5 and 0.9 percent, and the crate of 0.8 metres 1.1 and 2.0, in Debug and Release, by turning onto
				// each strip.
				const FPhysicsBodyState State = Scene.GetBodyState(Crate);
				const double Expected = std::sqrt(1.0 + 2.0 * 9.81 * (StartHeight - State.Location.y));
				const double Speed = glm::length(glm::dvec3(State.LinearVelocity));
				INFO("It went ", Speed, " m/s where its height says ", Expected);
				CHECK(Frame < 600);
				CHECK(Speed >= 0.95 * Expected);
				CHECK(Speed <= 1.01 * Expected);
			}
		}
	}
}
