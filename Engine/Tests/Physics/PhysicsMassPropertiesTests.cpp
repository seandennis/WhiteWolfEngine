#include "Physics/PhysicsMassProperties.h"

#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsShapeKind.h"
#include "TestSupport/FatalErrorException.h"
#include "TestSupport/ScopedLogCapture.h"

#include <doctest/doctest.h>

#include <cmath>
#include <initializer_list>
#include <limits>
#include <vector>

namespace
{
	/** How far a number worked out here may be from the one worked out in the head. */
	constexpr double Tolerance = 1e-9;

	/** Checks that a vector is the one expected, within the tolerance. */
	void CheckNearlyEqual(const FVector& Actual, const FVector& Expected)
	{
		CHECK(std::abs(Actual.x - Expected.x) <= Tolerance);
		CHECK(std::abs(Actual.y - Expected.y) <= Tolerance);
		CHECK(std::abs(Actual.z - Expected.z) <= Tolerance);
	}

	/** Returns a ball of a radius, whose middle is at a place of its body. */
	FPhysicsShape MakeBall(float Radius, const FVector3f& Offset = FVector3f(0.0f))
	{
		FPhysicsShape Shape;
		Shape.Kind = EPhysicsShapeKind::Sphere;
		Shape.Radius = Radius;
		Shape.Offset = Offset;
		return Shape;
	}

	/** Returns a box of half extents, whose middle is at a place of its body. */
	FPhysicsShape MakeBox(const FVector3f& HalfExtents, const FVector3f& Offset = FVector3f(0.0f))
	{
		FPhysicsShape Shape;
		Shape.Kind = EPhysicsShapeKind::Box;
		Shape.HalfExtents = HalfExtents;
		Shape.Offset = Offset;
		return Shape;
	}

	/** Returns a capsule along Y of a radius and the height of its straight part, whose middle is at the origin. */
	FPhysicsShape MakeCapsule(float Radius, float Height)
	{
		FPhysicsShape Shape;
		Shape.Kind = EPhysicsShapeKind::Capsule;
		Shape.Radius = Radius;
		Shape.Height = Height;
		return Shape;
	}

	/** Returns the surface of one triangle, whose origin is at a place of its body. */
	FPhysicsShape MakeTriangle(const FVector3f& Offset)
	{
		FPhysicsShape Shape;
		Shape.Kind = EPhysicsShapeKind::Mesh;
		Shape.Offset = Offset;
		Shape.Vertices = {FVector3f(0.0f), FVector3f(1.0f, 0.0f, 0.0f), FVector3f(0.0f, 1.0f, 0.0f)};
		Shape.Indices = {0, 1, 2};
		return Shape;
	}
}

TEST_SUITE("FPhysicsMassProperties")
{
	TEST_CASE("A ball's inertia is two fifths of its mass times its radius squared, about every axis")
	{
		const std::vector<FPhysicsShape> Shapes = {MakeBall(2.0f)};

		const FPhysicsMassProperties Properties = FPhysicsMassProperties::Compute(5.0f, Shapes);

		CHECK(Properties.Mass == 5.0);
		CheckNearlyEqual(Properties.CenterOfMass, FVector(0.0));
		CheckNearlyEqual(Properties.InertiaDiagonal, FVector(8.0));
		CheckNearlyEqual(Properties.InertiaOffDiagonal, FVector(0.0));
	}

	TEST_CASE("A box's inertia about an axis is a twelfth of its mass times the sum of the squares of its other sides")
	{
		// The sides are 1, 2 and 3 metres long.
		const std::vector<FPhysicsShape> Shapes = {MakeBox(FVector3f(0.5f, 1.0f, 1.5f))};

		const FPhysicsMassProperties Properties = FPhysicsMassProperties::Compute(12.0f, Shapes);

		CheckNearlyEqual(Properties.CenterOfMass, FVector(0.0));
		CheckNearlyEqual(Properties.InertiaDiagonal, FVector(4.0 + 9.0, 1.0 + 9.0, 1.0 + 4.0));
		CheckNearlyEqual(Properties.InertiaOffDiagonal, FVector(0.0));
	}

	TEST_CASE("A capsule's inertia is that of its cylinder and of the two half balls at its ends")
	{
		// A cylinder of radius 1 and height 2 holds 2 pi, and the two half balls 4/3 pi: of 5 kilograms, the cylinder
		// has 3 and the half balls 2. About Y, the cylinder gives 3/2 and the ball 2/5 of 2. Across, the cylinder gives
		// 3 (1/4 + 4/12), and each half ball, whose centre of mass is 3/8 from its flat side, carried over to the
		// middle, gives together 2 (2/5 + 4/4 + 3 * 2/8).
		const std::vector<FPhysicsShape> Shapes = {MakeCapsule(1.0f, 2.0f)};

		const FPhysicsMassProperties Properties = FPhysicsMassProperties::Compute(5.0f, Shapes);

		CheckNearlyEqual(Properties.CenterOfMass, FVector(0.0));
		CheckNearlyEqual(Properties.InertiaDiagonal, FVector(1.75 + 4.3, 1.5 + 0.8, 1.75 + 4.3));
		CheckNearlyEqual(Properties.InertiaOffDiagonal, FVector(0.0));
	}

	TEST_CASE("A shape offset along X adds its mass times the offset squared about Y and Z")
	{
		// Two balls of 5 kilograms each, 3 metres to either side, each with 8 about its own middle.
		const std::vector<FPhysicsShape> Shapes = {
			MakeBall(2.0f, FVector3f(3.0f, 0.0f, 0.0f)), MakeBall(2.0f, FVector3f(-3.0f, 0.0f, 0.0f))};

		const FPhysicsMassProperties Properties = FPhysicsMassProperties::Compute(10.0f, Shapes);

		CheckNearlyEqual(Properties.CenterOfMass, FVector(0.0));
		CheckNearlyEqual(Properties.InertiaDiagonal, FVector(16.0, 16.0 + 2.0 * 5.0 * 9.0, 16.0 + 2.0 * 5.0 * 9.0));
		CheckNearlyEqual(Properties.InertiaOffDiagonal, FVector(0.0));
	}

	TEST_CASE("One shape off the origin takes the centre of mass with it, and its inertia about it stays as it was")
	{
		const std::vector<FPhysicsShape> Shapes = {MakeBall(2.0f, FVector3f(3.0f, -1.0f, 2.0f))};

		const FPhysicsMassProperties Properties = FPhysicsMassProperties::Compute(5.0f, Shapes);

		CheckNearlyEqual(Properties.CenterOfMass, FVector(3.0, -1.0, 2.0));
		CheckNearlyEqual(Properties.InertiaDiagonal, FVector(8.0));
		CheckNearlyEqual(Properties.InertiaOffDiagonal, FVector(0.0));
	}

	TEST_CASE("Two shapes share the mass by volume, and the centre of mass lies between them")
	{
		// A cube of 1 cubic metre at the origin and a box of 3 cubic metres 4 metres along X: of 8 kilograms, the cube
		// has 2 and the box 6, so the centre of mass is 3 metres along X, 3 from the cube and 1 from the box.
		const std::vector<FPhysicsShape> Shapes = {
			MakeBox(FVector3f(0.5f)), MakeBox(FVector3f(0.5f, 0.5f, 1.5f), FVector3f(4.0f, 0.0f, 0.0f))};

		const FPhysicsMassProperties Properties = FPhysicsMassProperties::Compute(8.0f, Shapes);

		CheckNearlyEqual(Properties.CenterOfMass, FVector(3.0, 0.0, 0.0));
		const double CubeOwn = 2.0 / 12.0 * 2.0;
		const FVector BoxOwn(6.0 / 12.0 * (1.0 + 9.0), 6.0 / 12.0 * (1.0 + 9.0), 6.0 / 12.0 * (1.0 + 1.0));
		CheckNearlyEqual(Properties.InertiaDiagonal,
			FVector(CubeOwn + BoxOwn.x, CubeOwn + 2.0 * 9.0 + BoxOwn.y + 6.0, CubeOwn + 2.0 * 9.0 + BoxOwn.z + 6.0));
		CheckNearlyEqual(Properties.InertiaOffDiagonal, FVector(0.0));
	}

	TEST_CASE("Mass off two axes at once gives the elements off the diagonal: the products of inertia, sign turned")
	{
		// Two balls of 5 kilograms each, with 2 about their own middles, at (1, 1, 0) and (-1, -1, 0).
		const std::vector<FPhysicsShape> Shapes = {
			MakeBall(1.0f, FVector3f(1.0f, 1.0f, 0.0f)), MakeBall(1.0f, FVector3f(-1.0f, -1.0f, 0.0f))};

		const FPhysicsMassProperties Properties = FPhysicsMassProperties::Compute(10.0f, Shapes);

		CheckNearlyEqual(Properties.CenterOfMass, FVector(0.0));
		CheckNearlyEqual(Properties.InertiaDiagonal, FVector(4.0 + 10.0, 4.0 + 10.0, 4.0 + 20.0));
		CheckNearlyEqual(Properties.InertiaOffDiagonal, FVector(-10.0, 0.0, 0.0));
	}

	TEST_CASE("Triggers and meshes take no share of the mass")
	{
		FPhysicsShape Trigger = MakeBox(FVector3f(4.0f), FVector3f(10.0f, 0.0f, 0.0f));
		Trigger.bIsTrigger = true;
		const std::vector<FPhysicsShape> Shapes = {Trigger, MakeTriangle(FVector3f(0.0f, 7.0f, 0.0f)), MakeBall(2.0f)};

		const FPhysicsMassProperties Properties = FPhysicsMassProperties::Compute(5.0f, Shapes);

		CheckNearlyEqual(Properties.CenterOfMass, FVector(0.0));
		CheckNearlyEqual(Properties.InertiaDiagonal, FVector(8.0));
		CheckNearlyEqual(Properties.InertiaOffDiagonal, FVector(0.0));
	}

	TEST_CASE("Without a shape that has an inside, the mass is at the origin, as a ball of half a metre's radius")
	{
		FPhysicsShape Trigger = MakeBall(3.0f, FVector3f(1.0f, 2.0f, 3.0f));
		Trigger.bIsTrigger = true;
		std::vector<FPhysicsShape> Shapes;
		SUBCASE("No shape")
		{
		}
		SUBCASE("A trigger and a mesh")
		{
			Shapes = {Trigger, MakeTriangle(FVector3f(4.0f, 5.0f, 6.0f))};
		}

		const FPhysicsMassProperties Properties = FPhysicsMassProperties::Compute(2.0f, Shapes);

		CHECK(Properties.Mass == 2.0);
		CheckNearlyEqual(Properties.CenterOfMass, FVector(0.0));
		CheckNearlyEqual(Properties.InertiaDiagonal, FVector(0.4 * 2.0 * 0.25));
		CheckNearlyEqual(Properties.InertiaOffDiagonal, FVector(0.0));
		// A new value is that of a body of one kilogram without such a shape.
		CHECK(FPhysicsMassProperties() == FPhysicsMassProperties::Compute(1.0f, {}));
	}

	TEST_CASE("A mass that is not a finite number above zero is a fatal error")
	{
		const FScopedLogCapture LogCapture;
		const std::vector<FPhysicsShape> Shapes = {MakeBall(1.0f)};

		for (const float Mass :
			{0.0f, -1.0f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()})
		{
			CAPTURE(Mass);
			CHECK_THROWS_AS(FPhysicsMassProperties::Compute(Mass, Shapes), FFatalErrorException);
		}
	}

	TEST_CASE("A shape with a size not finite and above zero, or at a place not finite, is a fatal error")
	{
		const FScopedLogCapture LogCapture;
		const float NotANumber = std::numeric_limits<float>::quiet_NaN();
		const float Infinity = std::numeric_limits<float>::infinity();
		FPhysicsShape Shape;
		SUBCASE("A box flat along an axis")
		{
			Shape = MakeBox(FVector3f(1.0f, 0.0f, 1.0f));
		}
		SUBCASE("A box of infinite size")
		{
			Shape = MakeBox(FVector3f(1.0f, 1.0f, Infinity));
		}
		SUBCASE("A ball of a radius below zero")
		{
			Shape = MakeBall(-1.0f);
		}
		SUBCASE("A ball of a radius that is not a number")
		{
			Shape = MakeBall(NotANumber);
		}
		SUBCASE("A capsule without height")
		{
			Shape = MakeCapsule(1.0f, 0.0f);
		}
		SUBCASE("A ball that is not at a finite place")
		{
			Shape = MakeBall(1.0f, FVector3f(0.0f, Infinity, 0.0f));
		}

		const std::vector<FPhysicsShape> Shapes = {Shape};
		CHECK_THROWS_AS(FPhysicsMassProperties::Compute(1.0f, Shapes), FFatalErrorException);
	}
}
