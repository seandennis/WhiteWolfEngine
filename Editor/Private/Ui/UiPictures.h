#pragma once

#include "CoreMinimal.h"

#include "Ui/ImGuiLibrary.h"

class WTexture;
struct FUiFrame;

/** How the user interface shows the pictures of assets (FUiThumbnails) in the room that it has for one. */
class FUiPictures
{
public:
	/**
	 * Draws a picture as large as fits a square, in the middle of the square, as wide for its height as the picture
	 * is: one that has fewer pixels than the square is enlarged, and one that has more is shrunk.
	 *
	 * @param DrawList What the picture is drawn into.
	 * @param Picture The picture, which whoever gives it keeps until the frame is drawn.
	 * @param Corner The top left corner of the square, in pixels of the surface.
	 * @param Side How long the sides of the square are.
	 */
	static void DrawInSquare(
		FUiFrame& Frame, ImDrawList& DrawList, const WTexture& Picture, const ImVec2& Corner, float Side);
};
