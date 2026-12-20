#include "ChronoPhysicsScene.h"
#include "Math/Quat.h"
#include "Math/Vector.h"
#include "Physics/BodyMotion.h"
#include "Physics/PhysicsBodyDescription.h"
#include "Physics/PhysicsBodyState.h"
#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsShapeKind.h"
#include "TestChronoPhysics.h"

#include <doctest/doctest.h>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <numbers>
#include <utility>
#include <vector>

namespace
{
	/** How far apart the corners of the meshes of these tests are along X and Z, in metres. */
	constexpr double CellSize = 0.5;

	/** The half size of the crates of these tests: they are a metre wide. */
	constexpr float CrateHalfSize = 0.5f;

	/** How many frames a body of these tests is played: two seconds. */
	constexpr int32 PlayFrames = 120;

	/** The height of a surface over a place in the XZ plane. */
	using FHeight = std::function<double(double X, double Z)>;

	/**
	 * Returns a static mesh of a surface over the XZ plane, from -HalfX to HalfX and -HalfZ to HalfZ, of cells of
	 * CellSize, each two triangles that face up and meet along the diagonal from its corner nearest to -X and +Z, with
	 * its corners at the heights that a function gives, in single precision as a model has them.
	 */
	FPhysicsShape MakeSurfaceShape(double HalfX, double HalfZ, const FHeight& Height)
	{
		FPhysicsShape Shape;
		Shape.Kind = EPhysicsShapeKind::Mesh;
		Shape.Friction = 0.5f;
		const int32 Columns = static_cast<int32>(std::lround(2.0 * HalfX / CellSize));
		const int32 Rows = static_cast<int32>(std::lround(2.0 * HalfZ / CellSize));
		for (int32 Row = 0; Row <= Rows; ++Row)
		{
			for (int32 Column = 0; Column <= Columns; ++Column)
			{
				const double X = Column * CellSize - HalfX;
				const double Z = Row * CellSize - HalfZ;
				Shape.Vertices.emplace_back(
					static_cast<float>(X), static_cast<float>(Height(X, Z)), static_cast<float>(Z));
			}
		}
		for (int32 Row = 0; Row < Rows; ++Row)
		{
			for (int32 Column = 0; Column < Columns; ++Column)
			{
				const uint32 Corner = static_cast<uint32>(Row * (Columns + 1) + Column);
				const uint32 Next = Corner + 1;
				const uint32 Below = Corner + static_cast<uint32>(Columns + 1);
				Shape.Indices.insert(Shape.Indices.end(), {Corner, Below, Next, Next, Below, Below + 1});
			}
		}
		return Shape;
	}

	/** A flat surface at y = 0. */
	double Flat(double /*X*/, double /*Z*/)
	{
		return 0.0;
	}

	/** Hills of 40 cm, 24 m from one to the next along X and along Z. */
	double Hills(double X, double Z)
	{
		const double Wave = 2.0 * std::numbers::pi / 24.0;
		return 0.4 * std::sin(Wave * X) * std::sin(Wave * Z);
	}

	/** The tangent of 10 degrees, the angle of the valley and the rim of these tests. */
	const double TenDegrees = std::tan(glm::radians(10.0));

	/** A valley along Z whose sides go up by 10 degrees on both sides of the line x = 0. */
	double Valley(double X, double /*Z*/)
	{
		return TenDegrees * std::abs(X);
	}

	/** A level top that ends at the line x = 0 in a slope down by 10 degrees. */
	double Rim(double X, double /*Z*/)
	{
		return X <= 0.0 ? 0.0 : -TenDegrees * X;
	}

	/** A slope down along X by 20 degrees. */
	double Slope(double X, double /*Z*/)
	{
		return -std::tan(glm::radians(20.0)) * X;
	}

	/**
	 * Returns a static mesh of a profile in the XY plane, from point to point along it, drawn out along Z from -1 to 1:
	 * each piece two triangles that face where the profile turns to its left, up for a profile along +X.
	 */
	FPhysicsShape MakeProfileShape(const std::vector<FVector2D>& Profile)
	{
		FPhysicsShape Shape;
		Shape.Kind = EPhysicsShapeKind::Mesh;
		Shape.Friction = 0.5f;
		for (const FVector2D& Point : Profile)
		{
			Shape.Vertices.emplace_back(static_cast<float>(Point.x), static_cast<float>(Point.y), -1.0f);
			Shape.Vertices.emplace_back(static_cast<float>(Point.x), static_cast<float>(Point.y), 1.0f);
		}
		for (uint32 Piece = 0; Piece + 1 < static_cast<uint32>(Profile.size()); ++Piece)
		{
			const uint32 Near = 2 * Piece;
			Shape.Indices.insert(Shape.Indices.end(), {Near, Near + 1, Near + 2, Near + 2, Near + 1, Near + 3});
		}
		return Shape;
	}

	/** How a body went: where it ended, and how low and how high its middle went from where it began. */
	struct FBodyRun
	{
		FVector Start = FVector(0.0);
		FVector End = FVector(0.0);
		FQuat EndRotation = FQuat(1.0f, 0.0f, 0.0f, 0.0f);
		double MostSunk = 0.0;
		double MostRisen = 0.0;
	};

	/** Plays bodies on a static surface, and says of each how it went. */
	std::vector<FBodyRun> PlayOnSurface(
		const FPhysicsShape& Surface, const std::vector<FPhysicsBodyDescription>& Bodies)
	{
		FChronoPhysicsScene Scene;
		Scene.AddBody(MakeBody(EBodyMotion::Static, FVector(0.0), {Surface}));
		std::vector<int64> Numbers;
		std::vector<FBodyRun> Runs;
		for (const FPhysicsBodyDescription& Body : Bodies)
		{
			Numbers.push_back(Scene.AddBody(Body));
			Runs.push_back(FBodyRun{Body.Location, Body.Location, Body.Rotation, 0.0, 0.0});
		}
		for (int32 Frame = 0; Frame < PlayFrames; ++Frame)
		{
			StepFrames(Scene, 1);
			for (std::size_t Index = 0; Index < Runs.size(); ++Index)
			{
				const double Height = Scene.GetBodyState(Numbers[Index]).Location.y - Runs[Index].Start.y;
				Runs[Index].MostSunk = std::max(Runs[Index].MostSunk, -Height);
				Runs[Index].MostRisen = std::max(Runs[Index].MostRisen, Height);
			}
		}
		for (std::size_t Index = 0; Index < Runs.size(); ++Index)
		{
			const FPhysicsBodyState State = Scene.GetBodyState(Numbers[Index]);
			Runs[Index].End = State.Location;
			Runs[Index].EndRotation = State.Rotation;
		}
		return Runs;
	}

	/** Returns a crate a metre wide, turned about Y by Degrees, its middle at a place. */
	FPhysicsBodyDescription MakeCrate(const FVector& Middle, float Degrees)
	{
		FPhysicsBodyDescription Crate =
			MakeBody(EBodyMotion::Dynamic, Middle, {MakeBoxShape(FVector3f(CrateHalfSize))});
		Crate.Rotation = Turn(Degrees, FVector3f(0.0f, 1.0f, 0.0f));
		return Crate;
	}

	/**
	 * How far a crate begun inside a flat mesh may end above or below where it rests on it, and sink below where it
	 * began, in metres: a crate begun a few centimetres inside comes out to rest within 0.2 mm in Debug and Release,
	 * and sinks none.
	 */
	constexpr double RestTolerance = 0.005;
	constexpr double MostSunkOnFlat = 0.004;
}

TEST_SUITE("FChronoPhysicsScene")
{
	TEST_CASE("Lifts a crate begun up to 10 cm inside a flat mesh onto it, wherever its faces lie on the mesh's edges")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FPhysicsShape Surface = MakeSurfaceShape(5.0, 5.0, Flat);
		// The middle of a crate a metre wide on a line of the mesh puts its faces on lines; beside them by 1 cm and
		// 3 cm, and well away, a quarter of a cell.
		const std::vector<double> Shifts = {0.0, 0.01, 0.03, 0.25};
		for (const double Inside : {0.005, 0.01, 0.02, 0.05, 0.1})
		{
			for (const float Degrees : {0.0f, 30.0f})
			{
				CAPTURE(Inside);
				CAPTURE(Degrees);
				std::vector<FPhysicsBodyDescription> Crates;
				for (std::size_t Index = 0; Index < Shifts.size(); ++Index)
				{
					const double X = -3.0 + 2.0 * static_cast<double>(Index) + Shifts[Index];
					Crates.push_back(MakeCrate(FVector(X, CrateHalfSize - Inside, -1.0 + Shifts[Index]), Degrees));
				}
				const std::vector<FBodyRun> Runs = PlayOnSurface(Surface, Crates);
				for (std::size_t Index = 0; Index < Runs.size(); ++Index)
				{
					CAPTURE(Shifts[Index]);
					INFO("flat ",
						Inside,
						" ",
						Degrees,
						" ",
						Shifts[Index],
						" end ",
						Runs[Index].End.y - CrateHalfSize,
						" sunk ",
						Runs[Index].MostSunk,
						" risen ",
						Runs[Index].MostRisen);
					CheckNear(Runs[Index].End.y, CrateHalfSize, RestTolerance);
					CHECK(Runs[Index].MostSunk <= MostSunkOnFlat);
				}
			}
		}
	}

	TEST_CASE("Lifts a crate whose body's origin is below a mesh onto it, by the side that the middle of its box is on")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FPhysicsShape Surface = MakeSurfaceShape(5.0, 5.0, Flat);
		// The box is a metre above the origin of its body, which is below the mesh while the box is 2 cm inside it: the
		// side of the box's contacts is the side of its middle, not of its body's origin.
		FPhysicsShape Box = MakeBoxShape(FVector3f(CrateHalfSize));
		Box.Offset = FVector3f(0.0f, 1.0f, 0.0f);
		for (const double Shift : {0.0, 0.03})
		{
			CAPTURE(Shift);
			const FVector Start(0.5 + Shift, CrateHalfSize - 0.02 - 1.0, 0.5 + Shift);
			const std::vector<FBodyRun> Runs = PlayOnSurface(Surface, {MakeBody(EBodyMotion::Dynamic, Start, {Box})});
			INFO("offset ", Shift, " end ", Runs[0].End.y + 1.0 - CrateHalfSize, " sunk ", Runs[0].MostSunk);
			CheckNear(Runs[0].End.y, CrateHalfSize - 1.0, RestTolerance);
			CHECK(Runs[0].MostSunk <= MostSunkOnFlat);
		}
	}

	TEST_CASE("Keeps crates begun partly inside hills of a mesh on them, from 2 cm below to 6 cm above resting")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FPhysicsShape Surface = MakeSurfaceShape(10.0, 5.0, Hills);
		for (const double Shift : {0.0, 0.13})
		{
			CAPTURE(Shift);
			// Twenty crates, their middles half a metre above the hills under them, so that a hill under a crate's side
			// is inside it.
			std::vector<FPhysicsBodyDescription> Crates;
			for (int32 Index = 0; Index < 20; ++Index)
			{
				const double X = ((Index % 10) - 4.5) * 1.8 + 0.1 + Shift;
				const double Z = ((Index / 10) - 1.0) * 1.8 + 0.1 + Shift;
				Crates.push_back(MakeCrate(FVector(X, Hills(X, Z) + CrateHalfSize, Z), 0.0f));
			}
			const std::vector<FBodyRun> Runs = PlayOnSurface(Surface, Crates);
			for (std::size_t Index = 0; Index < Runs.size(); ++Index)
			{
				CAPTURE(Index);
				const FVector& End = Runs[Index].End;
				const double AboveHill = End.y - Hills(End.x, End.z);
				INFO("hills ",
					Shift,
					" ",
					Index,
					" above ",
					AboveHill,
					" sunk ",
					Runs[Index].MostSunk,
					" risen ",
					Runs[Index].MostRisen);
				CHECK(AboveHill >= CrateHalfSize - 0.02);
				CHECK(AboveHill <= CrateHalfSize + 0.06);
			}
		}
	}

	TEST_CASE("Lifts a crate begun 2 cm inside a mesh at the line of a valley or a rim as one put clear of it")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		for (const FHeight& Height : {FHeight(Valley), FHeight(Rim)})
		{
			const FPhysicsShape Surface = MakeSurfaceShape(5.0, 5.0, Height);
			for (const double X : {0.0, 0.1, -0.25})
			{
				CAPTURE(X);
				// Level, its lowest bottom corner 1 cm clear of the surface, or 2 cm inside it, with its middle on a
				// line of the mesh across the valley or the rim, so that the edges of its sides that go across lie on
				// lines too.
				const double Highest = std::max(Height(X - CrateHalfSize, 0.0), Height(X + CrateHalfSize, 0.0));
				const std::vector<FBodyRun> Runs = PlayOnSurface(Surface,
					{MakeCrate(FVector(X, Highest + CrateHalfSize + 0.01, -2.0), 0.0f),
						MakeCrate(FVector(X, Highest + CrateHalfSize - 0.02, 2.0), 0.0f)});
				INFO("profile ",
					X,
					" clear ",
					Runs[0].End.y,
					" inside ",
					Runs[1].End.y,
					" x ",
					Runs[0].End.x,
					" ",
					Runs[1].End.x,
					" sunk ",
					Runs[1].MostSunk);
				CheckNear(Runs[1].End.y, Runs[0].End.y, 0.01);
				CheckNear(Runs[1].End.x, Runs[0].End.x, 0.03);
			}
		}
	}

	TEST_CASE("Keeps a crate begun 5 cm inside a slope of a mesh on it, as one put clear of it")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FPhysicsShape Surface = MakeSurfaceShape(5.0, 5.0, Slope);
		// Lying on the slope, which its friction holds it on, 1 cm clear of it or 5 cm inside it.
		const FQuat Tilt = Turn(-20.0f, FVector3f(0.0f, 0.0f, 1.0f));
		const FVector Up = glm::dquat(Tilt) * FVector(0.0, 1.0, 0.0);
		for (const double X : {0.0, 0.13, 0.25})
		{
			CAPTURE(X);
			std::vector<FPhysicsBodyDescription> Crates;
			for (const double Clear : {0.01, -0.05})
			{
				const double Z = Clear > 0.0 ? -2.0 : 2.0;
				FPhysicsBodyDescription Crate =
					MakeCrate(FVector(X, Slope(X, Z), Z) + Up * (CrateHalfSize + Clear), 0.0f);
				Crate.Rotation = Tilt;
				Crates.push_back(Crate);
			}
			const std::vector<FBodyRun> Runs = PlayOnSurface(Surface, Crates);
			const auto Above = [&Up](const FVector& Middle)
			{
				return glm::dot(Middle - FVector(0.0, 0.0, Middle.z), Up);
			};
			INFO("slope ",
				X,
				" clear ",
				Above(Runs[0].End),
				" inside ",
				Above(Runs[1].End),
				" moved ",
				glm::length(Runs[0].End - Runs[0].Start),
				" ",
				glm::length(Runs[1].End - Runs[1].Start));
			CheckNear(Above(Runs[0].End), CrateHalfSize, 0.002);
			CheckNear(Above(Runs[1].End), CrateHalfSize, 0.002);
			CHECK(glm::length(Runs[1].End - Runs[1].Start) <= 0.2);
		}
	}

	TEST_CASE("Lifts a ball and a capsule begun 5 cm inside a slope of a mesh onto it, to roll down it")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FPhysicsShape Surface = MakeSurfaceShape(5.0, 5.0, Slope);
		const FQuat Tilt = Turn(-20.0f, FVector3f(0.0f, 0.0f, 1.0f));
		const FVector Up = glm::dquat(Tilt) * FVector(0.0, 1.0, 0.0);
		const auto Above = [&Up](const FVector& Middle)
		{
			return glm::dot(Middle - FVector(0.0, 0.0, Middle.z), Up);
		};
		constexpr float Radius = 0.3f;
		FPhysicsShape Capsule;
		Capsule.Kind = EPhysicsShapeKind::Capsule;
		Capsule.Radius = Radius;
		Capsule.Height = 0.6f;
		Capsule.Friction = 0.5f;
		FPhysicsShape Ball = MakeBallShape(Radius);
		Ball.Friction = 0.5f;
		for (const FPhysicsShape& Shape : {Ball, Capsule})
		{
			CAPTURE(static_cast<int32>(Shape.Kind));
			const FVector Start = FVector(-3.0, Slope(-3.0, 0.0), 0.0) + Up * (static_cast<double>(Radius) - 0.05);
			FPhysicsBodyDescription Body = MakeBody(EBodyMotion::Dynamic, Start, {Shape});
			// A capsule lies across the slope, so that it rolls.
			Body.Rotation = glm::normalize(Tilt * Turn(90.0f, FVector3f(1.0f, 0.0f, 0.0f)));
			const std::vector<FBodyRun> Runs = PlayOnSurface(Surface, {Body});
			INFO("roll above ", Above(Runs[0].End), " moved ", Runs[0].End.x - Start.x);
			CheckNear(Above(Runs[0].End), Radius, 0.002);
			CHECK(Runs[0].End.x - Start.x >= 1.0);
		}
	}

	TEST_CASE(
		"Pushes a plank 5 cm thick begun past its middle inside a flat mesh out by the side that it is less deep in")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		const FPhysicsShape Surface = MakeSurfaceShape(5.0, 5.0, Flat);
		const FVector3f HalfExtents(1.0f, 0.025f, 0.25f);
		// Its middle 1 cm above the mesh, and 1 cm below it, so that it is less deep in the mesh from below.
		const std::vector<FBodyRun> Runs = PlayOnSurface(Surface,
			{MakeBody(EBodyMotion::Dynamic, FVector(-2.1, 0.01, 0.2), {MakeBoxShape(HalfExtents)}),
				MakeBody(EBodyMotion::Dynamic, FVector(1.9, -0.01, 0.2), {MakeBoxShape(HalfExtents)})});
		INFO("plank above ", Runs[0].End.y, " below ", Runs[1].End.y);
		CheckNear(Runs[0].End.y, 0.025, 0.002);
		CHECK(Runs[1].End.y < -1.0);
	}

	TEST_CASE("Pushes a crate begun 2 cm inside the wall of a step of a mesh out of the wall, as a step of boxes does")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		constexpr float StepX = 1.0f;
		constexpr float HalfSize = 0.25f;
		for (const float StepHeight : {0.1f, 0.3f})
		{
			CAPTURE(StepHeight);
			// A floor at y = 0 up to a wall across X at StepX, which faces -X, and the top of the step beyond it, each
			// two triangles that share their corners; and the same step of two box colliders.
			FPhysicsShape Shape;
			Shape.Kind = EPhysicsShapeKind::Mesh;
			Shape.Friction = 0.5f;
			Shape.Vertices = {FVector3f(-3.0f, 0.0f, -1.0f),
				FVector3f(-3.0f, 0.0f, 1.0f),
				FVector3f(StepX, 0.0f, 1.0f),
				FVector3f(StepX, 0.0f, -1.0f),
				FVector3f(StepX, StepHeight, 1.0f),
				FVector3f(StepX, StepHeight, -1.0f),
				FVector3f(StepX + 2.0f, StepHeight, 1.0f),
				FVector3f(StepX + 2.0f, StepHeight, -1.0f)};
			Shape.Indices = {0, 1, 2, 0, 2, 3, 3, 2, 4, 3, 4, 5, 5, 4, 6, 5, 6, 7};
			FPhysicsShape Floor = MakeBoxShape(FVector3f(2.0f, 0.5f, 1.0f));
			Floor.Offset = FVector3f(StepX - 2.0f, -0.5f, 0.0f);
			FPhysicsShape Step = MakeBoxShape(FVector3f(1.0f, (StepHeight + 1.0f) / 2.0f, 1.0f));
			Step.Offset = FVector3f(StepX + 1.0f, (StepHeight - 1.0f) / 2.0f, 0.0f);
			// Where the crate ends, and how high its middle goes.
			const auto Play = [&](const std::vector<FPhysicsShape>& Ground)
			{
				FChronoPhysicsScene Scene;
				Scene.AddBody(MakeBody(EBodyMotion::Static, FVector(0.0), Ground));
				const int64 Crate = Scene.AddBody(MakeBody(EBodyMotion::Dynamic,
					FVector(StepX - HalfSize + 0.02, HalfSize, 0.0),
					{MakeBoxShape(FVector3f(HalfSize))}));
				// Thrown against the wall at a metre a second, as the crate of D-126's test that slides into a step
				// comes. Pushed out of the wall, it comes back off it at 0.65 to 0.8 m/s, and friction stops it 8 to
				// 9 cm from the wall, as much off a step of boxes as off the mesh.
				Scene.SetLinearVelocity(Crate, FVector3f(1.0f, 0.0f, 0.0f));
				double Highest = 0.0;
				for (int32 Frame = 0; Frame < PlayFrames; ++Frame)
				{
					StepFrames(Scene, 1);
					Highest = std::max(Highest, Scene.GetBodyState(Crate).Location.y);
				}
				return std::pair<FVector, double>(Scene.GetBodyState(Crate).Location, Highest);
			};
			const auto [MeshEnd, MeshHighest] = Play({Shape});
			const auto [BoxEnd, BoxHighest] = Play({Floor, Step});
			INFO("step x ",
				MeshEnd.x - (StepX - HalfSize),
				" boxes ",
				BoxEnd.x - (StepX - HalfSize),
				" y ",
				MeshEnd.y - HalfSize,
				" highest ",
				MeshHighest - HalfSize,
				" boxes ",
				BoxHighest - HalfSize);
			CHECK(MeshEnd.x <= StepX - HalfSize + 0.005);
			CheckNear(MeshEnd.x, BoxEnd.x, 0.012);
			CheckNear(MeshEnd.y, HalfSize, 0.001);
			CHECK(MeshHighest <= HalfSize + 0.06);
		}
	}

	TEST_CASE("Holds a body begun inside the top of a ledge of a mesh that hangs over its edge, as one put clear of it")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		// A ledge: a level top at y = 0 up to x = 0, a wall down from there to a floor 3 m below.
		const FPhysicsShape Ledge = MakeProfileShape({{-4.0, 0.0}, {0.0, 0.0}, {0.0, -3.0}, {4.0, -3.0}});
		// A body like an L: an arm along X on the top that reaches 20 cm over the edge, and an arm that hangs down from
		// its end beyond the edge, a centimetre clear of the wall, of the same weight, so that its centre of mass is
		// over the top. Its far corners are behind the plane of the wall, which the arm on the top is in once it is in
		// the top.
		FPhysicsShape OnTop = MakeBoxShape(FVector3f(0.5f, 0.1f, 0.15f));
		OnTop.Offset = FVector3f(-0.3f, 0.0f, 0.0f);
		FPhysicsShape Hanging = MakeBoxShape(FVector3f(0.1f, 0.5f, 0.15f));
		Hanging.Offset = FVector3f(0.11f, -0.4f, 0.0f);
		for (const double Inside : {0.0, 0.01, 0.02, 0.05})
		{
			CAPTURE(Inside);
			const std::vector<FBodyRun> Runs = PlayOnSurface(
				Ledge, {MakeBody(EBodyMotion::Dynamic, FVector(0.0, 0.1 - Inside, 0.0), {OnTop, Hanging})});
			INFO("ledge ",
				Inside,
				" end ",
				Runs[0].End.x,
				" ",
				Runs[0].End.y - 0.1,
				" sunk ",
				Runs[0].MostSunk,
				" risen ",
				Runs[0].MostRisen);
			CheckNear(Runs[0].End.y, 0.1, 0.002);
			CheckNear(Runs[0].End.x, 0.0, 0.01);
		}
	}

	TEST_CASE("Lifts a plank 5 cm thick begun 2 cm inside a mesh onto it, wherever it lies across the mesh's triangles")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		// Where the hills are all but flat, near the origin, rising by less than a degree, with its lowest corner 2 cm
		// inside the mesh, so that every part of it is less deep in the mesh than its middle.
		const FPhysicsShape Surface = MakeSurfaceShape(10.0, 10.0, Hills);
		const float PlankHalfHeight = 0.025f;
		const std::vector<FVector3f> BottomCorners = {FVector3f(-1.0f, -PlankHalfHeight, -0.25f),
			FVector3f(-1.0f, -PlankHalfHeight, 0.25f),
			FVector3f(1.0f, -PlankHalfHeight, -0.25f),
			FVector3f(1.0f, -PlankHalfHeight, 0.25f)};
		// How far its bottom corner nearest the hills is above them, below zero inside them, by the hills that the mesh
		// is made of: between the corners of the mesh, its triangles are a millimetre below them or less.
		const auto FindLeastGap = [&BottomCorners](const FVector& Middle, const FQuat& Rotation)
		{
			double Least = 1.0e9;
			for (const FVector3f& Corner : BottomCorners)
			{
				const FVector Place = Middle + FVector(Rotation * Corner);
				Least = std::min(Least, Place.y - Hills(Place.x, Place.z));
			}
			return Least;
		};
		for (const float Degrees : {0.0f, 30.0f})
		{
			// Its middle on lines of the mesh, a little off them, and well away.
			for (const double Shift : {0.0, 0.01, 0.03, 0.13})
			{
				CAPTURE(Degrees);
				CAPTURE(Shift);
				const double Place = 0.5 + Shift;
				FPhysicsBodyDescription Plank = MakeBody(EBodyMotion::Dynamic,
					FVector(Place, 0.0, Place),
					{MakeBoxShape(FVector3f(1.0f, PlankHalfHeight, 0.25f))});
				Plank.Rotation = Turn(Degrees, FVector3f(0.0f, 1.0f, 0.0f));
				// A centimetre clear of the hills, and 2 cm inside them.
				FPhysicsBodyDescription Clear = Plank;
				Clear.Location.y = -FindLeastGap(Plank.Location, Plank.Rotation) + 0.01;
				Plank.Location.y = Clear.Location.y - 0.03;
				const FBodyRun ClearRun = PlayOnSurface(Surface, {Clear})[0];
				const FBodyRun Run = PlayOnSurface(Surface, {Plank})[0];
				INFO("plank ",
					Degrees,
					" ",
					Shift,
					" clear ",
					ClearRun.End.y,
					" inside ",
					Run.End.y,
					" gap ",
					FindLeastGap(Run.End, Run.EndRotation),
					" risen ",
					Run.MostRisen);
				CheckNear(Run.End.y, ClearRun.End.y, 0.002);
				CheckNear(Run.End.x, ClearRun.End.x, 0.01);
				CheckNear(Run.End.z, ClearRun.End.z, 0.01);
			}
		}
	}
}
