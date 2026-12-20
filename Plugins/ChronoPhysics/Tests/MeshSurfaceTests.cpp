#include "MeshSurface.h"

#include "Math/Vector.h"
#include "MeshSide.h"
#include "TestChronoPhysics.h"
#include "TestSupport/FatalErrorException.h"
#include "TestSupport/ScopedLogCapture.h"

#include <doctest/doctest.h>
#include <glm/geometric.hpp>
#include <glm/trigonometric.hpp>

#include <cmath>
#include <cstddef>
#include <optional>
#include <vector>

namespace
{
	/** The corners of a square of a metre in the XZ plane, facing up, as two triangles share them. */
	const std::vector<FVector> SquareCorners = {
		FVector(0.0, 0.0, 0.0), FVector(0.0, 0.0, 1.0), FVector(1.0, 0.0, 1.0), FVector(1.0, 0.0, 0.0)};

	/**
	 * The two triangles of the square, which meet along its diagonal from (0, 0, 0) to (1, 0, 1): the edge 2 of the
	 * triangle 0 and the edge 0 of the triangle 1.
	 */
	const std::vector<uint32> SquareIndices = {0, 1, 2, 0, 2, 3};

	/** The middle of a shape half a metre above the square, and half a metre below it. */
	const FVector Above(0.5, 0.5, 0.5);
	const FVector Below(0.5, -0.5, 0.5);

	/** The triangle 0 of the square and the triangle 1 with its far corner lifted by Height, both facing up. */
	FMeshSurface MakeFold(double Height)
	{
		std::vector<FVector> Corners = SquareCorners;
		Corners[3].y = Height;
		return FMeshSurface(Corners, SquareIndices);
	}

	/** A normal of unit length. */
	FVector MakeNormal(double X, double Y, double Z)
	{
		return glm::normalize(FVector(X, Y, Z));
	}

	/** The corners of a grid of 2 by 2 squares of a metre in the XZ plane, the corner 4 in its middle at Height. */
	std::vector<FVector> MakeGridCorners(double Height)
	{
		std::vector<FVector> Corners;
		for (int32 Row = 0; Row < 3; ++Row)
		{
			for (int32 Column = 0; Column < 3; ++Column)
			{
				Corners.emplace_back(static_cast<double>(Column), 0.0, static_cast<double>(Row));
			}
		}
		Corners[4].y = Height;
		return Corners;
	}

	/** The triangles of the grid, two in each square, facing up. */
	const std::vector<uint32> GridIndices = {0, 3, 4, 0, 4, 1, 1, 4, 5, 1, 5, 2, 3, 6, 7, 3, 7, 4, 4, 7, 8, 4, 8, 5};

	/** Checks that every triangle of the grid that has its middle corner has it inner, or outer, for each side. */
	void CheckMiddleCorner(const FMeshSurface& Surface, bool bIsInnerForFront, bool bIsInnerForBack)
	{
		int32 Found = 0;
		for (std::size_t Index = 0; Index < GridIndices.size(); ++Index)
		{
			if (GridIndices[Index] == 4)
			{
				const int32 Triangle = static_cast<int32>(Index / 3);
				const int32 Corner = static_cast<int32>(Index % 3);
				CAPTURE(Triangle);
				CHECK(Surface.IsInnerCorner(Triangle, Corner, EMeshSide::Front) == bIsInnerForFront);
				CHECK(Surface.IsInnerCorner(Triangle, Corner, EMeshSide::Back) == bIsInnerForBack);
				++Found;
			}
		}
		CHECK(Found == 6);
	}
}

TEST_SUITE("FMeshSurface")
{
	TEST_CASE("Finds a triangle by the numbers of its corners, in their order")
	{
		const FMeshSurface Surface(SquareCorners, SquareIndices);

		CHECK(Surface.GetTriangleCount() == 2);
		CHECK(Surface.FindTriangle(0, 1, 2) == std::optional<int32>(0));
		CHECK(Surface.FindTriangle(0, 2, 3) == std::optional<int32>(1));
		CHECK_FALSE(Surface.FindTriangle(1, 2, 0).has_value());
		CHECK_FALSE(Surface.FindTriangle(0, 1, 3).has_value());
		CheckNear(Surface.GetNormal(0), FVector(0.0, 1.0, 0.0), 1.0e-12);
		CheckNear(Surface.GetNormal(1), FVector(0.0, 1.0, 0.0), 1.0e-12);
	}

	TEST_CASE("Takes an edge that two triangles share flat for inner on both sides, and an edge of one alone for outer")
	{
		const FMeshSurface Surface(SquareCorners, SquareIndices);

		for (const EMeshSide Side : {EMeshSide::Front, EMeshSide::Back})
		{
			CAPTURE(static_cast<int32>(Side));
			CHECK(Surface.IsInnerEdge(0, 2, Side));
			CHECK(Surface.IsInnerEdge(1, 0, Side));
			CHECK_FALSE(Surface.IsInnerEdge(0, 0, Side));
			CHECK_FALSE(Surface.IsInnerEdge(0, 1, Side));
			CHECK_FALSE(Surface.IsInnerEdge(1, 1, Side));
			CHECK_FALSE(Surface.IsInnerEdge(1, 2, Side));
			// Every corner of the square is on its border.
			for (int32 Corner = 0; Corner < 3; ++Corner)
			{
				CHECK_FALSE(Surface.IsInnerCorner(0, Corner, Side));
				CHECK_FALSE(Surface.IsInnerCorner(1, Corner, Side));
			}
		}
	}

	TEST_CASE("Takes corners at one place for one corner, whatever their numbers, as a model splits them")
	{
		const std::vector<FVector> Split = {
			SquareCorners[0], SquareCorners[1], SquareCorners[2], SquareCorners[0], SquareCorners[2], SquareCorners[3]};
		const FMeshSurface Surface(Split, {0, 1, 2, 3, 4, 5});

		CHECK(Surface.FindTriangle(3, 4, 5) == std::optional<int32>(1));
		CHECK(Surface.IsInnerEdge(0, 2, EMeshSide::Front));
		CHECK(Surface.IsInnerEdge(0, 2, EMeshSide::Back));
		CHECK(Surface.IsInnerEdge(1, 0, EMeshSide::Front));
		CHECK(Surface.IsInnerEdge(1, 0, EMeshSide::Back));
	}

	TEST_CASE("Takes a hollow edge for inner on its hollow side only, and a ridge for inner on its other side only")
	{
		const FMeshSurface Hollow = MakeFold(1.0);
		CHECK(Hollow.IsInnerEdge(0, 2, EMeshSide::Front));
		CHECK_FALSE(Hollow.IsInnerEdge(0, 2, EMeshSide::Back));
		CHECK(Hollow.IsInnerEdge(1, 0, EMeshSide::Front));
		CHECK_FALSE(Hollow.IsInnerEdge(1, 0, EMeshSide::Back));

		const FMeshSurface Ridge = MakeFold(-1.0);
		CHECK_FALSE(Ridge.IsInnerEdge(0, 2, EMeshSide::Front));
		CHECK(Ridge.IsInnerEdge(0, 2, EMeshSide::Back));
		CHECK_FALSE(Ridge.IsInnerEdge(1, 0, EMeshSide::Front));
		CHECK(Ridge.IsInnerEdge(1, 0, EMeshSide::Back));
	}

	TEST_CASE("Takes a surface that bends at an edge by less than FlatAngle for flat")
	{
		// The far corner of the triangle 1 is half the diagonal of the square from the edge, 1 / sqrt(2) metres.
		const double Reach = std::sqrt(0.5);
		const FMeshSurface Slight = MakeFold(-Reach * std::tan(0.9 * FMeshSurface::FlatAngle));
		CHECK(Slight.IsInnerEdge(0, 2, EMeshSide::Front));
		CHECK(Slight.IsInnerEdge(0, 2, EMeshSide::Back));

		const FMeshSurface Bent = MakeFold(-Reach * std::tan(1.1 * FMeshSurface::FlatAngle));
		CHECK_FALSE(Bent.IsInnerEdge(0, 2, EMeshSide::Front));
		CHECK(Bent.IsInnerEdge(0, 2, EMeshSide::Back));
	}

	TEST_CASE(
		"Takes an edge that more than two triangles share, and every edge of a triangle without an area, for outer")
	{
		std::vector<FVector> Corners = SquareCorners;
		// Above the middle of the diagonal, so that a third triangle stands on it.
		Corners.emplace_back(0.5, 1.0, 0.5);
		// In one line with the corners 0 and 1, so that a triangle of them has no area.
		Corners.emplace_back(0.0, 0.0, 2.0);
		const FMeshSurface Surface(Corners, {0, 1, 2, 0, 2, 3, 2, 0, 4, 1, 0, 5});

		for (const EMeshSide Side : {EMeshSide::Front, EMeshSide::Back})
		{
			CAPTURE(static_cast<int32>(Side));
			CHECK_FALSE(Surface.IsInnerEdge(0, 2, Side));
			CHECK_FALSE(Surface.IsInnerEdge(1, 0, Side));
			CHECK_FALSE(Surface.IsInnerEdge(0, 0, Side));
			CHECK_FALSE(Surface.IsInnerEdge(3, 0, Side));
		}
		CHECK(Surface.GetNormal(3) == FVector(0.0));
	}

	TEST_CASE("Leaves a triangle without an area out of the edges and corners of the triangles that it lies on")
	{
		// The grid with a ninth triangle of the three corners in one line across its middle, along two inner edges.
		std::vector<uint32> Indices = GridIndices;
		Indices.insert(Indices.end(), {3, 4, 5});
		const FMeshSurface Surface(MakeGridCorners(0.0), Indices);

		CHECK(Surface.GetNormal(8) == FVector(0.0));
		CheckMiddleCorner(Surface, true, true);
		for (const EMeshSide Side : {EMeshSide::Front, EMeshSide::Back})
		{
			CAPTURE(static_cast<int32>(Side));
			// The edge from the corner 3 to the corner 4, of the triangles 0 and 5, and from 4 to 5, of 2 and 7.
			CHECK(Surface.IsInnerEdge(0, 1, Side));
			CHECK(Surface.IsInnerEdge(5, 2, Side));
			CHECK(Surface.IsInnerEdge(2, 1, Side));
			CHECK(Surface.IsInnerEdge(7, 2, Side));
			for (int32 Edge = 0; Edge < 3; ++Edge)
			{
				CHECK_FALSE(Surface.IsInnerEdge(8, Edge, Side));
				CHECK_FALSE(Surface.IsInnerCorner(8, Edge, Side));
			}
		}
	}

	TEST_CASE("Takes a corner inside a flat surface for inner on both sides, a peak on its underside and a pit on top")
	{
		CheckMiddleCorner(FMeshSurface(MakeGridCorners(0.0), GridIndices), true, true);
		CheckMiddleCorner(FMeshSurface(MakeGridCorners(0.2), GridIndices), false, true);
		CheckMiddleCorner(FMeshSurface(MakeGridCorners(-0.2), GridIndices), true, false);

		// A corner on the border of the grid is outer, as the corner 0 of the triangle 0, at a border edge of its
		// triangle, and the corner 0 of the triangle 2, whose two edges there are inner and whose fan of triangles
		// ends at the border on both sides.
		const FMeshSurface Flat(MakeGridCorners(0.0), GridIndices);
		CHECK_FALSE(Flat.IsInnerCorner(0, 0, EMeshSide::Front));
		CHECK_FALSE(Flat.IsInnerCorner(0, 0, EMeshSide::Back));
		CHECK(Flat.IsInnerEdge(2, 0, EMeshSide::Front));
		CHECK(Flat.IsInnerEdge(2, 2, EMeshSide::Front));
		CHECK_FALSE(Flat.IsInnerCorner(2, 0, EMeshSide::Front));
		CHECK_FALSE(Flat.IsInnerCorner(2, 0, EMeshSide::Back));
	}

	TEST_CASE("Gives a contact at an inner edge the triangle's normal on the side that the middle of the shape is on")
	{
		const FMeshSurface Surface(SquareCorners, SquareIndices);
		// Half a centimetre beside the diagonal, inside the triangle 0.
		const FVector AtEdge(0.5, 0.0, 0.507);
		const FVector Up(0.0, 1.0, 0.0);

		CheckNear(Surface.MendNormal(0, AtEdge, MakeNormal(0.6, 0.8, -0.6), Above), Up, 1.0e-12);
		CheckNear(Surface.MendNormal(0, AtEdge, MakeNormal(0.9, 0.2, -0.9), Above), Up, 1.0e-12);
		CheckNear(Surface.MendNormal(0, AtEdge, MakeNormal(0.6, -0.8, -0.6), Below), -Up, 1.0e-12);
		// A normal that points to the other side is of the side of the middle all the same, as Bullet gives a contact
		// of a box that has sunk into the surface beside the edge the normal of the box's face, which lies in the
		// triangle's plane and leans down a little or not at all, as rounding has it.
		CheckNear(Surface.MendNormal(0, AtEdge, MakeNormal(-1.0, -0.0044, 0.0), Above), Up, 1.0e-12);
		CheckNear(Surface.MendNormal(0, AtEdge, MakeNormal(-1.0, 0.0, 0.0), Above), Up, 1.0e-12);
		CheckNear(Surface.MendNormal(0, AtEdge, MakeNormal(0.6, -0.8, -0.6), Above), Up, 1.0e-12);
		CheckNear(Surface.MendNormal(0, AtEdge, MakeNormal(0.7, 0.001, -0.7), Below), -Up, 1.0e-12);
		// A middle on the plane is in front.
		CheckNear(Surface.MendNormal(0, AtEdge, MakeNormal(0.6, -0.8, -0.6), FVector(0.3, 0.0, 0.3)), Up, 1.0e-12);
	}

	TEST_CASE("Gives a contact inside a triangle the triangle's normal on the side that the middle of the shape is on")
	{
		const FMeshSurface Surface(SquareCorners, SquareIndices);
		const FVector Up(0.0, 1.0, 0.0);

		// Two centimetres beside the diagonal, further than FeatureDistance, and well inside.
		for (const FVector& Inside : {FVector(0.5, 0.0, 0.53), FVector(0.2, 0.0, 0.6)})
		{
			CAPTURE(Inside);
			CheckNear(Surface.MendNormal(0, Inside, MakeNormal(0.6, 0.8, -0.6), Above), Up, 1.0e-12);
			// Bullet gives a box that has sunk into the surface where the triangle reaches a little way under its face
			// the normal of that face, which lies in the triangle's plane.
			CheckNear(Surface.MendNormal(0, Inside, MakeNormal(-1.0, 0.0, 0.0), Above), Up, 1.0e-12);
			CheckNear(Surface.MendNormal(0, Inside, MakeNormal(0.0, 0.001, 1.0), Below), -Up, 1.0e-12);
		}
	}

	TEST_CASE("Keeps the normal of a contact at an outer edge or corner")
	{
		const FMeshSurface Surface(SquareCorners, SquareIndices);
		const FVector Leaning = MakeNormal(0.6, 0.8, -0.6);

		// At the border of the square, along X = 0.
		const FVector Outward = MakeNormal(-0.6, 0.8, 0.0);
		CHECK(Surface.MendNormal(0, FVector(0.003, 0.0, 0.5), Outward, Above) == Outward);
		// At the corner (0, 0, 1), on the border too.
		CHECK(Surface.MendNormal(0, FVector(0.002, 0.0, 0.997), Leaning, Above) == Leaning);
	}

	TEST_CASE("Gives a contact at a hollow edge the triangle's normal where the middle is in front of both triangles")
	{
		// The triangle 1 goes up from the diagonal by 45 degrees, seen from the front of the triangle 0.
		const FMeshSurface Hollow = MakeFold(std::sqrt(0.5));
		const FVector AtEdge(0.5, 0.0, 0.507);
		const FVector Up(0.0, 1.0, 0.0);
		const FVector Leaning = MakeNormal(0.6, 0.8, -0.6);
		const FVector Downward = MakeNormal(0.6, -0.8, -0.6);

		// In front of both, in the hollow, whatever way Bullet's normal points.
		CheckNear(Hollow.MendNormal(0, AtEdge, Leaning, FVector(0.4, 0.2, 0.6)), Up, 1.0e-12);
		CheckNear(Hollow.MendNormal(0, AtEdge, Downward, FVector(0.4, 0.2, 0.6)), Up, 1.0e-12);
		// Above the triangle 0 but behind the triangle 1, which is under the surface: of the back, where the edge is a
		// ridge, so a normal turned past the triangle 1's back is that.
		const FVector BehindOther(0.9, 0.2, 0.1);
		CheckNear(Hollow.MendNormal(0, AtEdge, Leaning, BehindOther), FVector(0.5, -std::sqrt(0.5), -0.5), 1.0e-12);
		// Below the triangle 0: of the back too, where a normal between the two triangles' is kept.
		const FVector Between = MakeNormal(0.1, -0.9, -0.1);
		CHECK(Hollow.MendNormal(0, AtEdge, Between, FVector(0.4, -0.2, 0.6)) == Between);
	}

	TEST_CASE("Keeps the normal of a contact beside an edge that is outer for one side, as of a box at a step")
	{
		// Seen from the front, the triangle 1 goes straight down from the diagonal: the edge is outer for the front, as
		// the edge of the top of a step is, and inner for the back. A box beside the step touches the edge from the
		// side, with a normal in the triangle's plane, a little toward either side as rounding has it, and its middle
		// below the top and in front of the step's face.
		const FMeshSurface Step = MakeFold(-1.0e3);
		const FVector AtEdge(0.5, 0.0, 0.507);
		const FVector Beside(0.9, -0.3, 0.1);

		const FVector TowardBack = MakeNormal(0.7, -0.001, -0.7);
		CHECK(Step.MendNormal(0, AtEdge, TowardBack, Beside) == TowardBack);
		const FVector TowardFront = MakeNormal(0.7, 0.001, -0.7);
		CHECK(Step.MendNormal(0, AtEdge, TowardFront, Beside) == TowardFront);
		// A middle that is behind both planes, under the step's top and behind its face, is of the back, where the edge
		// is inner.
		const FVector Down(0.0, -1.0, 0.0);
		CheckNear(Step.MendNormal(0, AtEdge, MakeNormal(0.6, -0.8, -0.6), FVector(0.3, -0.3, 0.7)), Down, 1.0e-12);
	}

	TEST_CASE(
		"Keeps the normal of a contact beside a corner of a step's edge where the middle is in front of the riser")
	{
		// The top of a step at y = 0 for x up to 1, two cells along Z, and the riser down from x = 1 facing +X. The
		// corner (1, 0, 1) is inside the surface: every edge that meets there is shared by two triangles.
		const std::vector<FVector> Corners = {FVector(0.0, 0.0, 0.0),
			FVector(0.0, 0.0, 1.0),
			FVector(0.0, 0.0, 2.0),
			FVector(1.0, 0.0, 0.0),
			FVector(1.0, 0.0, 1.0),
			FVector(1.0, 0.0, 2.0),
			FVector(1.0, -1.0, 0.0),
			FVector(1.0, -1.0, 1.0),
			FVector(1.0, -1.0, 2.0)};
		const std::vector<uint32> Indices = {0, 1, 3, 3, 1, 4, 1, 2, 4, 4, 2, 5, 3, 4, 6, 4, 7, 6, 4, 5, 7, 5, 8, 7};
		const FMeshSurface Step(Corners, Indices);
		// The corner 2 of the triangle 1, a top triangle, is that corner: outer for the top's front, as the step's edge
		// is, and inner for its back.
		REQUIRE_FALSE(Step.IsInnerCorner(1, 2, EMeshSide::Front));
		REQUIRE(Step.IsInnerCorner(1, 2, EMeshSide::Back));
		const FVector AtCorner(0.995, 0.0, 0.993);

		// A box beside the riser, below the top, touches the corner from the side, with a normal that leans down a
		// little: its middle is in front of the riser, so in front of the surface, where the corner is outer.
		const FVector Beside(1.5, -0.3, 1.0);
		const FVector Leaning = MakeNormal(1.0, -0.05, 0.0);
		CHECK(Step.FindSide(1, AtCorner, Beside) == EMeshSide::Front);
		CHECK(Step.MendNormal(1, AtCorner, Leaning, Beside) == Leaning);
		// Behind the riser and under the top, inside the step, it is of the back, where the corner is inner.
		const FVector Inside(0.7, -0.3, 1.0);
		CHECK(Step.FindSide(1, AtCorner, Inside) == EMeshSide::Back);
		CheckNear(Step.MendNormal(1, AtCorner, Leaning, Inside), FVector(0.0, -1.0, 0.0), 1.0e-12);
		// Above the top, in front of it.
		CHECK(Step.FindSide(1, AtCorner, FVector(0.7, 0.3, 1.0)) == EMeshSide::Front);
	}

	TEST_CASE("Takes the side at a corner of a hollow to be the front only in front of both planes")
	{
		// The triangle 1 goes up from the diagonal by 45 degrees: near the corner (1, 0, 1) of the triangle 0, at the
		// diagonal and at the border, a middle above the triangle 0 but behind the triangle 1 is under the surface.
		const FMeshSurface Hollow = MakeFold(std::sqrt(0.5));
		const FVector AtCorner(0.993, 0.0, 0.997);
		CHECK(Hollow.FindSide(0, AtCorner, FVector(0.4, 0.2, 0.6)) == EMeshSide::Front);
		CHECK(Hollow.FindSide(0, AtCorner, FVector(0.9, 0.2, 0.1)) == EMeshSide::Back);
	}

	TEST_CASE("Takes the side at a corner where a ridge meets a hollow to be the front only in front of the hollow")
	{
		// The triangle 0 lies flat and faces up, its corner 2 at (1, 0, 1). Beyond its edge 1, along z = 1, the
		// triangle 1 rises by 45 degrees, a hollow, and beyond its edge 2, the diagonal, the triangle 2 goes down, a
		// ridge, so that the two meet at that corner, as where the floor of a valley meets a rim.
		const std::vector<FVector> Corners = {FVector(0.0, 0.0, 0.0),
			FVector(0.0, 0.0, 1.0),
			FVector(1.0, 0.0, 1.0),
			FVector(0.5, 1.0, 2.0),
			FVector(1.0, -1.0, 0.0)};
		const FMeshSurface Surface(Corners, {0, 1, 2, 2, 1, 3, 0, 2, 4});
		REQUIRE(Surface.IsInnerEdge(0, 1, EMeshSide::Front));
		REQUIRE_FALSE(Surface.IsInnerEdge(0, 1, EMeshSide::Back));
		REQUIRE_FALSE(Surface.IsInnerEdge(0, 2, EMeshSide::Front));
		REQUIRE(Surface.IsInnerEdge(0, 2, EMeshSide::Back));
		const FVector AtCorner(0.995, 0.0, 0.997);
		// In front of the triangle's own plane, or of the ridge's other plane, and in front of the hollow's.
		CHECK(Surface.FindSide(0, AtCorner, FVector(0.6, 0.3, 0.8)) == EMeshSide::Front);
		CHECK(Surface.FindSide(0, AtCorner, FVector(1.3, -0.1, 0.5)) == EMeshSide::Front);
		// Behind the hollow's other plane, whatever the other two say: above the triangle's plane, and below it in
		// front of the ridge's.
		CHECK(Surface.FindSide(0, AtCorner, FVector(0.9, 0.3, 1.6)) == EMeshSide::Back);
		CHECK(Surface.FindSide(0, AtCorner, FVector(1.6, -0.1, 1.3)) == EMeshSide::Back);
		// Behind the triangle's own plane and the ridge's, in front of the hollow's.
		CHECK(Surface.FindSide(0, AtCorner, FVector(0.5, -0.3, 0.5)) == EMeshSide::Back);
	}

	TEST_CASE("Holds the normal of a contact at a ridge between the normals of its two triangles")
	{
		// The triangle 1 goes down from the diagonal by 10 degrees, seen from the front of the triangle 0.
		const double Bend = glm::radians(10.0);
		const FMeshSurface Ridge = MakeFold(-std::sqrt(0.5) * std::tan(Bend));
		// Square to the diagonal, away from the triangle 0 and toward the triangle 1.
		const FVector Outward = MakeNormal(1.0, 0.0, -1.0);
		const FVector Up(0.0, 1.0, 0.0);
		const FVector OtherNormal = Up * std::cos(Bend) + Outward * std::sin(Bend);
		CheckNear(Ridge.GetNormal(1), OtherNormal, 1.0e-12);
		const auto TurnedOutward = [&](double Degrees)
		{
			return Up * std::cos(glm::radians(Degrees)) + Outward * std::sin(glm::radians(Degrees));
		};
		const FVector AtEdge(0.5, 0.0, 0.507);

		// Leaning back over the edge, as Bullet's normal may, it is the triangle's own.
		CheckNear(Ridge.MendNormal(0, AtEdge, TurnedOutward(-20.0), Above), Up, 1.0e-12);
		// Between the two, it is kept.
		const FVector Between = TurnedOutward(5.0);
		CHECK(Ridge.MendNormal(0, AtEdge, Between, Above) == Between);
		// Turned further than the bend, it is the other triangle's.
		CheckNear(Ridge.MendNormal(0, AtEdge, TurnedOutward(30.0), Above), OtherNormal, 1.0e-12);
		// From the triangle 1, whose edge it is too, a normal turned past the triangle 0's is the triangle 0's.
		CheckNear(Ridge.MendNormal(1, FVector(0.505, 0.0, 0.495), TurnedOutward(-5.0), Above), Up, 1.0e-12);
		CheckNear(Ridge.MendNormal(1, FVector(0.505, 0.0, 0.495), TurnedOutward(40.0), Above), OtherNormal, 1.0e-12);
		// A middle in front of the triangle 1 only, beyond the ridge and a little below the plane of the triangle 0, is
		// in front of the surface: of a ridge, in front of either plane is in front.
		const FVector BeyondRidge(0.8, -0.02, 0.2);
		CheckNear(Ridge.MendNormal(0, AtEdge, TurnedOutward(-20.0), BeyondRidge), Up, 1.0e-12);
		// Behind both, it is the back's normal, as the edge is hollow there, whatever way Bullet's normal points.
		CheckNear(Ridge.MendNormal(0, AtEdge, TurnedOutward(-20.0), FVector(0.5, -0.5, 0.5)), -Up, 1.0e-12);

		// A bend of less than FlatAngle is flat, where a contact is given the triangle's normal.
		const FMeshSurface Slight = MakeFold(-std::sqrt(0.5) * std::tan(0.9 * FMeshSurface::FlatAngle));
		CheckNear(Slight.MendNormal(0, AtEdge, TurnedOutward(5.0), Above), Up, 1.0e-12);
	}

	TEST_CASE("Gives a contact at an inner corner the triangle's normal on the side of the middle")
	{
		const FMeshSurface Flat(MakeGridCorners(0.0), GridIndices);
		const FVector Leaning = MakeNormal(0.6, 0.8, -0.3);
		const FVector Up(0.0, 1.0, 0.0);

		// Near the middle corner of the grid, which is the corner 2 of the triangle 0, at both its edges there.
		CheckNear(Flat.MendNormal(0, FVector(0.995, 0.0, 0.998), Leaning, FVector(1.0, 0.5, 1.0)), Up, 1.0e-12);
		CheckNear(Flat.MendNormal(0, FVector(0.995, 0.0, 0.998), Leaning, FVector(1.0, -0.5, 1.0)), -Up, 1.0e-12);
		// Near the corner 0 of the triangle 0, on the border of the grid.
		CHECK(Flat.MendNormal(0, FVector(0.002, 0.0, 0.004), Leaning, FVector(0.0, 0.5, 0.0)) == Leaning);
	}

	TEST_CASE("Takes a triangle without an area to have no normal, and keeps the normal of its contacts")
	{
		const FMeshSurface Surface(
			{FVector(0.0, 0.0, 0.0), FVector(0.0, 0.0, 1.0), FVector(0.0, 0.0, 2.0)}, std::vector<uint32>{0, 1, 2});
		const FVector Leaning = MakeNormal(0.6, 0.8, 0.0);

		CHECK(Surface.GetNormal(0) == FVector(0.0));
		CHECK_FALSE(Surface.IsInnerEdge(0, 0, EMeshSide::Front));
		CHECK_FALSE(Surface.IsInnerCorner(0, 0, EMeshSide::Back));
		CHECK(Surface.MendNormal(0, FVector(0.0, 0.0, 0.5), Leaning, FVector(0.5, 0.0, 0.5)) == Leaning);
	}

	TEST_CASE("Is a fatal error for indices that are not whole triangles or name a corner that there is not")
	{
		const FScopedLogCapture LogCapture;

		CHECK_THROWS_AS(FMeshSurface(SquareCorners, {0, 1, 2, 0}), FFatalErrorException);
		CHECK_THROWS_AS(FMeshSurface(SquareCorners, {0, 1, 4}), FFatalErrorException);
	}

	TEST_CASE("Is a fatal error for a triangle, an edge or a corner that there is not")
	{
		const FScopedLogCapture LogCapture;
		const FMeshSurface Surface(SquareCorners, SquareIndices);

		CHECK_THROWS_AS(Surface.GetNormal(2), FFatalErrorException);
		CHECK_THROWS_AS(Surface.GetNormal(-1), FFatalErrorException);
		CHECK_THROWS_AS(Surface.MendNormal(2, FVector(0.0), FVector(0.0, 1.0, 0.0), Above), FFatalErrorException);
		CHECK_THROWS_AS(Surface.IsInnerEdge(0, 3, EMeshSide::Front), FFatalErrorException);
		CHECK_THROWS_AS(Surface.IsInnerCorner(0, -1, EMeshSide::Front), FFatalErrorException);
	}
}
