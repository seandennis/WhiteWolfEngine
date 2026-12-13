#include "Ui/UiKeys.h"

#include "Ui/ImGuiLibrary.h"

#include <initializer_list>

void FUiKeys::KeepSceneKeys()
{
	// A route for the window that has the keyboard is given a key before the menu bar's route, which is for wherever
	// the keyboard is (ImGuiInputFlags_RouteGlobal).
	for (const ImGuiKeyChord Keys : {ImGuiKeyChord(ImGuiKey_Delete),
			 ImGuiKeyChord(ImGuiKey_F2),
			 ImGuiKeyChord(ImGuiMod_Ctrl | ImGuiKey_D),
			 ImGuiKeyChord(ImGuiMod_Ctrl | ImGuiKey_C),
			 ImGuiKeyChord(ImGuiMod_Ctrl | ImGuiKey_V)})
	{
		static_cast<void>(ImGui::Shortcut(Keys, ImGuiInputFlags_RouteFocused));
	}
}
