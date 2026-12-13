#include "Ui/Panels/UiPanel.h"

#include "Ui/UiFrame.h"
#include "Ui/UiItems.h"
#include "Ui/UiRectangle.h"

#include <format>
#include <string>

bool FUiPanel::Begin(FUiFrame& Frame, const char* Title, bool& bIsOpen, ImGuiWindowFlags Flags)
{
	return Begin(Frame, Title, std::format("Tab/{}", Title), bIsOpen, Flags);
}

bool FUiPanel::Begin(
	FUiFrame& Frame, const char* WindowName, std::string_view TabItemName, bool& bIsOpen, ImGuiWindowFlags Flags)
{
	// Each tab has a button that closes it, so the row of tabs needs no second one for the tab that is chosen.
	ImGuiWindowClass PanelClass;
	PanelClass.DockNodeFlagsOverrideSet = ImGuiDockNodeFlags_NoCloseButton;
	ImGui::SetNextWindowClass(&PanelClass);
	const bool bIsVisible = ImGui::Begin(WindowName, &bIsOpen, Flags);

	// After Begin, the item that was laid out last is the window's tab, also when another tab of its row is chosen. It
	// lies outside what the window shows, so it is named whole, not cut to the window.
	if (ImGui::IsWindowDocked())
	{
		const ImVec2 TabMin = ImGui::GetItemRectMin();
		const ImVec2 TabMax = ImGui::GetItemRectMax();
		FUiRectangle Tab;
		Tab.Left = TabMin.x;
		Tab.Top = TabMin.y;
		Tab.Right = TabMax.x;
		Tab.Bottom = TabMax.y;
		Frame.Items.Add(std::string(TabItemName), Tab);

		// The button that closes the window is where the library lays it out: a square as high as the letters at the
		// end of the tab, the padding of a frame in from the tab's right and top edges. The library shows it on the
		// chosen tab, and on another once the mouse is on that tab, and it has no way to ask where. The library would
		// keep the square inside a tab that is narrower than the square with its padding, but no tab is: a tab has room
		// for its name, its button and a padding on each side, and is shrunk no narrower than the style allows
		// (TabMinWidthShrink).
		const ImGuiStyle& Style = ImGui::GetStyle();
		const float ButtonSize = ImGui::GetFontSize();
		FUiRectangle Close;
		Close.Left = TabMax.x - Style.FramePadding.x - ButtonSize;
		Close.Top = TabMin.y + Style.FramePadding.y;
		Close.Right = Close.Left + ButtonSize;
		Close.Bottom = Close.Top + ButtonSize;
		Frame.Items.Add(std::format("{}/Close", TabItemName), Close);
	}
	return bIsVisible;
}
