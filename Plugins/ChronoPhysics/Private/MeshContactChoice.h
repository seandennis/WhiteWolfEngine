#pragma once

#include "CoreMinimal.h"

#include "MeshContact.h"

#include <vector>

/**
 * Chooses the contacts of a body with a mesh that Chrono's solver is given (D-126), so that a body on a flat part of a
 * mesh costs the solver about as many contacts as on a box, whatever the number of triangles under it.
 *
 * Bullet finds the contacts of each triangle on its own, up to four of a box on each, so a crate on a mesh of small
 * triangles would give the solver dozens. The contacts of a body with one mesh are put into groups by their normals,
 * each with the normals within GroupCosine of the first normal of the group, and of each group are chosen the deepest
 * and, in each of DirectionCount directions square to the group's normal, the outermost of the contacts that bear and
 * the outermost of those that do not bear yet. A contact bears where it is no further apart than TouchDistance, or
 * than that beyond the deepest of its group. One that is further apart holds nothing up yet, and is never chosen in the
 * place of one that bears: an outermost contact of that kind, as Bullet finds at the rounded edge of a box that lies
 * over the edge of a triangle, would take the place of a corner on which the body rests, and the box would rock. It is
 * chosen beside it, because Bullet finds contacts up to its envelope apart before shapes touch, and the solver holds a
 * contact that is a distance apart to an approach of no more than that distance within the sub-step: the far end of a
 * thin body that lands at a slant, after its near end has, is stopped by such a contact, and without one it would
 * have none until it was in the mesh, past its middle and on the wrong side. The directions are fixed by the normal
 * alone, so that the same contacts are chosen in one step and the next.
 *
 * Two groups whose normals are opposite, within GroupCosine, and whose deepest contacts lie on surfaces no more than
 * TouchDistance apart push the body from the two sides of one surface, as Bullet finds where a thin body has sunk past
 * its middle into a mesh whose triangles collide on both sides. No impulse pushes a body both ways, and Chrono's solver
 * gives such a problem numbers that are not finite, so of the two only the group whose deepest contact is less deep is
 * kept: the side from which the body came. Groups with more room between their surfaces, as the walls of a slot, are
 * both kept.
 */
class CHRONOPHYSICS_API FMeshContactChoice
{
public:
	/** In how many directions, evenly round the normal of a group, its outermost contacts are chosen. */
	static constexpr int32 DirectionCount = 8;

	/**
	 * How many contacts of a group are chosen at most: the deepest, and in each direction the outermost that bears and
	 * the outermost that does not bear yet.
	 */
	static constexpr int32 MostChosenOfGroup = 2 * DirectionCount + 1;

	/** How near to the first normal of a group a normal is to join it, as a cosine: that of 5 degrees. */
	static constexpr double GroupCosine = 0.99619469809174553;

	/**
	 * How far apart a contact may be, in metres, beyond touching or beyond the deepest contact of its group where that
	 * is apart, to bear. More than the solver leaves between bodies that rest on each other, and less than the
	 * millimetres by which Bullet's contacts at an edge are apart.
	 */
	static constexpr double TouchDistance = 1.0e-3;

	/**
	 * Returns which of the contacts of a body with a mesh to keep: at most MostChosenOfGroup of each group, and the
	 * deepest of each, so that where the two touch or overlap a contact that does is kept, but none of a group that
	 * pushes from the other side of a surface that the body is less deep in. Of contacts that are as far out or as
	 * deep, the first counts, and of two sides that the body is as deep in, the side of the group found first.
	 *
	 * @param Contacts The contacts of one body with one mesh, in the order in which they were found.
	 * @return The indices of the contacts to keep, in increasing order: none where there are no contacts.
	 */
	static std::vector<int32> Choose(const std::vector<FMeshContact>& Contacts);
};
