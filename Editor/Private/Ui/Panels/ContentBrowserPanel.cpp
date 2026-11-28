#include "Ui/Panels/ContentBrowserPanel.h"

#include "Ui/ImGuiLibrary.h"
#include "Ui/Panels/UiPanel.h"
#include "Ui/UiFrame.h"
#include "Ui/UiWorkspace.h"

void FContentBrowserPanel::Draw(FUiFrame& Frame)
{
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
