#pragma once

#include "CoreMinimal.h"

class FEditor;
struct FUiWorkspace;

/**
 * How the user interface is laid out, remembered from one run of the editor to the next (D-111): where each panel is
 * docked or floats and how large it is, which tab of a row is in front, how wide the tree of the Content Browser is,
 * and which panels are open.
 *
 * Dear ImGui writes what it knows of that as its settings, to which a section of the editor's own adds the panels
 * that are open, and takes all of it back when a user interface is made. The text of those settings, sealed
 * (FUiLayoutText), is what the editor remembers (FEditor::SetUiLayout): in a file only if the editor keeps its
 * settings in one, so a test, an agent's session and a screenshot begin with the default layout whoever runs them.
 */
class FUiLayout
{
public:
	/**
	 * Has Dear ImGui, in the context that is current and has just been created, write and read which panels of a
	 * workspace are open with its settings, and lays the user interface out as the editor remembers it, if the editor
	 * remembers a layout that can be taken: the workspace then wants no default layout. A layout that cannot be taken
	 * is logged as a warning, and the user interface begins with its default layout.
	 *
	 * @param Workspace The workspace, which has to stay where it is for as long as the context exists.
	 */
	void Attach(const FEditor& Editor, FUiWorkspace& Workspace);

	/**
	 * Called in a frame that has put the panels where the default layout has them, before they are laid out: the
	 * frame's EndPanels then brings in front what that layout has in front, as the first frame of a layout that was
	 * taken from the editor does.
	 */
	void NoteNewLayout();

	/**
	 * Called in every frame once its panels are laid out. In the first frame of a layout that was taken from the
	 * editor, and in a frame that built the default layout (NoteNewLayout), it brings in front, of the panels that
	 * share a row of tabs, the one that the layout has there: Dear ImGui shows the panel of a row that had the keyboard
	 * last, which a panel takes when it first appears and keeps when the panels are put elsewhere, so that without
	 * this the panel in front would be the one that is laid out last, or the one that the user was in. The last of the
	 * panels in front has the keyboard then, unless a window that has to be answered has it.
	 */
	void EndPanels();

	/**
	 * Called at the end of every frame that was laid out. Has the editor remember the layout once it has been another
	 * for FEditorUi::LayoutSaveSeconds: that long after Dear ImGui's settings changed, or a panel was opened or closed.
	 */
	void EndFrame(FEditor& Editor, const FUiWorkspace& Workspace);

	/**
	 * Called before the context is destroyed. Has the editor remember the layout as it is left, also what changed too
	 * short a time ago and what Dear ImGui does not take for a change, as another tab in front. A user interface of
	 * which no frame was laid out has no layout to remember.
	 */
	void Finish(FEditor& Editor) const;

private:
	/** The panels that were open at the end of the last frame, a bit for each. */
	uint32 OpenPanels = 0;

	/** True once a frame was laid out. */
	bool bWasLaidOut = false;

	/**
	 * True from when the panels were put where a layout has them, one taken from the editor or the default one, until
	 * a frame has laid them out.
	 */
	bool bHasTabsToBringInFront = false;
};
