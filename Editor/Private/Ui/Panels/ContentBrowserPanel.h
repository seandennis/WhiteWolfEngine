#pragma once

#include "CoreMinimal.h"

#include "Ui/ContentBrowser.h"

struct FUiFrame;

/**
 * The panel that shows the content of the project: its folders, and the models, pictures, environments, materials
 * and scenes in them, and what the engine has built in (FContentBrowser). It is docked below the viewport in the
 * default layout, in front of the Output Log. What a window made in the content is gone to in the frame it was made
 * in, also while the panel is closed or behind another panel, which then shows it when it is next shown.
 */
class FContentBrowserPanel
{
public:
	/** What the panel is called on its tab. Dear ImGui also knows the panel by this. */
	static constexpr const char* Title = "Content Browser";

	/** Lays the panel out, and does what the user asked for in it. */
	void Draw(FUiFrame& Frame);

private:
	FContentBrowser Browser{"ContentBrowser"};
};
