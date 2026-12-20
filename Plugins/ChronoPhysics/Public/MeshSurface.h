#pragma once

#include "CoreMinimal.h"

#include "Math/Vector.h"
#include "MeshSide.h"

#include <array>
#include <optional>
#include <vector>

/**
 * A mesh of a physics body as one surface, not as triangles each on its own (D-126): which of the edges and corners of
 * its triangles lie inside the surface, where a contact can only push along the triangle's normal, and which are
 * outer, where something can be met from the side.
 *
 * Bullet finds the contacts of each triangle as if it were alone, so a box that slides across a flat mesh meets the
 * edge of the next triangle with a normal that leans along the way it goes, and catches on it. FChronoPhysicsScene
 * gives such a contact the triangle's own normal (MendNormal) on the side of the surface that the middle of the shape
 * which touches it is on (FindSide), which is what the surface pushes along there, and holds the normal of a contact
 * at a ridge, which leans as much, between the normals of the two triangles there.
 *
 * Corners are one corner where they are at the same place to the last bit, whatever their numbers: the engine's meshes
 * have a corner once for each of its normals and texture coordinates, which a model splits along its seams and the
 * edges of a box. An edge is inner for a side of a triangle where exactly one other triangle shares it and, seen from
 * that side, the surface goes on from the edge flat or bends up, towards that side, by less than a half turn: flat
 * within FlatAngle, so that a surface whose corners were rounded to single precision is still flat. An edge that no
 * other triangle shares, or more than one, is outer, and so is one where the surface bends away. A corner is inner for
 * a side where both edges of the triangle that meet there are, every edge that meets there is shared by exactly two
 * triangles, and no corner of a triangle that meets there lies below the triangle's plane on that side by more than
 * FlatAngle. Both sides of a triangle collide, so each edge and corner is inner or outer for each side.
 *
 * A triangle without an area has no normal, and none of its edges and corners is inner. It is no part of the surface:
 * the edges and corners of other triangles that it lies on are what they are without it.
 */
class CHRONOPHYSICS_API FMeshSurface
{
public:
	/** How far a surface may bend at an edge or a corner and still be flat, in radians: about a degree. */
	static constexpr double FlatAngle = 0.02;

	/**
	 * How near to an edge of a triangle a point of a contact is at that edge, in metres: a centimetre, as Bullet puts
	 * the point of a contact at an edge millimetres beside it where the box that touches it is rounded by a centimetre
	 * (D-125). A contact at a face that is taken for one at an edge keeps the normal that it has, or is given the
	 * face's, which a contact at a face is given too, so this may be larger than the error needs.
	 */
	static constexpr double FeatureDistance = 1.0e-2;

	/**
	 * Makes the surface of a mesh. A fatal error where the indices are not whole triangles or name a corner that there
	 * is not.
	 *
	 * @param Corners The corners of the mesh, in the space of its body.
	 * @param Indices Three indices of corners for each triangle, counter-clockwise seen from its front.
	 */
	FMeshSurface(const std::vector<FVector>& Corners, const std::vector<uint32>& Indices);

	/** Returns how many triangles the mesh has. */
	int32 GetTriangleCount() const;

	/**
	 * Returns the first triangle of the mesh whose corners are the three named, in that order, or nothing where no
	 * triangle has them.
	 */
	std::optional<int32> FindTriangle(uint32 First, uint32 Second, uint32 Third) const;

	/** Returns the normal of the front of a triangle, of unit length, or zero for a triangle without an area. */
	const FVector& GetNormal(int32 Triangle) const;

	/**
	 * Returns whether an edge of a triangle is inner for a side of it. A fatal error where there is no such triangle
	 * or edge.
	 *
	 * @param Triangle The triangle.
	 * @param Edge The edge, from 0 to 2: the edge k runs from the corner k of the triangle to the corner k + 1, and
	 * the edge 2 back to the corner 0.
	 * @param Side The side of the triangle.
	 */
	bool IsInnerEdge(int32 Triangle, int32 Edge, EMeshSide Side) const;

	/**
	 * Returns whether a corner of a triangle is inner for a side of it. A fatal error where there is no such triangle
	 * or corner.
	 *
	 * @param Triangle The triangle.
	 * @param Corner The corner, from 0 to 2, in the order of the triangle's indices.
	 * @param Side The side of the triangle.
	 */
	bool IsInnerCorner(int32 Triangle, int32 Corner, EMeshSide Side) const;

	/**
	 * Returns the side of the surface that a shape which touches a triangle is on, where it touches it, which is the
	 * side of a contact of the shape there (MendNormal), and the side that FChronoPhysicsScene puts the corners of a
	 * box over a triangle on: the side of the triangle's plane that the middle of the shape is in front of or behind, a
	 * middle on the plane in front; at an edge that exactly one other triangle shares and where the surface bends by
	 * more than FlatAngle, the side of the surface of the two: in front of a ridge where the middle is in front of
	 * either plane, and of a hollow where it is in front of both. At a corner, the same of each edge of the triangle
	 * that meets there: in front where the middle is in front of the triangle's plane or of the other plane of a ridge
	 * among them, and in front of the other plane of every hollow among them. The front for a triangle without an area.
	 * A fatal error where there is no such triangle.
	 *
	 * @param Triangle The triangle.
	 * @param Point Where the shape touches the triangle, in the space of the body: at an edge where it is no further
	 * inside the triangle than FeatureDistance, and at a corner where it is at both edges that meet there.
	 * @param Middle The middle of the shape, in the space of the body: of a box, of a ball, or of one of the balls or
	 * the cylinder that a capsule is made of.
	 */
	EMeshSide FindSide(int32 Triangle, const FVector& Point, const FVector& Middle) const;

	/**
	 * Returns the normal that a contact of a triangle pushes along: the triangle's normal on the side of the contact
	 * where the contact is inside the triangle, at its face, or at an inner edge or corner for that side; at an edge
	 * that exactly one other triangle shares and where the surface bends away from that side by more than FlatAngle, as
	 * at a ridge, the contact's normal held between the normals of the two triangles on that side, turned about the
	 * edge from this triangle's by no more than the bend: this triangle's where it leans back over the edge, the
	 * other's where it is turned further; and the contact's own normal otherwise, at an outer edge or corner. A fatal
	 * error where there is no such triangle.
	 *
	 * The side of the contact is the side of the surface that the middle of the shape that touches is on, not the one
	 * that the contact's normal points to, which Bullet takes from the shape and from how deep it is: the face of a box
	 * that stands on a triangle beside the triangle's edge has a normal in the triangle's plane, which a rounding turns
	 * to either side, and a shape that has sunk into a mesh is given normals of both sides (FindSide). A normal that
	 * lies in the triangle's plane, within FlatAngle, is of a contact beside the edge or corner, as of a box that is
	 * pushed against a step and touches the edge of the step's top from the side: where that edge or corner is outer
	 * for the other side, the contact keeps its normal, which the surface has there, and so does one at a ridge.
	 *
	 * @param Triangle The triangle.
	 * @param Point Where the contact touches the triangle, in the space of the body: at an edge where it is no further
	 * inside the triangle than FeatureDistance, and at a corner where it is at both edges that meet there.
	 * @param Normal The normal of the contact, from the triangle toward what it touches, of unit length.
	 * @param Middle The middle of the shape that touches the triangle, in the space of the body: of a box, of a ball,
	 * or of one of the balls or the cylinder that a capsule is made of.
	 * @return A normal of unit length.
	 */
	FVector MendNormal(int32 Triangle, const FVector& Point, const FVector& Normal, const FVector& Middle) const;

private:
	/** A triangle of the mesh. */
	struct FTriangle
	{
		/** The indices of its corners, as the mesh gives them. */
		std::array<uint32, 3> Corners = {0, 0, 0};

		/** Its corners, as indices of places: corners at the same place have the same one. */
		std::array<std::size_t, 3> Places = {0, 0, 0};

		/** The normal of its front, of unit length, or zero where it has no area. */
		FVector Normal = FVector(0.0);

		/** For each edge, the direction in its plane, square to the edge, toward the inside of the triangle. */
		std::array<FVector, 3> Inward = {FVector(0.0), FVector(0.0), FVector(0.0)};

		/** For each edge, whether it is inner for the front and for the back. */
		std::array<std::array<bool, 2>, 3> InnerEdges = {};

		/**
		 * For each edge and for the front and the back, the angle in radians by which the surface bends away from that
		 * side there, beyond FlatAngle, where exactly one other triangle shares the edge; zero where it does not bend
		 * away from that side or the edge is not shared so.
		 */
		std::array<std::array<double, 2>, 3> RidgeAngles = {};

		/**
		 * For each edge that exactly one other triangle with an area shares, the normal of that triangle, of unit
		 * length, on the side of this one's front; zero for every other edge.
		 */
		std::array<FVector, 3> OtherNormals = {FVector(0.0), FVector(0.0), FVector(0.0)};

		/** For each corner, whether it is inner for the front and for the back. */
		std::array<std::array<bool, 2>, 3> InnerCorners = {};
	};

	/** What only the making of the surface needs: which triangles meet at each edge and at each place. */
	struct FNeighbours;

	/** Returns a triangle of the mesh, which it is a fatal error not to be. */
	const FTriangle& FindByNumber(int32 Triangle) const;

	/**
	 * Returns for each edge of a triangle whether a point is at it, no further inside the triangle than
	 * FeatureDistance.
	 */
	std::array<bool, 3> FindEdgesAt(const FTriangle& Touched, const FVector& Point) const;

	/** Works out which edges and corners of each triangle are inner, once its neighbours are known. */
	void FindInnerFeatures(const FNeighbours& Neighbours);

	/** The places of the corners of the mesh, each once. */
	std::vector<FVector> Places;

	/** The triangles of the mesh, in its order. */
	std::vector<FTriangle> Triangles;

	/**
	 * The first triangle of each three indices of corners, in the order of those indices, for FindTriangle to search by
	 * halves: a number for each triangle, where a map would have a node on the heap for each.
	 */
	std::vector<int32> TrianglesByCorners;
};
