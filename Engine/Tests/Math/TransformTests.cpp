#include "Math/Transform.h"

#include "TestSupport/ScopedLogCapture.h"

#include <doctest/doctest.h>
#include <glm/geometric.hpp>

#include <cmath>
#include <initializer_list>

namespace
{
	/** Returns a rotation of AngleInDegrees around Axis, which need not be normalized. */
	FQuat MakeRotation(float AngleInDegrees, const FVector3f& Axis)
	{
		return glm::angleAxis(glm::radians(AngleInDegrees), glm::normalize(Axis));
	}

	void CheckNearlyEqual(const FVector& Actual, const FVector& Expected, double Tolerance)
	{
		CHECK(std::abs(Actual.x - Expected.x) <= Tolerance);
		CHECK(std::abs(Actual.y - Expected.y) <= Tolerance);
		CHECK(std::abs(Actual.z - Expected.z) <= Tolerance);
	}

	void CheckNearlyEqual(const FVector3f& Actual, const FVector3f& Expected, float Tolerance)
	{
		CHECK(std::abs(Actual.x - Expected.x) <= Tolerance);
		CHECK(std::abs(Actual.y - Expected.y) <= Tolerance);
		CHECK(std::abs(Actual.z - Expected.z) <= Tolerance);
	}

	/** Checks that two unit quaternions describe the same rotation; Q and -Q are the same rotation. */
	void CheckSameRotation(const FQuat& Actual, const FQuat& Expected, float Tolerance)
	{
		CHECK(std::abs(glm::dot(Actual, Expected)) >= 1.0f - Tolerance);
	}

	/** An arbitrary transform with translation, rotation and uniform scale. */
	FTransform MakeUniformTransform()
	{
		FTransform Transform;
		Transform.Location = FVector(10.0, -20.0, 30.0);
		Transform.Rotation = MakeRotation(35.0f, FVector3f(1.0f, 2.0f, 3.0f));
		Transform.Scale = FVector3f(2.0f);
		return Transform;
	}

	/** An arbitrary transform with translation, rotation and non-uniform scale. */
	FTransform MakeNonUniformTransform()
	{
		FTransform Transform;
		Transform.Location = FVector(-4.0, 5.0, 6.0);
		Transform.Rotation = MakeRotation(-110.0f, FVector3f(0.0f, 1.0f, 1.0f));
		Transform.Scale = FVector3f(0.5f, 2.0f, 3.0f);
		return Transform;
	}

	// Rotations are single precision, so positions that pass through one carry a relative error near 1e-7.
	constexpr double RotatedPositionTolerance = 1.0e-4;
	constexpr float RotationTolerance = 1.0e-6f;
	constexpr float ScaleTolerance = 1.0e-6f;
}

TEST_SUITE("FTransform")
{
	TEST_CASE("A default-constructed transform is the identity")
	{
		const FTransform Transform;

		CHECK(Transform.Location == FVector(0.0, 0.0, 0.0));
		CHECK(Transform.Rotation == FQuat(1.0f, 0.0f, 0.0f, 0.0f));
		CHECK(Transform.Scale == FVector3f(1.0f, 1.0f, 1.0f));

		const FVector Position(1.5, -2.5, 3.5);
		CHECK(Transform.TransformPosition(Position) == Position);
		CHECK(Transform.InverseTransformPosition(Position) == Position);
	}

	TEST_CASE("TransformPosition translates")
	{
		FTransform Transform;
		Transform.Location = FVector(10.0, 20.0, 30.0);

		CHECK(Transform.TransformPosition(FVector(1.0, 2.0, 3.0)) == FVector(11.0, 22.0, 33.0));
	}

	TEST_CASE("TransformPosition scales each axis")
	{
		FTransform Transform;
		Transform.Scale = FVector3f(2.0f, 3.0f, 4.0f);

		CHECK(Transform.TransformPosition(FVector(1.0, 1.0, 1.0)) == FVector(2.0, 3.0, 4.0));
	}

	TEST_CASE("TransformPosition rotates counter-clockwise about the axis for a positive angle")
	{
		FTransform Transform;
		Transform.Rotation = MakeRotation(90.0f, FVector3f(0.0f, 0.0f, 1.0f));

		CheckNearlyEqual(
			Transform.TransformPosition(FVector(1.0, 0.0, 0.0)), FVector(0.0, 1.0, 0.0), RotatedPositionTolerance);
	}

	TEST_CASE("TransformPosition scales, then rotates, then translates")
	{
		FTransform Transform;
		Transform.Location = FVector(10.0, 0.0, 0.0);
		Transform.Rotation = MakeRotation(90.0f, FVector3f(0.0f, 0.0f, 1.0f));
		Transform.Scale = FVector3f(2.0f, 1.0f, 1.0f);

		// (1, 0, 0) is scaled to (2, 0, 0), rotated to (0, 2, 0) and translated to (10, 2, 0).
		CheckNearlyEqual(
			Transform.TransformPosition(FVector(1.0, 0.0, 0.0)), FVector(10.0, 2.0, 0.0), RotatedPositionTolerance);
	}

	TEST_CASE("InverseTransformPosition undoes TransformPosition")
	{
		const FVector Positions[] = {
			FVector(0.0, 0.0, 0.0),
			FVector(1.0, 2.0, 3.0),
			FVector(-7.5, 0.25, 100.0),
		};

		for (const FTransform& Transform : {MakeUniformTransform(), MakeNonUniformTransform()})
		{
			for (const FVector& Position : Positions)
			{
				const FVector RoundTripped = Transform.InverseTransformPosition(Transform.TransformPosition(Position));

				CheckNearlyEqual(RoundTripped, Position, RotatedPositionTolerance);
			}
		}
	}

	TEST_CASE("InverseTransformPosition yields zero along an axis whose scale is zero")
	{
		FTransform Transform;
		Transform.Location = FVector(1.0, 2.0, 3.0);
		Transform.Scale = FVector3f(0.0f, 2.0f, 4.0f);

		const FVector Local = Transform.InverseTransformPosition(FVector(5.0, 6.0, 7.0));

		CHECK(Local == FVector(0.0, 2.0, 1.0));
	}

	TEST_CASE("Combine applies the child and then the parent")
	{
		const FTransform Parent = MakeUniformTransform();
		const FTransform Child = MakeNonUniformTransform();
		const FTransform Combined = FTransform::Combine(Parent, Child);

		const FVector Positions[] = {
			FVector(0.0, 0.0, 0.0),
			FVector(1.0, 2.0, 3.0),
			FVector(-7.5, 0.25, 100.0),
		};
		for (const FVector& Position : Positions)
		{
			const FVector Expected = Parent.TransformPosition(Child.TransformPosition(Position));

			CheckNearlyEqual(Combined.TransformPosition(Position), Expected, 1.0e-3);
		}
	}

	TEST_CASE("Combine with the identity changes nothing")
	{
		const FTransform Identity;
		const FTransform Transform = MakeNonUniformTransform();

		const FTransform AsChild = FTransform::Combine(Identity, Transform);
		const FTransform AsParent = FTransform::Combine(Transform, Identity);

		CheckNearlyEqual(AsChild.Location, Transform.Location, 1.0e-12);
		CheckSameRotation(AsChild.Rotation, Transform.Rotation, RotationTolerance);
		CheckNearlyEqual(AsChild.Scale, Transform.Scale, ScaleTolerance);

		CheckNearlyEqual(AsParent.Location, Transform.Location, 1.0e-12);
		CheckSameRotation(AsParent.Rotation, Transform.Rotation, RotationTolerance);
		CheckNearlyEqual(AsParent.Scale, Transform.Scale, ScaleTolerance);
	}

	TEST_CASE("Combine multiplies scales and composes rotations")
	{
		FTransform Parent;
		Parent.Rotation = MakeRotation(90.0f, FVector3f(0.0f, 0.0f, 1.0f));
		Parent.Scale = FVector3f(2.0f);
		FTransform Child;
		Child.Rotation = MakeRotation(90.0f, FVector3f(0.0f, 0.0f, 1.0f));
		Child.Scale = FVector3f(1.0f, 3.0f, 5.0f);

		const FTransform Combined = FTransform::Combine(Parent, Child);

		CheckNearlyEqual(Combined.Scale, FVector3f(2.0f, 6.0f, 10.0f), ScaleTolerance);
		CheckSameRotation(Combined.Rotation, MakeRotation(180.0f, FVector3f(0.0f, 0.0f, 1.0f)), RotationTolerance);
	}

	TEST_CASE("The rotation stays normalized through a long chain of combinations")
	{
		FTransform Step;
		Step.Rotation = MakeRotation(7.0f, FVector3f(1.0f, 1.0f, 0.0f));

		FTransform Accumulated;
		for (int32 Index = 0; Index < 10000; ++Index)
		{
			Accumulated = FTransform::Combine(Accumulated, Step);
		}

		CHECK(std::abs(glm::length(Accumulated.Rotation) - 1.0f) <= 1.0e-5f);
	}

	TEST_CASE("GetRelativeTransform is the inverse of Combine")
	{
		const FTransform Parent = MakeUniformTransform();
		const FTransform World = MakeNonUniformTransform();

		const FTransform Relative = World.GetRelativeTransform(Parent);
		const FTransform Recombined = FTransform::Combine(Parent, Relative);

		CheckNearlyEqual(Recombined.Location, World.Location, RotatedPositionTolerance);
		CheckSameRotation(Recombined.Rotation, World.Rotation, RotationTolerance);
		CheckNearlyEqual(Recombined.Scale, World.Scale, 1.0e-5f);
	}

	TEST_CASE("A transform relative to itself is the identity")
	{
		const FTransform Transform = MakeUniformTransform();

		const FTransform Relative = Transform.GetRelativeTransform(Transform);

		CheckNearlyEqual(Relative.Location, FVector(0.0, 0.0, 0.0), RotatedPositionTolerance);
		CheckSameRotation(Relative.Rotation, FQuat(1.0f, 0.0f, 0.0f, 0.0f), RotationTolerance);
		CheckNearlyEqual(Relative.Scale, FVector3f(1.0f, 1.0f, 1.0f), ScaleTolerance);
	}

	TEST_CASE("GetRelativeTransform yields zero along a parent axis whose scale is zero")
	{
		FTransform Parent;
		Parent.Scale = FVector3f(0.0f, 1.0f, 2.0f);
		FTransform World;
		World.Location = FVector(4.0, 6.0, 8.0);
		World.Scale = FVector3f(3.0f, 3.0f, 3.0f);

		const FTransform Relative = World.GetRelativeTransform(Parent);

		CHECK(Relative.Location == FVector(0.0, 6.0, 4.0));
		CHECK(Relative.Scale == FVector3f(0.0f, 3.0f, 1.5f));
	}

	TEST_CASE("A small offset survives 1,000 km from the origin")
	{
		// At this distance a single-precision position could only resolve steps of about 6 cm.
		FTransform Parent;
		Parent.Location = FVector(1.0e6, -1.0e6, 1.0e6);
		FTransform Child;
		Child.Location = FVector(0.001, 0.002, -0.003);

		const FTransform World = FTransform::Combine(Parent, Child);

		CheckNearlyEqual(World.Location, FVector(1000000.001, -999999.998, 999999.997), 1.0e-9);
		CheckNearlyEqual(World.GetRelativeTransform(Parent).Location, Child.Location, 1.0e-9);
	}

	TEST_CASE("A rotated offset survives 10 billion km from the origin")
	{
		// Doubles resolve about 2 mm at 1e13 m, so a one-metre offset must come through to within a centimetre.
		FTransform Parent;
		Parent.Location = FVector(1.0e13, 0.0, 0.0);
		Parent.Rotation = MakeRotation(90.0f, FVector3f(0.0f, 0.0f, 1.0f));
		FTransform Child;
		Child.Location = FVector(1.0, 0.0, 0.0);

		const FTransform World = FTransform::Combine(Parent, Child);

		CheckNearlyEqual(World.Location, FVector(1.0e13, 1.0, 0.0), 1.0e-2);
		CheckNearlyEqual(World.GetRelativeTransform(Parent).Location, Child.Location, 1.0e-2);
	}

	TEST_CASE("Transforms compare equal only when every component matches")
	{
		const FTransform Transform = MakeNonUniformTransform();
		FTransform Other = Transform;
		CHECK(Transform == Other);

		Other.Location.x += 1.0;
		CHECK(Transform != Other);

		Other = Transform;
		Other.Scale.z += 1.0f;
		CHECK(Transform != Other);

		Other = Transform;
		Other.Rotation = MakeRotation(1.0f, FVector3f(1.0f, 0.0f, 0.0f));
		CHECK(Transform != Other);
	}

	TEST_CASE("InverseTransformVector turns and scales a difference of positions back, and does not move it")
	{
		const FVector From(1.0, 2.0, 3.0);
		const FVector To(-2.5, 0.25, 7.0);

		for (const FTransform& Transform : {MakeUniformTransform(), MakeNonUniformTransform()})
		{
			const FVector3f InParentSpace =
				FVector3f(Transform.TransformPosition(To) - Transform.TransformPosition(From));

			const FVector3f InLocalSpace = Transform.InverseTransformVector(InParentSpace);

			CheckNearlyEqual(InLocalSpace, FVector3f(To - From), 1.0e-4f);
		}

		// Where the transform is makes no difference to a direction.
		FTransform Here = MakeNonUniformTransform();
		FTransform There = Here;
		There.Location = FVector(1.0e9, -1.0e9, 5.0);
		const FVector3f Direction(0.0f, 0.6f, -0.8f);
		CHECK(Here.InverseTransformVector(Direction) == There.InverseTransformVector(Direction));
	}

	TEST_CASE("InverseTransformVector divides by the scale, so a unit direction does not stay one")
	{
		FTransform Transform;
		Transform.Scale = FVector3f(2.0f, 4.0f, 0.5f);

		CHECK(Transform.InverseTransformVector(FVector3f(1.0f, 0.0f, 0.0f)) == FVector3f(0.5f, 0.0f, 0.0f));
		CHECK(Transform.InverseTransformVector(FVector3f(0.0f, 1.0f, 0.0f)) == FVector3f(0.0f, 0.25f, 0.0f));
		CHECK(Transform.InverseTransformVector(FVector3f(0.0f, 0.0f, 1.0f)) == FVector3f(0.0f, 0.0f, 2.0f));
	}

	TEST_CASE("InverseTransformVector yields zero along an axis whose scale is zero")
	{
		FTransform Transform;
		Transform.Scale = FVector3f(0.0f, 2.0f, 4.0f);

		CHECK(Transform.InverseTransformVector(FVector3f(5.0f, 6.0f, 8.0f)) == FVector3f(0.0f, 3.0f, 2.0f));
	}

	TEST_CASE("A transform can be undone unless its scale is zero along an axis")
	{
		FTransform Transform;
		CHECK(Transform.IsInvertible());
		CHECK(MakeNonUniformTransform().IsInvertible());

		// A scale below zero mirrors, which can be undone like any other.
		Transform.Scale = FVector3f(-1.0f, 2.0f, -0.001f);
		CHECK(Transform.IsInvertible());

		for (const FVector3f& Flat :
			{FVector3f(0.0f, 1.0f, 1.0f), FVector3f(1.0f, 0.0f, 1.0f), FVector3f(1.0f, 1.0f, 0.0f), FVector3f(0.0f)})
		{
			Transform.Scale = Flat;
			CHECK_FALSE(Transform.IsInvertible());
		}

		// So close to zero that dividing by it would give nothing of use.
		Transform.Scale = FVector3f(1.0f, 1.0e-9f, 1.0f);
		CHECK_FALSE(Transform.IsInvertible());
	}

	TEST_CASE("A normal is turned with the transform, leans as its surface is stretched, and is a unit long")
	{
		FTransform Transform;
		CheckNearlyEqual(
			Transform.TransformNormal(FVector3f(0.0f, 0.0f, 5.0f)), FVector3f(0.0f, 0.0f, 1.0f), RotationTolerance);

		// A quarter turn around the up axis takes the front of something to its right.
		Transform.Rotation = MakeRotation(90.0f, FVector3f(0.0f, 1.0f, 0.0f));
		CheckNearlyEqual(
			Transform.TransformNormal(FVector3f(0.0f, 0.0f, 1.0f)), FVector3f(1.0f, 0.0f, 0.0f), RotationTolerance);

		// A slope of 45 degrees, x + y = 0, stretched to twice its width along X is x / 2 + y = 0: gentler, with a
		// normal that leans towards up.
		Transform = FTransform();
		Transform.Scale = FVector3f(2.0f, 1.0f, 1.0f);
		CheckNearlyEqual(Transform.TransformNormal(FVector3f(1.0f, 1.0f, 0.0f)),
			glm::normalize(FVector3f(0.5f, 1.0f, 0.0f)),
			RotationTolerance);
	}

	TEST_CASE("A normal stays square to its surface through every transform, and is mirrored with it")
	{
		// Two directions along a surface, and the normal that is square to both.
		const FVector3f Along(1.0f, 2.0f, -1.0f);
		const FVector3f Across(0.0f, 1.0f, 2.0f);
		const FVector3f Normal = glm::cross(Along, Across);
		FTransform Mirrored = MakeNonUniformTransform();
		Mirrored.Scale.y = -Mirrored.Scale.y;
		for (const FTransform& Transform : {MakeUniformTransform(), MakeNonUniformTransform(), Mirrored})
		{
			const FVector Origin = Transform.TransformPosition(FVector(0.0));
			const FVector3f TransformedAlong = FVector3f(Transform.TransformPosition(FVector(Along)) - Origin);
			const FVector3f TransformedAcross = FVector3f(Transform.TransformPosition(FVector(Across)) - Origin);
			const FVector3f TransformedNormal = Transform.TransformNormal(Normal);

			CHECK(glm::length(TransformedNormal) == doctest::Approx(1.0f));
			CHECK(
				glm::dot(TransformedNormal, glm::normalize(TransformedAlong)) == doctest::Approx(0.0f).epsilon(1.0e-5));
			CHECK(glm::dot(TransformedNormal, glm::normalize(TransformedAcross)) ==
				doctest::Approx(0.0f).epsilon(1.0e-5));
			// The front stays on the side that it was on: the normal is on the side of the cross product of the two
			// directions in their order, which a mirror turns around, as it turns the winding of a front.
			const FVector3f Side = glm::cross(TransformedAlong, TransformedAcross);
			const bool bIsMirrored = Transform.Scale.x * Transform.Scale.y * Transform.Scale.z < 0.0f;
			CHECK((glm::dot(TransformedNormal, Side) < 0.0f) == bIsMirrored);
		}
	}

	TEST_CASE("Turning a normal with a transform that flattens space is a fatal error")
	{
		const FScopedLogCapture Capture;
		FTransform Transform;
		Transform.Scale = FVector3f(1.0f, 0.0f, 1.0f);

		CHECK_THROWS_AS(
			static_cast<void>(Transform.TransformNormal(FVector3f(0.0f, 1.0f, 0.0f))), FFatalErrorException);
	}
}
