#pragma once

#include "CoreMinimal.h"

/** What came of drawing the picture of an asset (FAssetPictures::Draw). */
enum class EAssetPictureResult : uint8
{
	/** The picture was drawn. */
	Drawn,

	/**
	 * The asset can be shown, and nothing of what was put on the stage for it has a mesh, as a prefab of a light alone:
	 * there is no picture, and nothing is wrong with the asset.
	 */
	ShowsNothing,

	/** The picture could not be drawn: the asset cannot be loaded, has no picture, or the drawing failed. */
	Failed,
};
