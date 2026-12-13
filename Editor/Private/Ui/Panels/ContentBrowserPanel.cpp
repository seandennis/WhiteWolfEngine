#include "Ui/Panels/ContentBrowserPanel.h"

#include "Ui/ImGuiLibrary.h"
#include "Ui/Panels/UiPanel.h"
#include "Ui/UiFrame.h"
#include "Ui/UiWorkspace.h"

void FContentBrowserPanel::Draw(FUiFrame& Frame)
{
	// What was dropped and imported is selected, and what a window made is gone to, in the frame it was made in, also
	// while the panel is closed or behind another: it is there when the panel is next shown, and a request left for
	// later would act on what the user did since. The Content Drawer, which is asked before the panel, has gone to
	// what was made while it is open, and the panel then finds nothing to go to.
	Browser.SelectImported(Frame);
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
