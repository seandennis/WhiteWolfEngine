#pragma once

#include "CoreMinimal.h"

#include "Assets/ContentKind.h"
#include "Math/Vector.h"
#include "Viewport/ViewportDropAction.h"

#include <optional>
#include <string>

class FEditor;

/**
 * What letting go of a tile of the Content Browser at a point of the viewport's picture does, worked out without
 * Dear ImGui and without loading anything, as it is asked in every frame in which a tile is held over the picture.
 *
 * A model, a mesh of a model or a shape that the engine has built in is placed at the point under the mouse: where the
 * ray through it first meets what is drawn, resting on that surface; or else, where the ray comes down onto the
 * world's ground, y = 0, within GroundReach times the camera's focus distance, there, standing on it; or else in the
 * air, as far along the view as the focus point, which in the middle of the picture is the focus point itself. A
 * material goes to the static mesh component that is seen under the mouse. An environment goes to the sky light that
 * lights the viewport's picture, or else to the first that would light it once it had an environment, visible and of
 * an intensity above zero, as the renderer chooses; where there is none, it is placed as a new Sky Light. A picture,
 * a sound and a scene do nothing, and neither does what is already where it would go. The place is rounded to the
 * centimetre.
 *
 * While the game's camera shows the picture (FEditor::IsGameCameraShown, D-133), nothing is put down, whatever the
 * tile is: the point would be one of what the game sees, and the drop a change of the game that the user cannot aim.
 *
 * What the viewport hides (FEditor::GetHiddenEntities) is left out as its picture leaves it out: the ray goes through
 * the meshes of hidden entities and of those below them, and their sky lights are passed over.
 */
struct FViewportDrop
{
	/** How many focus distances away the ground may be met, and no farther: a pixel at the horizon is a world. */
	static constexpr double GroundReach = 10.0;

	/** What letting go does. */
	EViewportDropAction Action = EViewportDropAction::None;

	/** The path of the tile that is dropped: an asset path, or the file of a scene. */
	std::string Path;

	/** The name of the entity that is placed, as Asset.Place names it, or of the one whose component is given it. */
	std::string EntityName;

	/** Where it is placed, in the world. */
	FVector Location = FVector(0.0);

	/** Which way the surface faces that it rests on, a unit long, where it rests on one. */
	std::optional<FVector3f> Normal;

	/** The component that is given the material or the environment. */
	int64 ComponentId = 0;

	/** What letting go does, or why it does nothing, as the drag's tooltip says it: a whole sentence for nothing. */
	std::string Sentence;

	/**
	 * Works out what letting go of a tile does at a point of the viewport's picture, in the scene that the editor
	 * shows: during a game, the game's copy, and nothing while the game's camera shows the picture, which is asked
	 * before anything else. It changes nothing and loads nothing.
	 *
	 * @param Kind What the tile is.
	 * @param InPath The tile's path: an asset path, or the file of a scene.
	 * @param Pixel Where on the picture, in pixels from its top left corner.
	 * @param PictureSize How large the picture is, in pixels. Both must be greater than zero.
	 */
	EDITOR_API static FViewportDrop Find(const FEditor& Editor,
		EContentKind Kind,
		const std::string& InPath,
		const FVector2f& Pixel,
		const FVector2f& PictureSize);

	/**
	 * Returns a place rounded to the centimetre, as the user interface puts things down where nothing more exact is
	 * meant: with no minus sign on zero, and exact however far from the origin of the world.
	 */
	EDITOR_API static FVector RoundToCentimetre(const FVector& InLocation);
};
