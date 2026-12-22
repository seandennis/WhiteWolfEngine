#include "Ui/UiTheme.h"

#include "Math/Srgb.h"
#include "Ui/ImGuiLibrary.h"

namespace
{
	/** Returns a colour from its sRGB bytes, as it would be written in a style sheet. */
	constexpr ImVec4 Rgb(int32 Red, int32 Green, int32 Blue, float Alpha = 1.0f)
	{
		return ImVec4(static_cast<float>(Red) / 255.0f,
			static_cast<float>(Green) / 255.0f,
			static_cast<float>(Blue) / 255.0f,
			Alpha);
	}

	// From the darkest, which lies behind everything, to the lightest, which is under the mouse.
	constexpr ImVec4 Backdrop = Rgb(21, 21, 21);
	constexpr ImVec4 Recess = Rgb(15, 15, 15);
	constexpr ImVec4 Panel = Rgb(36, 36, 36);
	constexpr ImVec4 Raised = Rgb(47, 47, 47);
	constexpr ImVec4 Control = Rgb(56, 56, 56);
	constexpr ImVec4 Hovered = Rgb(87, 87, 87);
	constexpr ImVec4 Outline = Rgb(10, 10, 10);

	constexpr ImVec4 Text = Rgb(192, 192, 192);
	constexpr ImVec4 TextDimmed = Rgb(109, 109, 109);

	// The accent: what is selected, focused or about to be dropped on.
	constexpr ImVec4 Accent = Rgb(0, 112, 224);
	constexpr ImVec4 AccentHovered = Rgb(14, 134, 255);
	constexpr ImVec4 AccentDimmed = Rgb(64, 87, 111);

	/** The height of the letters of the user interface, in pixels. */
	constexpr float FontSize = 15.0f;

	// What marks the first, second and third number of a value, the colours that the axes X, Y and Z have in
	// every editor, and any number after those.
	constexpr FColor FirstPartColor(204, 70, 70);
	constexpr FColor SecondPartColor(104, 170, 62);
	constexpr FColor ThirdPartColor(64, 124, 216);
	constexpr FColor FurtherPartColor(150, 150, 150);

	/** What says that something went wrong: a red that can be read on the grey of a panel. */
	constexpr FColor ErrorColor(236, 96, 88);

	/** What says that something is not as it should be: a yellow, as warnings are everywhere. */
	constexpr FColor WarningColor(228, 188, 72);

	/** The line around what is selected in the viewport, and how wide it is at a scale of one, in pixels. */
	constexpr FColor SelectionOutlineColor(240, 144, 16);
	constexpr float SelectionOutlineWidth = 2.0f;

	constexpr float MaxChannel = 255.0f;

	// The gizmo of the viewport, at a scale of one, in pixels: how long its axes are, how near the mouse has to
	// be to a handle to have it, and how thick its lines are.
	constexpr float GizmoAxisLength = 84.0f;
	constexpr float GizmoReach = 7.0f;
	constexpr float GizmoLineWidth = 2.5f;

	/** The handle of the gizmo that the mouse is on, in the yellow that such a handle has in other editors. */
	constexpr FColor GizmoHighlightColor(255, 214, 64);

	/** What lies behind buttons over a picture: the grey of a panel, with a fifth of the picture showing through. */
	constexpr FColor OverlayColor(36, 36, 36, 204);

	// The Content Browser, at a scale of one, in pixels: how wide a tile is and how high its picture, so that a row of
	// tiles with two lines of name fits below the viewport in the default layout; how wide its tree is to begin with;
	// and how high the band of colour below the picture of a tile is.
	constexpr float ContentTileSize = 72.0f;
	constexpr float ContentTreeWidth = 168.0f;
	constexpr float ContentBandHeight = 3.0f;

	/** How large the picture in the tab of an asset is at most, at a scale of one, in pixels. */
	constexpr float AssetPictureSize = 512.0f;

	// The colours of the bands of the tiles, a hue for each kind, all as light as one another on the dark panel.
	constexpr FColor FolderColor(196, 164, 98);
	constexpr FColor ModelColor(92, 150, 228);
	constexpr FColor MeshColor(84, 188, 208);
	constexpr FColor PictureColor(214, 94, 94);
	constexpr FColor EnvironmentColor(226, 168, 62);
	constexpr FColor MaterialColor(112, 186, 92);
	constexpr FColor SoundColor(212, 110, 176);
	constexpr FColor PrefabColor(64, 196, 150);
	constexpr FColor SceneColor(172, 124, 220);
}

void FUiTheme::AddFonts()
{
	// The font that comes with Dear ImGui, in its scalable form: its letters are drawn for whatever size is asked.
	ImGui::GetIO().Fonts->AddFontDefaultVector();
}

void FUiTheme::Apply(float Scale)
{
	// Started from the library's own style every time, so that applying a scale twice does not scale twice.
	ImGuiStyle Style;
	ImGui::StyleColorsDark(&Style);

	Style.WindowPadding = ImVec2(8.0f, 8.0f);
	Style.FramePadding = ImVec2(6.0f, 4.0f);
	Style.ItemSpacing = ImVec2(8.0f, 5.0f);
	Style.ItemInnerSpacing = ImVec2(6.0f, 4.0f);
	Style.IndentSpacing = 16.0f;
	Style.ScrollbarSize = 12.0f;
	Style.GrabMinSize = 10.0f;

	// Panels are docked against each other, so they are square; what floats or is clicked is slightly rounded.
	Style.WindowRounding = 0.0f;
	Style.ChildRounding = 0.0f;
	Style.FrameRounding = 3.0f;
	Style.PopupRounding = 4.0f;
	Style.ScrollbarRounding = 6.0f;
	Style.GrabRounding = 3.0f;
	Style.TabRounding = 4.0f;

	Style.WindowBorderSize = 1.0f;
	Style.FrameBorderSize = 0.0f;
	Style.PopupBorderSize = 1.0f;
	Style.TabBarBorderSize = 1.0f;
	Style.TabBarOverlineSize = 2.0f;
	Style.DockingSeparatorSize = 2.0f;

	// A panel is closed from the Window menu and moved by its tab; it needs no button for a menu of its own.
	Style.WindowMenuButtonPosition = ImGuiDir_None;

	ImVec4* const Colors = Style.Colors;
	Colors[ImGuiCol_Text] = Text;
	Colors[ImGuiCol_TextDisabled] = TextDimmed;
	Colors[ImGuiCol_WindowBg] = Panel;
	Colors[ImGuiCol_ChildBg] = Rgb(0, 0, 0, 0.0f);
	Colors[ImGuiCol_PopupBg] = Raised;
	Colors[ImGuiCol_Border] = Outline;
	Colors[ImGuiCol_BorderShadow] = Rgb(0, 0, 0, 0.0f);
	Colors[ImGuiCol_FrameBg] = Recess;
	Colors[ImGuiCol_FrameBgHovered] = Rgb(26, 26, 26);
	Colors[ImGuiCol_FrameBgActive] = Rgb(26, 26, 26);
	Colors[ImGuiCol_TitleBg] = Backdrop;
	Colors[ImGuiCol_TitleBgActive] = Backdrop;
	Colors[ImGuiCol_TitleBgCollapsed] = Backdrop;
	Colors[ImGuiCol_MenuBarBg] = Backdrop;
	Colors[ImGuiCol_ScrollbarBg] = Rgb(26, 26, 26);
	Colors[ImGuiCol_ScrollbarGrab] = Control;
	Colors[ImGuiCol_ScrollbarGrabHovered] = Hovered;
	Colors[ImGuiCol_ScrollbarGrabActive] = Rgb(128, 128, 128);
	Colors[ImGuiCol_CheckMark] = Accent;
	Colors[ImGuiCol_SliderGrab] = Hovered;
	Colors[ImGuiCol_SliderGrabActive] = Accent;
	Colors[ImGuiCol_Button] = Control;
	Colors[ImGuiCol_ButtonHovered] = Hovered;
	Colors[ImGuiCol_ButtonActive] = Raised;
	Colors[ImGuiCol_Header] = Accent;
	Colors[ImGuiCol_HeaderHovered] = Control;
	Colors[ImGuiCol_HeaderActive] = AccentHovered;
	Colors[ImGuiCol_Separator] = Control;
	Colors[ImGuiCol_SeparatorHovered] = AccentHovered;
	Colors[ImGuiCol_SeparatorActive] = Accent;
	Colors[ImGuiCol_ResizeGrip] = Rgb(0, 0, 0, 0.0f);
	Colors[ImGuiCol_ResizeGripHovered] = AccentHovered;
	Colors[ImGuiCol_ResizeGripActive] = Accent;
	Colors[ImGuiCol_InputTextCursor] = Text;
	Colors[ImGuiCol_Tab] = Backdrop;
	Colors[ImGuiCol_TabHovered] = Raised;
	Colors[ImGuiCol_TabSelected] = Panel;
	Colors[ImGuiCol_TabSelectedOverline] = Accent;
	Colors[ImGuiCol_TabDimmed] = Backdrop;
	Colors[ImGuiCol_TabDimmedSelected] = Panel;
	Colors[ImGuiCol_TabDimmedSelectedOverline] = Rgb(0, 0, 0, 0.0f);
	// The mark on the tab of an asset whose changes are not saved, which says, as the colour of warnings does, that
	// something is not as it should be.
	Colors[ImGuiCol_UnsavedMarker] = Rgb(WarningColor.R, WarningColor.G, WarningColor.B);
	Colors[ImGuiCol_DockingPreview] = Rgb(0, 112, 224, 0.5f);
	Colors[ImGuiCol_DockingEmptyBg] = Backdrop;
	Colors[ImGuiCol_PlotHistogram] = Accent;
	Colors[ImGuiCol_PlotHistogramHovered] = AccentHovered;
	Colors[ImGuiCol_TableHeaderBg] = Raised;
	Colors[ImGuiCol_TableBorderStrong] = Outline;
	Colors[ImGuiCol_TableBorderLight] = Rgb(26, 26, 26);
	Colors[ImGuiCol_TextSelectedBg] = AccentDimmed;
	Colors[ImGuiCol_DragDropTarget] = AccentHovered;
	Colors[ImGuiCol_NavCursor] = AccentHovered;
	Colors[ImGuiCol_ModalWindowDimBg] = Rgb(0, 0, 0, 0.5f);

	Style.FontSizeBase = FontSize;
	Style.ScaleAllSizes(Scale);
	Style.FontScaleDpi = Scale;
	ImGui::GetStyle() = Style;
}

FColor FUiTheme::GetPartColor(int32 PartIndex)
{
	switch (PartIndex)
	{
		case 0:
			return FirstPartColor;
		case 1:
			return SecondPartColor;
		case 2:
			return ThirdPartColor;
		default:
			return FurtherPartColor;
	}
}

FColor FUiTheme::GetErrorColor()
{
	return ErrorColor;
}

FColor FUiTheme::GetWarningColor()
{
	return WarningColor;
}

FLinearColor FUiTheme::GetSelectionOutlineColor()
{
	// The colours of the user interface are written as they are in a style sheet. The renderer takes light.
	return FLinearColor(FSrgb::Decode(static_cast<float>(SelectionOutlineColor.R) / MaxChannel),
		FSrgb::Decode(static_cast<float>(SelectionOutlineColor.G) / MaxChannel),
		FSrgb::Decode(static_cast<float>(SelectionOutlineColor.B) / MaxChannel));
}

float FUiTheme::GetSelectionOutlineWidth()
{
	return SelectionOutlineWidth * ImGui::GetStyle().FontScaleDpi;
}

float FUiTheme::GetGizmoAxisLength()
{
	return GizmoAxisLength * ImGui::GetStyle().FontScaleDpi;
}

float FUiTheme::GetGizmoReach()
{
	return GizmoReach * ImGui::GetStyle().FontScaleDpi;
}

float FUiTheme::GetGizmoLineWidth()
{
	return GizmoLineWidth * ImGui::GetStyle().FontScaleDpi;
}

FColor FUiTheme::GetGizmoHighlightColor()
{
	return GizmoHighlightColor;
}

void FUiTheme::PushChosenButtonColors()
{
	ImGui::PushStyleColor(ImGuiCol_Button, Accent);
	ImGui::PushStyleColor(ImGuiCol_ButtonHovered, AccentHovered);
	ImGui::PushStyleColor(ImGuiCol_ButtonActive, Accent);
}

void FUiTheme::PopChosenButtonColors()
{
	constexpr int32 ChosenButtonColorCount = 3;
	ImGui::PopStyleColor(ChosenButtonColorCount);
}

FColor FUiTheme::GetOverlayColor()
{
	return OverlayColor;
}

void FUiTheme::PushHeadingColors()
{
	ImGui::PushStyleColor(ImGuiCol_Header, Raised);
	ImGui::PushStyleColor(ImGuiCol_HeaderHovered, Control);
	ImGui::PushStyleColor(ImGuiCol_HeaderActive, Control);
}

void FUiTheme::PopHeadingColors()
{
	constexpr int32 HeadingColorCount = 3;
	ImGui::PopStyleColor(HeadingColorCount);
}

float FUiTheme::GetContentTileSize()
{
	return ContentTileSize * ImGui::GetStyle().FontScaleDpi;
}

float FUiTheme::GetContentTreeWidth()
{
	return ContentTreeWidth * ImGui::GetStyle().FontScaleDpi;
}

float FUiTheme::GetContentBandHeight()
{
	return ContentBandHeight * ImGui::GetStyle().FontScaleDpi;
}

float FUiTheme::GetAssetPictureSize()
{
	return AssetPictureSize * ImGui::GetStyle().FontScaleDpi;
}

FColor FUiTheme::GetContentKindColor(const std::optional<EContentKind>& Kind)
{
	if (!Kind.has_value())
	{
		return FolderColor;
	}
	switch (*Kind)
	{
		case EContentKind::Model:
			return ModelColor;
		case EContentKind::Mesh:
			return MeshColor;
		case EContentKind::Picture:
			return PictureColor;
		case EContentKind::Environment:
			return EnvironmentColor;
		case EContentKind::Material:
			return MaterialColor;
		case EContentKind::Sound:
			return SoundColor;
		case EContentKind::Prefab:
			return PrefabColor;
		case EContentKind::Scene:
			return SceneColor;
		default:
			return FolderColor;
	}
}
