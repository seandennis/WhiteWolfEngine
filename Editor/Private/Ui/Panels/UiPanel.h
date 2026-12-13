#pragma once

#include "CoreMinimal.h"

#include "Ui/ImGuiLibrary.h"

#include <string_view>

struct FUiFrame;

/**
 * What the windows that are docked into the main window as tabs have in common: the editor's panels, and the editors of
 * single assets.
 */
class FUiPanel
{
public:
	/**
	 * Begins a panel. What the panel shows follows if this returns true, and ImGui::End follows in either case.
	 *
	 * While the panel is docked, its tab is an item named "Tab/<Title>", whether the panel is the chosen tab or not:
	 * what a click brings to the front. The button on the tab that closes the panel is "Tab/<Title>/Close".
	 *
	 * @param Title What the panel is called on its tab. Dear ImGui also knows the panel by this.
	 * @param bIsOpen Set to false when the user closes the panel, with the button on its tab or a click of the middle
	 *        button on the tab.
	 * @return True if the panel can be seen: it is the chosen tab where it is docked.
	 */
	static bool Begin(FUiFrame& Frame, const char* Title, bool& bIsOpen, ImGuiWindowFlags Flags = 0);

	/**
	 * Begins a window that is docked as a panel is, whose tab is named apart from what Dear ImGui knows the window by,
	 * as the tab of an asset is: what follows is as for a panel.
	 *
	 * @param WindowName What Dear ImGui knows the window by, which begins with what its tab is called.
	 * @param TabItemName What the tab is named as an item while the window is docked. The button on the tab that closes
	 *        the window is "<TabItemName>/Close".
	 * @param bIsOpen Set to false when the user closes the window, with the button on its tab or a click of the middle
	 *        button on the tab.
	 * @return True if the window can be seen: it is the chosen tab where it is docked.
	 */
	static bool Begin(FUiFrame& Frame,
		const char* WindowName,
		std::string_view TabItemName,
		bool& bIsOpen,
		ImGuiWindowFlags Flags = 0);
};
