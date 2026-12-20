#include "MeshBoxCorners.h"

#include "Math/Vector.h"
#include "MeshBoxCorner.h"
#include "MeshContactChoice.h"

#include <doctest/doctest.h>
#include <glm/geometric.hpp>

#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>

namespace
{
	/** The axes of a box that is not turned. */
	const std::array<FVector, 3> LevelAxes = {FVector(1.0, 0.0, 0.0), FVector(0.0, 1.0, 0.0), FVector(0.0, 0.0, 1.0)};

	/** The way up, the normal of the side of a level triangle that a box over it is on. */
	const FVector Up(0.0, 1.0, 0.0);

	/** How far in front of a triangle's plane the tests find corners. */
	constexpr double Reach = 0.0625;

	/** A triangle of the plane y = 0 far larger than the boxes of the tests, around the origin. */
	const std::array<FVector, 3> LargeTriangle = {
		FVector(-10.0, 0.0, 10.0), FVector(10.0, 0.0, 10.0), FVector(0.0, 0.0, -10.0)};

	/**
	 * A triangle of the plane y = 0 with a corner at the origin and edges of a metre along X and Z, whose corners run
	 * clockwise seen from above.
	 */
	const std::array<FVector, 3> SmallTriangle = {
		FVector(0.0, 0.0, 0.0), FVector(1.0, 0.0, 0.0), FVector(0.0, 0.0, 1.0)};

	/** A level box of half a metre on each side, with a margin of a quarter of a metre, its core a quarter of it. */
	FMeshBoxCorners MakeLevelBox(const FVector& Middle)
	{
		return FMeshBoxCorners(Middle, LevelAxes, FVector(0.5), 0.25);
	}

	/** A level box of half a metre on each side and a margin of an eighth, whose core corners are an eighth out. */
	FMeshBoxCorners MakeSmallBox(const FVector& Middle)
	{
		return FMeshBoxCorners(Middle, LevelAxes, FVector(0.25), 0.125);
	}

	/** Returns how many corners of a box are over a triangle. */
	int32 CountOverTriangle(const FMeshBoxCorners& Box, const std::array<FVector, 3>& Triangle, const FVector& Side)
	{
		std::array<FMeshBoxCorner, FMeshBoxCorners::CornerCount> Corners;
		return Box.FindOverTriangle(Triangle, Side, Reach, Corners);
	}

	/** A normal that leans from the way up by an angle in degrees, toward +X. */
	FVector MakeLeaningNormal(double Degrees)
	{
		const double Angle = Degrees * std::numbers::pi / 180.0;
		return FVector(std::sin(Angle), std::cos(Angle), 0.0);
	}

	/** Checks that two points are the same to within a nanometre, for numbers that are not exact. */
	void CheckNear(const FVector& Actual, const FVector& Expected)
	{
		CAPTURE(Actual.x);
		CAPTURE(Actual.y);
		CAPTURE(Actual.z);
		CHECK(glm::length(Actual - Expected) <= 1.0e-9);
	}
}

TEST_SUITE("FMeshBoxCorners")
{
	TEST_CASE("Holds the corners of the box's core in the order of their bits, the margin taken off each half length")
	{
		const FMeshBoxCorners Box(FVector(1.0, 2.0, 3.0), LevelAxes, FVector(0.5, 0.75, 1.0), 0.25);

		const std::array<FVector, FMeshBoxCorners::CornerCount>& Corners = Box.GetCoreCorners();
		CHECK(Corners[0] == FVector(0.75, 1.5, 2.25));
		CHECK(Corners[1] == FVector(1.25, 1.5, 2.25));
		CHECK(Corners[2] == FVector(0.75, 2.5, 2.25));
		CHECK(Corners[3] == FVector(1.25, 2.5, 2.25));
		CHECK(Corners[4] == FVector(0.75, 1.5, 3.75));
		CHECK(Corners[5] == FVector(1.25, 1.5, 3.75));
		CHECK(Corners[6] == FVector(0.75, 2.5, 3.75));
		CHECK(Corners[7] == FVector(1.25, 2.5, 3.75));
	}

	TEST_CASE("Finds the lower corners of a level box over a large triangle, each moved by the margin toward the plane")
	{
		const FMeshBoxCorners Box = MakeLevelBox(FVector(0.0, 0.5, 0.0));

		std::array<FMeshBoxCorner, FMeshBoxCorners::CornerCount> Corners;
		REQUIRE(Box.FindOverTriangle(LargeTriangle, Up, Reach, Corners) == 4);
		// The corners 0, 1, 4 and 5, below the middle: the core's corners a quarter of a metre up, moved down by the
		// margin onto the plane, where the box as Bullet rounds it touches it, and not the box's sharp corners.
		const std::array<FVector, 4> Expected = {
			FVector(-0.25, 0.0, -0.25), FVector(0.25, 0.0, -0.25), FVector(-0.25, 0.0, 0.25), FVector(0.25, 0.0, 0.25)};
		for (std::size_t Index = 0; Index < Expected.size(); ++Index)
		{
			CAPTURE(Index);
			CHECK(Corners[Index].Point == Expected[Index]);
			CHECK(Corners[Index].Foot == Expected[Index]);
			CHECK(Corners[Index].Distance == 0.0);
		}
	}

	TEST_CASE("Moves the lowest corner of a box turned 45 degrees by the margin along the side, not along its diagonal")
	{
		// Turned about Z: its first axis leans up toward +X, its second up toward -X.
		const double Half = std::sqrt(0.5);
		const FMeshBoxCorners Box(FVector(0.0, 1.0, 0.0),
			{FVector(Half, Half, 0.0), FVector(-Half, Half, 0.0), FVector(0.0, 0.0, 1.0)},
			FVector(0.5),
			0.25);

		std::array<FMeshBoxCorner, FMeshBoxCorners::CornerCount> Corners;
		// The reach takes in the lowest edge, whose corners are half the core's diagonal across, 0.354 m, below the
		// middle, and not the two beside it, which are level with the middle.
		REQUIRE(Box.FindOverTriangle(LargeTriangle, Up, 0.5, Corners) == 2);
		const double LowestHeight = 1.0 - 0.5 * Half - 0.25;
		CheckNear(Corners[0].Point, FVector(0.0, LowestHeight, -0.25));
		CheckNear(Corners[1].Point, FVector(0.0, LowestHeight, 0.25));
		CheckNear(Corners[0].Foot, FVector(0.0, 0.0, -0.25));
		CheckNear(Corners[1].Foot, FVector(0.0, 0.0, 0.25));
		CHECK(Corners[0].Distance == doctest::Approx(LowestHeight).epsilon(1.0e-12));
		CHECK(Corners[1].Distance == doctest::Approx(LowestHeight).epsilon(1.0e-12));
	}

	TEST_CASE("Finds a corner at the reach from the plane and not one a hair beyond it")
	{
		// The lower corners a sixteenth of a metre, the reach, above the plane.
		CHECK(CountOverTriangle(MakeLevelBox(FVector(0.0, 0.5625, 0.0)), LargeTriangle, Up) == 4);
		CHECK(CountOverTriangle(MakeLevelBox(FVector(0.0, 0.5625 + 1.0 / 1048576.0, 0.0)), LargeTriangle, Up) == 0);
	}

	TEST_CASE("Finds a corner behind the plane, at a distance below zero")
	{
		const FMeshBoxCorners Box = MakeLevelBox(FVector(0.0, 0.375, 0.0));

		std::array<FMeshBoxCorner, FMeshBoxCorners::CornerCount> Corners;
		// The upper corners are 0.375 m in front of the plane, beyond the reach.
		REQUIRE(Box.FindOverTriangle(LargeTriangle, Up, Reach, Corners) == 4);
		CHECK(Corners[0].Point == FVector(-0.25, -0.125, -0.25));
		CHECK(Corners[0].Foot == FVector(-0.25, 0.0, -0.25));
		CHECK(Corners[0].Distance == -0.125);
		CHECK(Corners[3].Distance == -0.125);
	}

	TEST_CASE("Finds a corner whose foot is on an edge of the triangle, and not one just beside it")
	{
		// The lower corners at z = 0, on the first edge, and at z = 0.25, inside.
		CHECK(CountOverTriangle(MakeSmallBox(FVector(0.5, 0.25, 0.125)), SmallTriangle, Up) == 4);
		CHECK(CountOverTriangle(MakeSmallBox(FVector(0.5, 0.25, 0.125 - 1.0 / 1024.0)), SmallTriangle, Up) == 2);
		// The lower corners at x = 0, on the last edge, whose turn comes after those of two edges that the foot is
		// inside of.
		CHECK(CountOverTriangle(MakeSmallBox(FVector(0.125, 0.25, 0.5)), SmallTriangle, Up) == 4);
		CHECK(CountOverTriangle(MakeSmallBox(FVector(0.125 - 1.0 / 1024.0, 0.25, 0.5)), SmallTriangle, Up) == 2);
	}

	TEST_CASE("Finds a corner whose foot is on a corner of the triangle, and not one just beside it")
	{
		// The lower corners at the triangle's corner, on its two edges from there and inside.
		CHECK(CountOverTriangle(MakeSmallBox(FVector(0.125, 0.25, 0.125)), SmallTriangle, Up) == 4);
		// Moved a hair away from the triangle along X and Z: only the corner that was inside is still over it.
		const double Beside = 0.125 - 1.0 / 1024.0;
		CHECK(CountOverTriangle(MakeSmallBox(FVector(Beside, 0.25, Beside)), SmallTriangle, Up) == 1);
	}

	TEST_CASE(
		"Finds the corners of a box behind the triangle on the side that it is on, whose corners run the other way")
	{
		const FVector Down(0.0, -1.0, 0.0);
		const FMeshBoxCorners Box = MakeSmallBox(FVector(0.375, -0.25, 0.25));

		std::array<FMeshBoxCorner, FMeshBoxCorners::CornerCount> Corners;
		// The upper corners, 2, 3, 6 and 7, moved up by the margin onto the plane.
		REQUIRE(Box.FindOverTriangle(SmallTriangle, Down, Reach, Corners) == 4);
		CHECK(Corners[0].Point == FVector(0.25, 0.0, 0.125));
		CHECK(Corners[3].Point == FVector(0.5, 0.0, 0.375));
		CHECK(Corners[0].Distance == 0.0);
		// On the edge along X and beside it, from below.
		CHECK(CountOverTriangle(MakeSmallBox(FVector(0.5, -0.25, 0.125)), SmallTriangle, Down) == 4);
		CHECK(CountOverTriangle(MakeSmallBox(FVector(0.5, -0.25, 0.125 - 1.0 / 1024.0)), SmallTriangle, Down) == 2);
	}

	TEST_CASE(
		"Finds a corner whose foot is on any edge or on a corner of the triangle seen from behind it, and not one "
		"just beside it")
	{
		const FVector Down(0.0, -1.0, 0.0);
		const double Hair = 1.0 / 1024.0;
		// From below, the turn of each edge that a foot is inside of is above zero, and a foot on an edge whose turn
		// comes after one of those has a turn of zero. On the second edge, x + z = 1, with a corner at (0.75, 0.25),
		// and beside it.
		CHECK(CountOverTriangle(MakeSmallBox(FVector(0.625, -0.25, 0.125)), SmallTriangle, Down) == 4);
		CHECK(CountOverTriangle(MakeSmallBox(FVector(0.625 + Hair, -0.25, 0.125)), SmallTriangle, Down) == 3);
		// On the last edge, x = 0, and beside it.
		CHECK(CountOverTriangle(MakeSmallBox(FVector(0.125, -0.25, 0.5)), SmallTriangle, Down) == 4);
		CHECK(CountOverTriangle(MakeSmallBox(FVector(0.125 - Hair, -0.25, 0.5)), SmallTriangle, Down) == 2);
		// At the corner where the last edge meets the first, and beside it.
		CHECK(CountOverTriangle(MakeSmallBox(FVector(0.125, -0.25, 0.125)), SmallTriangle, Down) == 4);
		CHECK(CountOverTriangle(MakeSmallBox(FVector(0.125 - Hair, -0.25, 0.125 - Hair)), SmallTriangle, Down) == 1);
	}

	TEST_CASE("Takes a foot on the line of an edge beyond the triangle to be beside it, by the edges before and after")
	{
		// Seen from above and from below, the corners on the plane at (-0.5, 1.5) and (-0.75, 1.75) are on the line of
		// the second edge, x + z = 1, beyond the triangle's corner at (0, 1): inside the first edge, beside the last,
		// and on the line of the one between, whose turn of zero says nothing. Of the other two, both beside the last
		// edge, the one at (-0.75, 1.5) is inside the second and the one at (-0.5, 1.75) beside it.
		CHECK(CountOverTriangle(MakeSmallBox(FVector(-0.625, 0.25, 1.625)), SmallTriangle, Up) == 0);
		CHECK(CountOverTriangle(MakeSmallBox(FVector(-0.625, -0.25, 1.625)), SmallTriangle, FVector(0.0, -1.0, 0.0)) ==
			0);
	}

	TEST_CASE("Takes a box thinner than twice its margin to have a core of no thickness")
	{
		// A plate a quarter of a metre thick with a margin of a quarter: its core is flat, at the middle.
		const FMeshBoxCorners Box(FVector(0.0, 0.25, 0.0), LevelAxes, FVector(0.5, 0.125, 0.5), 0.25);
		CHECK(Box.GetCoreCorners()[0] == FVector(-0.25, 0.25, -0.25));
		CHECK(Box.GetCoreCorners()[7] == FVector(0.25, 0.25, 0.25));

		std::array<FMeshBoxCorner, FMeshBoxCorners::CornerCount> Corners;
		REQUIRE(Box.FindOverTriangle(LargeTriangle, Up, Reach, Corners) == 8);
		for (const FMeshBoxCorner& Corner : Corners)
		{
			CHECK(Corner.Distance == 0.0);
		}
	}

	TEST_CASE("Bounds a pair by a point whose normal leans more than 45 degrees from the triangle's, either way round")
	{
		const double Distance = -0.25;
		const FVector Leaning44 = MakeLeaningNormal(44.0);
		const FVector Leaning46 = MakeLeaningNormal(46.0);

		CHECK(FMeshBoxCorners::DeepenBound(FMeshBoxCorners::NoBound, Leaning44, Up, Distance) ==
			FMeshBoxCorners::NoBound);
		CHECK(FMeshBoxCorners::DeepenBound(FMeshBoxCorners::NoBound, -Leaning44, Up, Distance) ==
			FMeshBoxCorners::NoBound);
		CHECK(FMeshBoxCorners::DeepenBound(FMeshBoxCorners::NoBound, Leaning44, -Up, Distance) ==
			FMeshBoxCorners::NoBound);
		CHECK(FMeshBoxCorners::DeepenBound(FMeshBoxCorners::NoBound, Leaning46, Up, Distance) == Distance);
		CHECK(FMeshBoxCorners::DeepenBound(FMeshBoxCorners::NoBound, -Leaning46, Up, Distance) == Distance);
		CHECK(FMeshBoxCorners::DeepenBound(FMeshBoxCorners::NoBound, Leaning46, -Up, Distance) == Distance);
	}

	TEST_CASE(
		"Keeps the deepest of a pair's sideways points as its bound, in either order, and no point that does not lean")
	{
		const FVector Sideways(1.0, 0.0, 0.0);
		const double First = FMeshBoxCorners::DeepenBound(FMeshBoxCorners::NoBound, Sideways, Up, -0.25);
		CHECK(FMeshBoxCorners::DeepenBound(First, Sideways, Up, -0.125) == -0.25);
		const double Shallower = FMeshBoxCorners::DeepenBound(FMeshBoxCorners::NoBound, Sideways, Up, -0.125);
		CHECK(FMeshBoxCorners::DeepenBound(Shallower, Sideways, Up, -0.25) == -0.25);
		// A deeper point that pushes out through the plane leaves the bound as it was.
		CHECK(FMeshBoxCorners::DeepenBound(-0.125, Up, Up, -0.5) == -0.125);
	}

	TEST_CASE("Takes every corner to be within no bound, and under a bound those no deeper than it")
	{
		CHECK(FMeshBoxCorners::IsWithinBound(-1000.0, FMeshBoxCorners::NoBound));
		CHECK(FMeshBoxCorners::IsWithinBound(0.0, -0.25));
		CHECK(FMeshBoxCorners::IsWithinBound(-0.25, -0.25));
		CHECK_FALSE(FMeshBoxCorners::IsWithinBound(std::nextafter(-0.25, -1.0), -0.25));
	}

	TEST_CASE("Takes a contact within a millimetre of a corner that pushes within 5 degrees of its way to give it")
	{
		const FVector Corner(0.0, 0.0, 0.0);
		CHECK(FMeshBoxCorners::IsGivenBy(Corner, Up, FVector(0.0005, 0.0, 0.0), MakeLeaningNormal(4.0)));
		CHECK(FMeshBoxCorners::IsGivenBy(Corner, Up, FVector(0.0009, 0.0, 0.0), Up));
		// At the touch distance and at the group's angle, both included.
		CHECK(FMeshBoxCorners::IsGivenBy(Corner, Up, FVector(FMeshContactChoice::TouchDistance, 0.0, 0.0), Up));
		const double GroupCosine = FMeshContactChoice::GroupCosine;
		const FVector AtGroupAngle(std::sqrt(1.0 - GroupCosine * GroupCosine), GroupCosine, 0.0);
		CHECK(FMeshBoxCorners::IsGivenBy(Corner, Up, FVector(0.0005, 0.0, 0.0), AtGroupAngle));

		CHECK_FALSE(FMeshBoxCorners::IsGivenBy(Corner, Up, FVector(0.002, 0.0, 0.0), Up));
		CHECK_FALSE(FMeshBoxCorners::IsGivenBy(Corner, Up, FVector(0.0005, 0.0, 0.0), MakeLeaningNormal(6.0)));
	}
}
