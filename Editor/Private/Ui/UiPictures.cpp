#include "Ui/UiPictures.h"

#include "Rendering/Image.h"
#include "Rendering/Texture.h"
#include "Ui/UiFrame.h"
#include "Ui/UiTextures.h"

#include <algorithm>

void FUiPictures::DrawInSquare(
	FUiFrame& Frame, ImDrawList& DrawList, const WTexture& Picture, const ImVec2& Corner, float Side)
{
	const FImage& Image = Picture.GetImage();
	const float Scale = Side / static_cast<float>(std::max(Image.GetWidth(), Image.GetHeight()));
	const ImVec2 Shown(static_cast<float>(Image.GetWidth()) * Scale, static_cast<float>(Image.GetHeight()) * Scale);
	const ImVec2 ShownMin(Corner.x + (Side - Shown.x) * 0.5f, Corner.y + (Side - Shown.y) * 0.5f);
	DrawList.AddImage(
		ImTextureRef(Frame.Textures.AddTexture(Picture)), ShownMin, ImVec2(ShownMin.x + Shown.x, ShownMin.y + Shown.y));
}
