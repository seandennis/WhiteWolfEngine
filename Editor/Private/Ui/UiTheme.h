#pragma once

#include "CoreMinimal.h"

#include "Assets/ContentKind.h"
#include "Math/Color.h"
#include "Math/LinearColor.h"

#include <optional>

/**
 * How the editor looks: dark grey panels, light grey text, a blue accent for what is selected in a panel and for the
 * part of a bar that says how far work has got, and an orange line around what is selected in the viewport, in the
 * manner of the editors its users know.
 */
class FUiTheme
{
public:
	/** Gives the current Dear ImGui context the editor's font. Call it once per context. */
	static void AddFonts();

	/**
	 * Gives the current Dear ImGui context the editor's colours and sizes.
	 *
	 * @param Scale By how much every size is multiplied: 1 on a display of the usual pixel density. Letters are
	 * drawn anew for the size they come out at, not stretched.
	 */
	static void Apply(float Scale);

	/**
	 * Returns the colour that marks one of the numbers of a value that has several: red, green and blue for the
	 * X, Y and Z of a vector or of a rotation and for the red, green and blue of a colour, and grey for a fourth
	 * number, such as alpha.
	 *
	 * @param PartIndex Which of the numbers, from 0.
	 */
	static FColor GetPartColor(int32 PartIndex);

	/** Returns the colour of text that says that something went wrong. */
	static FColor GetErrorColor();

	/** Returns the colour of text that says that something is not as it should be, and was dealt with. */
	static FColor GetWarningColor();

	/**
	 * Returns the colour of the line that the viewport draws around what is selected: an orange, which stands out
	 * from most of what a scene shows. As an amount of light, which is how the renderer takes colours.
	 */
	static FLinearColor GetSelectionOutlineColor();

	/**
	 * Returns how wide that line is, in pixels of the surface: a size like the others of the user interface, which
	 * is larger at a larger scale.
	 */
	static float GetSelectionOutlineWidth();

	/** Returns how long the axes of the viewport's gizmo are, in pixels of the surface. */
	static float GetGizmoAxisLength();

	/** Returns how near to a handle of the gizmo the mouse has to be to have it, in pixels of the surface. */
	static float GetGizmoReach();

	/** Returns how thick the lines of the gizmo are, in pixels of the surface. */
	static float GetGizmoLineWidth();

	/** Returns the colour of the handle of the gizmo that the mouse is on, or is dragging: a yellow. */
	static FColor GetGizmoHighlightColor();

	/**
	 * Makes the buttons that are laid out next look chosen: in the accent, as the one of several buttons that
	 * says what is in force now. PopChosenButtonColors follows the buttons.
	 */
	static void PushChosenButtonColors();

	/** Ends what PushChosenButtonColors began. */
	static void PopChosenButtonColors();

	/**
	 * Returns the colour that lies behind buttons which are laid out over a picture, as those over the viewport
	 * are: dark, so that the buttons can be read on anything, and letting some of the picture through.
	 */
	static FColor GetOverlayColor();

	/**
	 * Makes the headings that are laid out next bands of grey: a heading that opens and closes what is under it
	 * is not something that is selected, which is what the accent means. PopHeadingColors follows the headings.
	 */
	static void PushHeadingColors();

	/** Ends what PushHeadingColors began. */
	static void PopHeadingColors();

	/** Returns how wide a tile of the Content Browser is, and how high its picture, in pixels of the surface. */
	static float GetContentTileSize();

	/** Returns how wide the tree of places of the Content Browser is to begin with, in pixels of the surface. */
	static float GetContentTreeWidth();

	/** Returns how high the band below the picture of a tile is, in pixels of the surface. */
	static float GetContentBandHeight();

	/**
	 * Returns the colour of the band of a tile, which tells the kinds of assets apart at a glance.
	 *
	 * @param Kind What the tile is; nothing for a folder.
	 */
	static FColor GetContentKindColor(const std::optional<EContentKind>& Kind);

	/** Returns how large the picture in the tab of an asset is at most, in pixels of the surface. */
	static float GetAssetPictureSize();
};
