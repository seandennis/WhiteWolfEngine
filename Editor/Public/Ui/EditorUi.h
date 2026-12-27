#pragma once

#include "CoreMinimal.h"

#include "Ui/UiRectangle.h"
#include "Ui/UiStatistics.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>

class FEditor;
class FInputState;
class FRenderDevice;
class FRenderTarget;
class IClipboard;

/**
 * The editor's user interface: the menu bar and the panels through which a person works on the scene that an
 * FEditor holds.
 *
 * It is laid out for a surface and drawn onto it, and does not know about windows. The editor's executable gives it
 * the surface that its window shows and the input of that window. A test gives it a render target and an input state
 * that the test fills in, which is how the user interface is driven and looked at without a person or a window.
 *
 * Whatever the user interface does to the scene, it does by giving the editor a command (FEditor::ExecuteCommand):
 * the same commands that agents and tests give.
 *
 * How its panels are laid out, it has the editor remember (FEditor::SetUiLayout): where each is docked or floats and
 * how large it is, which tab of a row is in front, how wide the tree of the Content Browser is and which panels are
 * open. A user interface is laid out as the editor remembers that when it is created, and otherwise by default;
 * Window > Load Default Layout brings the default back. The editor remembers from one run to the next only if it
 * keeps its settings in a file.
 *
 * Create and use it on the main thread. The editor and the render device have to outlive it.
 */
class FEditorUi
{
private:
	struct FImplementation;

public:
	/** The smallest and largest scale of the user interface; see SetScale. */
	static constexpr float MinScale = 0.5f;
	static constexpr float MaxScale = 4.0f;

	/**
	 * How long after the layout of the panels was changed the editor is given it to remember, in seconds of the time
	 * that the frames are said to take: not at once, so that a panel which is dragged is not written to the file of
	 * the settings in every frame. A change that has not waited that long when the user interface is destroyed is
	 * remembered then.
	 */
	static constexpr double LayoutSaveSeconds = 5.0;

	/**
	 * Creates the user interface of an editor, laid out as the editor remembers its last one
	 * (FEditorSettings::GetUiLayout). A layout that cannot be taken, as one that was changed by hand, is logged as a
	 * warning, and the user interface is laid out by default.
	 *
	 * @param Device The graphics card that the user interface, and the scene in its viewport, are drawn with.
	 * @param OutError Receives the reason on failure.
	 * @return The user interface, or null if the graphics card could not create what drawing it needs.
	 */
	EDITOR_API static std::unique_ptr<FEditorUi> Create(FEditor& Editor, FRenderDevice& Device, std::string& OutError);

	/** Used by Create. Other code cannot call it, because it cannot name the implementation type. */
	explicit FEditorUi(std::unique_ptr<FImplementation> InImplementation);

	EDITOR_API ~FEditorUi();

	FEditorUi(const FEditorUi&) = delete;
	FEditorUi& operator=(const FEditorUi&) = delete;

	/**
	 * Advances the user interface by one frame and draws it: takes in what the user has done since the last frame,
	 * lets the menus and panels act on it, and draws them onto a surface, which they cover completely.
	 *
	 * @param Target The surface to draw onto. The user interface is laid out for its size.
	 * @param Input The keyboard and mouse of whatever shows Target, with positions in the pixels of Target.
	 * @param DeltaSeconds The time since the last frame, with which double clicks and key repeats are timed. A
	 * value of zero or less counts as a very short time.
	 * @param OutError Receives the reason on failure.
	 * @return True if the frame was drawn.
	 */
	EDITOR_API bool Draw(FRenderTarget& Target, const FInputState& Input, double DeltaSeconds, std::string& OutError);

	/**
	 * Makes everything in the user interface larger or smaller, from the next frame on. At 1, the scale it starts
	 * with, it is the size meant for a display of the usual pixel density; on a display that the user has set to
	 * another scale (FWindow::GetContentScale), that scale makes it look the same size there. A scale outside
	 * MinScale to MaxScale is taken as the nearest of the two, and one that is not a number as 1.
	 */
	EDITOR_API void SetScale(float NewScale);

	/** Returns the scale of the user interface. */
	EDITOR_API float GetScale() const;

	/**
	 * Gives the user interface the clipboard that it copies to and pastes from: the entities that are selected, with
	 * Ctrl+C and Ctrl+V, as the text of a document of entities (Entity.Copy), and what is selected in a text field.
	 * Whoever shows the user interface in a window gives it the clipboard of the system.
	 *
	 * @param Clipboard The clipboard, which has to outlive the user interface or be taken away again. Null, which is
	 * what a user interface begins with, for a clipboard of its own that it keeps in memory and that no other program
	 * sees: what was copied to another clipboard is not on it.
	 */
	EDITOR_API void SetClipboard(IClipboard* Clipboard);

	/**
	 * Returns where an item of the user interface was drawn in the last frame, or nothing if it was not drawn or
	 * is out of sight. Of an item that is partly out of sight, it is the part that can be seen: an item that is
	 * cut off by an edge is found ending at that edge, never beyond it. The items that tests and tools point the
	 * mouse at have names: "Viewport" is the picture of
	 * the scene, "Outliner/7" the row of the entity with the identifier 7, "Menu/File" a menu of the menu bar and
	 * "Menu/File/New Scene" an entry of that menu while it is open.
	 */
	EDITOR_API std::optional<FUiRectangle> FindItem(std::string_view Name) const;

	/**
	 * Has the window open, in the next frame, that asks which project to work on: the one that File > Open
	 * Project opens, with the projects that were opened last to choose from and a way to make a new one. The
	 * executable asks for it when it starts, because a game is made in a project. Does nothing while another
	 * window is open that has to be answered first, or while a game exists, which no project is opened during.
	 */
	EDITOR_API void AskForProject();

	/**
	 * Returns true if the last frame left the user in the middle of something that needs the mouse to itself and
	 * free to move without end, as steering the viewport's camera with a button held down does. Whoever shows the
	 * user interface in a window takes the mouse for that long (FWindow::CaptureMouse) and gives it back after.
	 */
	EDITOR_API bool WantsMouseCaptured() const;

	/**
	 * Returns how much of some of its work the user interface has done since it was made: what a test measures to
	 * know that work is done only where it is needed, as tiles that are laid out only while they are in sight.
	 */
	EDITOR_API const FUiStatistics& GetStatistics() const;

	/**
	 * Does in a frame in which the user interface is not drawn, as while its window is minimised, the work that goes on
	 * out of sight: the next of the files that were dropped on the Content Browser is imported, as in a frame that is
	 * drawn, unless a drop waits to be taken or input waits to be taken in, which are aimed at the picture that was
	 * shown last. Files dropped in the frame wait to be taken by the first frame that is drawn. The pictures of tiles,
	 * which nobody sees then, wait. A game that the viewport gave its keys and mouse to is let go of: every key and
	 * button of its input comes up (D-132). The frame counts as one without the keyboard: the first that is drawn with
	 * it afterwards looks at the content and at the files of the scripts again, as after a visit to another program
	 * (D-140).
	 *
	 * @param Input What the window's keyboard and mouse did since the last frame, of which only the drops of files
	 * are kept.
	 */
	EDITOR_API void WorkWhileHidden(const FInputState& Input);

private:
	std::unique_ptr<FImplementation> Implementation;
};
