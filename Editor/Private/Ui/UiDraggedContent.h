#pragma once

#include "CoreMinimal.h"

#include "Assets/ContentKind.h"

#include <optional>
#include <string>

/**
 * A tile of the Content Browser that is dragged, as Dear ImGui carries it from the tile to where it is let go of: what
 * the tile is and its path. The library copies it in every frame of the drag, so it holds no pointer.
 */
struct FUiDraggedContent
{
	/** The name that the library knows such a payload by, which nothing but a tile of the Content Browser gives. */
	static constexpr const char* PayloadType = "WhiteWolfContent";

	/** What the tile is. */
	EContentKind Kind = EContentKind::Model;

	/** The tile's path: an asset path, or the file of a scene. */
	std::string Path;

	/** Hands the tile to Dear ImGui as what the drag under way carries: between BeginDragDropSource and its end. */
	void SetAsPayload() const;

	/**
	 * Returns the tile that a drag under way carries: nothing while nothing is dragged, or something else is. In the
	 * frame in which the tile is let go of, it is still carried, until the Content Browser ends the drag.
	 */
	static std::optional<FUiDraggedContent> FindDragged();
};
