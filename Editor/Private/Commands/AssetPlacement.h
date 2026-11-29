#pragma once

#include "CoreMinimal.h"

#include "Assets/ContentKind.h"
#include "Math/Box.h"
#include "Math/Vector.h"

#include <optional>
#include <string>

struct FAssetPath;

/**
 * What Asset.Place names what it places, and where it puts it down on a surface: the rules that the command and the
 * viewport's drops of the Content Browser's tiles share.
 */
class FAssetPlacement
{
public:
	/**
	 * Returns the name of the entity that Asset.Place makes for an asset: "Sky Light" for an environment, the key for
	 * an asset that the engine has built in, as "Cube", and for the rest the name of the file without its extension,
	 * as the glTF importer names the entity of a model.
	 *
	 * @param Kind What the asset is: a model, a mesh or an environment.
	 */
	static std::string GetEntityName(const FAssetPath& Path, EContentKind Kind);

	/**
	 * Returns where the origin of something goes for it to rest on a surface. It is moved from Point along Normal until
	 * its box touches the plane through Point that faces along Normal, from the side the plane faces, with the middle
	 * of the box on the line through Point along Normal: so it stands on a floor, lies against a wall and hangs below
	 * a ceiling, and touches a slope with a corner or an edge. Without a normal, or for a box that is empty, as of
	 * what shows nothing, the origin goes to Point.
	 *
	 * @param Bounds The box of what is placed, in the space that it is placed in, with its origin at the origin of that
	 * space.
	 * @param UnitNormal Which way the surface faces, a unit long.
	 */
	static FVector FindRestingLocation(
		const FBox& Bounds, const FVector& Point, const std::optional<FVector>& UnitNormal);
};
