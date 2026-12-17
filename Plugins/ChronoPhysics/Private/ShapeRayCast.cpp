#include "ShapeRayCast.h"

#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsShapeKind.h"

#include <glm/geometric.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <utility>

namespace
{
	/**
	 * Returns how far along a ray it goes into a box whose edges lie along the axes, and which way the face that it
	 * goes in by faces. Nothing if it misses the box, begins inside it or would only meet it behind where it begins.
	 */
	std::optional<double> IntersectBox(const FVector& Center,
		const FVector& HalfExtents,
		const FVector& Origin,
		const FVector& Direction,
		FVector& OutNormal)
	{
		double Enter = -std::numeric_limits<double>::infinity();
		double Exit = std::numeric_limits<double>::infinity();
		int32 EnterAxis = 0;
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			const double Start = Origin[Axis] - Center[Axis];
			if (Direction[Axis] == 0.0)
			{
				// Along the faces of this axis: the ray is between them all along, or never.
				if (std::abs(Start) > HalfExtents[Axis])
				{
					return std::nullopt;
				}
				continue;
			}
			double Near = (-HalfExtents[Axis] - Start) / Direction[Axis];
			double Far = (HalfExtents[Axis] - Start) / Direction[Axis];
			if (Near > Far)
			{
				std::swap(Near, Far);
			}
			if (Near > Enter)
			{
				Enter = Near;
				EnterAxis = Axis;
			}
			Exit = std::min(Exit, Far);
		}
		// Below zero, the ray goes in behind where it begins: it begins inside, or the box is behind it.
		if (Enter > Exit || Enter < 0.0)
		{
			return std::nullopt;
		}
		OutNormal = FVector(0.0);
		OutNormal[EnterAxis] = Direction[EnterAxis] > 0.0 ? -1.0 : 1.0;
		return Enter;
	}

	/**
	 * Returns how far along a ray it goes into a ball, and which way the ball's surface faces there. Nothing if it
	 * misses the ball, begins inside it or would only meet it behind where it begins.
	 */
	std::optional<double> IntersectBall(
		const FVector& Center, double Radius, const FVector& Origin, const FVector& Direction, FVector& OutNormal)
	{
		const FVector FromCenter = Origin - Center;
		const double Outside = glm::dot(FromCenter, FromCenter) - Radius * Radius;
		const double Along = glm::dot(FromCenter, Direction);
		const double Discriminant = Along * Along - Outside;
		if (Discriminant < 0.0)
		{
			return std::nullopt;
		}
		// The nearer of the two points where the ray crosses the sphere, which is where it goes in. From inside the
		// ball, where Outside is below zero, that point is behind where the ray begins.
		const double Distance = -Along - std::sqrt(Discriminant);
		if (Distance < 0.0)
		{
			return std::nullopt;
		}
		OutNormal = glm::normalize(FromCenter + Direction * Distance);
		return Distance;
	}

	/**
	 * Returns how far along a ray it goes into a capsule whose straight part lies along the Y axis, and which way the
	 * capsule's surface faces there. Nothing if it misses the capsule, begins inside it or would only meet it behind
	 * where it begins.
	 */
	std::optional<double> IntersectCapsule(const FVector& Center,
		double HalfHeight,
		double Radius,
		const FVector& Origin,
		const FVector& Direction,
		FVector& OutNormal)
	{
		const FVector FromCenter = Origin - Center;
		// A point is inside where it is nearer than the radius to the straight part's axis.
		const FVector FromAxis = FromCenter - FVector(0.0, std::clamp(FromCenter.y, -HalfHeight, HalfHeight), 0.0);
		if (glm::dot(FromAxis, FromAxis) < Radius * Radius)
		{
			return std::nullopt;
		}

		// Outside the capsule, the ray goes into it where it first goes into its side or one of its two ends.
		std::optional<double> Nearest;
		FVector NearestNormal(0.0);
		const double Across = Direction.x * Direction.x + Direction.z * Direction.z;
		const double Outside = FromCenter.x * FromCenter.x + FromCenter.z * FromCenter.z - Radius * Radius;
		if (Across > 0.0 && Outside >= 0.0)
		{
			const double Along = FromCenter.x * Direction.x + FromCenter.z * Direction.z;
			const double Discriminant = Along * Along - Across * Outside;
			if (Discriminant >= 0.0)
			{
				const double Distance = (-Along - std::sqrt(Discriminant)) / Across;
				const FVector Point = FromCenter + Direction * Distance;
				if (Distance >= 0.0 && std::abs(Point.y) <= HalfHeight)
				{
					Nearest = Distance;
					NearestNormal = glm::normalize(FVector(Point.x, 0.0, Point.z));
				}
			}
		}
		for (const double EndHeight : {-HalfHeight, HalfHeight})
		{
			FVector EndNormal(0.0);
			const std::optional<double> Distance =
				IntersectBall(Center + FVector(0.0, EndHeight, 0.0), Radius, Origin, Direction, EndNormal);
			if (Distance.has_value() && (!Nearest.has_value() || *Distance < *Nearest))
			{
				Nearest = Distance;
				NearestNormal = EndNormal;
			}
		}
		if (Nearest.has_value())
		{
			OutNormal = NearestNormal;
		}
		return Nearest;
	}

	/**
	 * Returns how far along a ray it meets a triangle, from either side, and which way the triangle faces towards where
	 * the ray comes from. Nothing if it misses the triangle, goes along its plane or would only meet it behind where it
	 * begins, and nothing for a triangle without an area.
	 */
	std::optional<double> IntersectTriangle(const FVector& A,
		const FVector& B,
		const FVector& C,
		const FVector& Origin,
		const FVector& Direction,
		FVector& OutNormal)
	{
		const FVector EdgeAB = B - A;
		const FVector EdgeAC = C - A;
		const FVector FaceNormal = glm::cross(EdgeAB, EdgeAC);
		const double FaceNormalLength = glm::length(FaceNormal);
		const FVector Across = glm::cross(Direction, EdgeAC);
		const double Determinant = glm::dot(EdgeAB, Across);
		if (FaceNormalLength == 0.0 || Determinant == 0.0)
		{
			return std::nullopt;
		}
		// Where the ray goes through the triangle's plane, as a multiple of each edge from A (Möller and Trumbore).
		const FVector FromA = Origin - A;
		const double AlongAB = glm::dot(FromA, Across) / Determinant;
		if (AlongAB < 0.0 || AlongAB > 1.0)
		{
			return std::nullopt;
		}
		const FVector Upward = glm::cross(FromA, EdgeAB);
		const double AlongAC = glm::dot(Direction, Upward) / Determinant;
		if (AlongAC < 0.0 || AlongAB + AlongAC > 1.0)
		{
			return std::nullopt;
		}
		const double Distance = glm::dot(EdgeAC, Upward) / Determinant;
		if (Distance < 0.0)
		{
			return std::nullopt;
		}
		const FVector Normal = FaceNormal / FaceNormalLength;
		OutNormal = glm::dot(Normal, Direction) > 0.0 ? -Normal : Normal;
		return Distance;
	}

	/**
	 * Returns how far along a ray it first meets one of the triangles of a mesh, and which way that triangle faces
	 * towards where the ray comes from, of the triangle that comes first in the mesh where two are as far.
	 */
	std::optional<double> IntersectMesh(
		const FPhysicsShape& Shape, const FVector& Origin, const FVector& Direction, FVector& OutNormal)
	{
		const FVector Offset(Shape.Offset);
		std::optional<double> Nearest;
		for (std::size_t Index = 0; Index + 2 < Shape.Indices.size(); Index += 3)
		{
			const std::array<FVector, 3> Corners = {Offset + FVector(Shape.Vertices[Shape.Indices[Index]]),
				Offset + FVector(Shape.Vertices[Shape.Indices[Index + 1]]),
				Offset + FVector(Shape.Vertices[Shape.Indices[Index + 2]])};
			FVector Normal(0.0);
			const std::optional<double> Distance =
				IntersectTriangle(Corners[0], Corners[1], Corners[2], Origin, Direction, Normal);
			if (Distance.has_value() && (!Nearest.has_value() || *Distance < *Nearest))
			{
				Nearest = Distance;
				OutNormal = Normal;
			}
		}
		return Nearest;
	}
}

std::optional<double> FShapeRayCast::Intersect(
	const FPhysicsShape& Shape, const FVector& Origin, const FVector& Direction, double MaxDistance, FVector& OutNormal)
{
	FVector Normal(0.0);
	std::optional<double> Distance;
	switch (Shape.Kind)
	{
		case EPhysicsShapeKind::Box:
			Distance = IntersectBox(FVector(Shape.Offset), FVector(Shape.HalfExtents), Origin, Direction, Normal);
			break;
		case EPhysicsShapeKind::Sphere:
			Distance = IntersectBall(FVector(Shape.Offset), Shape.Radius, Origin, Direction, Normal);
			break;
		case EPhysicsShapeKind::Capsule:
			Distance =
				IntersectCapsule(FVector(Shape.Offset), Shape.Height / 2.0, Shape.Radius, Origin, Direction, Normal);
			break;
		case EPhysicsShapeKind::Mesh:
			Distance = IntersectMesh(Shape, Origin, Direction, Normal);
			break;
		default:
			WW_CHECKF(false, "A ray cannot be cast against the kind of shape {}", static_cast<int32>(Shape.Kind));
			break;
	}
	if (!Distance.has_value() || *Distance > MaxDistance)
	{
		return std::nullopt;
	}
	OutNormal = Normal;
	return Distance;
}
