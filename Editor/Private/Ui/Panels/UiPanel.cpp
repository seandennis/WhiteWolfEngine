#include "Ui/Panels/UiPanel.h"

#include "Ui/UiFrame.h"
#include "Ui/UiItems.h"
#include "Ui/UiRectangle.h"

#include <format>

bool FUiPanel::Begin(FUiFrame& Frame, const char* Title, bool& bIsOpen, ImGuiWindowFlags Flags)
{
	// Each tab has a button that closes it, so the row of tabs needs no second one for the tab that is chosen.
	ImGuiWindowClass PanelClass;
	PanelClass.DockNodeFlagsOverrideSet = ImGuiDockNodeFlags_NoCloseButton;
	ImGui::SetNextWindowClass(&PanelClass);
	const bool bIsVisible = ImGui::Begin(Title, &bIsOpen, Flags);

	// After Begin, the item that was laid out last is the panel's tab, also when another tab of its row is chosen. It
	// lies outside what the panel shows, so it is named whole, not cut to the panel.
	if (ImGui::IsWindowDocked())
	{
		const ImVec2 TabMin = ImGui::GetItemRectMin();
		const ImVec2 TabMax = ImGui::GetItemRectMax();
		FUiRectangle Tab;
		Tab.Left = TabMin.x;
		Tab.Top = TabMin.y;
		Tab.Right = TabMax.x;
		Tab.Bottom = TabMax.y;
		Frame.Items.Add(std::format("Tab/{}", Title), Tab);
	}
	return bIsVisible;
}
