#include "Ui/Panels/ContentBrowserPanel.h"

#include "Ui/ImGuiLibrary.h"
#include "Ui/Panels/UiPanel.h"
#include "Ui/UiFrame.h"
#include "Ui/UiWorkspace.h"

void FContentBrowserPanel::Draw(FUiFrame& Frame)
{
	// What a window made is gone to, and what was dropped and imported is selected, in the frame it was made in, also
	// while the panel is closed or behind another: it is there when the panel is next shown, and a request left for
	// later would act on what the user did since.
	Browser.TakeMadeContent(Frame);
	// The default layout has the tree of the view as wide as it is to begin with, however wide the user dragged it.
	if (Frame.bHasNewDefaultLayout)
	{
		Browser.ResetTreeWidth();
	}
	if (!Frame.Workspace.bShowContentBrowser)
	{
		return;
	}

	if (FUiPanel::Begin(Frame, Title, Frame.Workspace.bShowContentBrowser))
	{
		Browser.Draw(Frame);
	}
	ImGui::End();
}
