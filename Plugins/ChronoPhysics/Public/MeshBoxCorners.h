#pragma once

#include "CoreMinimal.h"

#include "Math/Vector.h"
#include "MeshBoxCorner.h"

#include <array>
#include <limits>

/**
 * The corners of a box that the solver is given beside the points of the box and a triangle of a mesh that Bullet
 * found (D-126), with every rule that says which: numbers in and numbers out, in double precision, in whatever space
 * the box and the triangle are given in.
 *
 * Bullet gives a box and a triangle in a sub-step the point that it finds, the nearest, and those that turning the box
 * a little adds, which lie near it, so that the far end of a thin box that comes down at a slant over the triangle that
 * its near end rests on has no contact until it is inside the mesh. Its corners over the triangle are such contacts.
 * Bullet rounds a box by a margin: the box is its core, the half lengths less the margin, grown by the margin. So a
 * corner is the point of the box as Bullet rounds it that is nearest the triangle's plane: the corner of the core moved
 * by the margin against the normal of the side that the box is on, never the sharp corner of the box, which would be
 * further out than any point of Bullet's box.
 *
 * A corner deeper behind the plane than the box can move sideways to leave the triangle is past the triangle's edge,
 * as the top corners of a box pushed into the riser of a step are below the step's top, beside it: given, it would lift
 * the box by the height of the step. How far that is, the bound of the pair, is the distance of the deepest of Bullet's
 * points of the box and the triangle whose normal leans from the triangle's by more than the angle of SidewaysCosine.
 * And a corner where a contact of the box that the solver is given already is, as the same corner over the next
 * triangle of a flat part of the mesh, is that contact: given twice, the solver pushes it twice as hard as the other
 * corners, and a small box creeps across the mesh.
 *
 * Nothing that it is given is checked, as it is asked for every pair in every sub-step: with a normal or an axis that
 * is not of unit length, or a triangle without an area, what it answers means nothing. The scene gives it none of
 * those, and leaves a triangle without an area out before it asks.
 */
class CHRONOPHYSICS_API FMeshBoxCorners
{
public:
	/** How many corners a box has. */
	static constexpr int32 CornerCount = 8;

	/**
	 * How far from a triangle's normal, either way, the normal of a point of a box that Bullet found leans where the
	 * box leaves the triangle sideways by it, as a cosine: that of 45 degrees, the middle between a normal along the
	 * triangle's and one across it. A box that has gone through a mesh at one end is found to leave a triangle there
	 * through its plane, the other way, which says nothing of where its corners are.
	 */
	static constexpr double SidewaysCosine = 0.70710678118654752;

	/** The bound of a pair of which no point that Bullet found leans sideways: no corner is too deep for it. */
	static constexpr double NoBound = std::numeric_limits<double>::infinity();

	/**
	 * Makes the corners of a box.
	 *
	 * @param Middle The middle of the box.
	 * @param Axes The three axes of the box, of unit length and square to each other.
	 * @param HalfLengths The half lengths of the box along its three axes, above zero.
	 * @param InMargin The margin by which Bullet rounds the box, zero or more.
	 */
	FMeshBoxCorners(
		const FVector& Middle, const std::array<FVector, 3>& Axes, const FVector& HalfLengths, double InMargin);

	/**
	 * Returns the eight corners of the core of the box, whose half lengths are the box's less the margin and not below
	 * zero: corner N is along each axis on the side of the axis where its bit is set, bit 0 for the first axis, bit 1
	 * for the second and bit 2 for the third, and on the other side where it is not.
	 */
	const std::array<FVector, CornerCount>& GetCoreCorners() const;

	/**
	 * Finds the corners of the box over a triangle: each whose point, the corner of the core moved by the margin
	 * against the side's normal, is no further in front of the triangle's plane than the reach, the reach itself
	 * included, or behind it, and whose foot on the plane is over the triangle, inside each of its edges or on one,
	 * whichever way the triangle's corners run seen from the side.
	 *
	 * @param Triangle The three corners of the triangle, which has an area.
	 * @param Side The triangle's normal on the side that the box is on, of unit length.
	 * @param Reach How far in front of the plane a corner may be.
	 * @param OutCorners The corners found, the first of the array, in the order of GetCoreCorners.
	 * @return How many corners were found, from 0 to CornerCount.
	 */
	int32 FindOverTriangle(const std::array<FVector, 3>& Triangle,
		const FVector& Side,
		double Reach,
		std::array<FMeshBoxCorner, CornerCount>& OutCorners) const;

	/**
	 * Returns the bound of a pair of a box and a triangle after one more of Bullet's points of the two: the deeper of
	 * the bound and the point's distance where the point's normal leans from the triangle's by more than the angle of
	 * SidewaysCosine, either way round, and the bound as it was where it does not.
	 *
	 * @param Bound The bound so far, NoBound before the first point of the pair.
	 * @param FoundNormal The point's normal, as Bullet found it, of unit length.
	 * @param TriangleNormal The triangle's normal, of unit length, either way round.
	 * @param Distance How far apart the box and the triangle are at the point, below zero where they overlap.
	 */
	static double DeepenBound(double Bound, const FVector& FoundNormal, const FVector& TriangleNormal, double Distance);

	/**
	 * Returns whether a corner at a distance from the triangle's plane is within the bound of its pair: every corner
	 * where the pair has no bound, and under a bound those no deeper than it, the bound itself included.
	 */
	static bool IsWithinBound(double Distance, double Bound);

	/**
	 * Returns whether a contact gives a corner already: whether its point is within FMeshContactChoice::TouchDistance
	 * of the corner's, that distance included, and its normal within FMeshContactChoice::GroupCosine of the corner's,
	 * that included.
	 *
	 * @param CornerPoint The point of the corner.
	 * @param CornerNormal The normal that the corner pushes along, of unit length.
	 * @param ContactPoint The point of the contact.
	 * @param ContactNormal The normal of the contact, of unit length.
	 */
	static bool IsGivenBy(const FVector& CornerPoint,
		const FVector& CornerNormal,
		const FVector& ContactPoint,
		const FVector& ContactNormal);

private:
	/** The corners of the core of the box, in the order that GetCoreCorners says. */
	std::array<FVector, CornerCount> CoreCorners;

	/** The margin by which Bullet rounds the box. */
	double Margin = 0.0;
};
