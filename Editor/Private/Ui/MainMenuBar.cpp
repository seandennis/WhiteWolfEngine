#include "Ui/MainMenuBar.h"

#include "Assets/EditedAssets.h"
#include "Commands/CommandResult.h"
#include "Core/EngineVersion.h"
#include "Editor.h"
#include "Play/PlayState.h"
#include "Scripts/ScriptBuild.h"
#include "Scripts/ScriptsState.h"
#include "Ui/Dialogs/UiDialog.h"
#include "Ui/ImGuiLibrary.h"
#include "Ui/UiCommands.h"
#include "Ui/UiFrame.h"
#include "Ui/UiItems.h"
#include "Ui/UiPlayAction.h"
#include "Ui/UiRequests.h"
#include "Ui/UiWorkspace.h"
#include "Viewport/GizmoMode.h"
#include "Viewport/GizmoSettings.h"

#include <format>
#include <string>
#include <utility>
#include <vector>

namespace
{
	constexpr const char* AboutWindowTitle = "About White Wolf Engine";

	/**
	 * Opens a menu of the menu bar, and gives its title the name "Menu/<Label>".
	 *
	 * @return True if the menu is open: its entries follow, and then ImGui::EndMenu.
	 */
	bool BeginNamedMenu(FUiFrame& Frame, const char* Label)
	{
		// The title is as wide as its text and the spacing around it, and as high as the bar.
		const ImVec2 TitleCorner = ImGui::GetCursorScreenPos();
		FUiRectangle Title;
		Title.Left = TitleCorner.x;
		Title.Top = TitleCorner.y;
		Title.Right = TitleCorner.x + ImGui::CalcTextSize(Label).x + ImGui::GetStyle().ItemSpacing.x;
		Title.Bottom = TitleCorner.y + ImGui::GetFrameHeight();
		Frame.Items.Add(std::format("Menu/{}", Label), Title);

		return ImGui::BeginMenu(Label);
	}

	/**
	 * Lays out an entry of the menu that is open, and gives it the name "Menu/<Menu>/<Label>".
	 *
	 * @param Shortcut The keys that do the same, as the entry shows them; null if there are none.
	 * @return True if the entry was chosen.
	 */
	bool MenuEntry(FUiFrame& Frame, const char* Menu, const char* Label, const char* Shortcut, bool bIsEnabled = true)
	{
		const bool bWasChosen = ImGui::MenuItem(Label, Shortcut, false, bIsEnabled);
		Frame.Items.NameLastItem(std::format("Menu/{}/{}", Menu, Label));
		return bWasChosen;
	}

	/** Like MenuEntry, for an entry with a tick that says whether something is on; choosing it flips that. */
	void MenuToggle(FUiFrame& Frame, const char* Menu, const char* Label, bool& bIsOn)
	{
		ImGui::MenuItem(Label, nullptr, &bIsOn);
		Frame.Items.NameLastItem(std::format("Menu/{}/{}", Menu, Label));
	}

	/**
	 * Like MenuEntry, for one of several entries of which one is in force, and has a tick that says so.
	 *
	 * @return True if the entry was chosen.
	 */
	bool MenuChoice(FUiFrame& Frame,
		const char* Menu,
		const char* Label,
		const char* Shortcut,
		bool bIsInForce,
		bool bIsEnabled = true)
	{
		const bool bWasChosen = ImGui::MenuItem(Label, Shortcut, bIsInForce, bIsEnabled);
		Frame.Items.NameLastItem(std::format("Menu/{}/{}", Menu, Label));
		return bWasChosen;
	}

	/** Returns true if the keys of a shortcut were pressed and nothing that takes the keyboard for itself has it. */
	bool IsShortcutPressed(ImGuiKeyChord Keys)
	{
		return ImGui::Shortcut(Keys, ImGuiInputFlags_RouteGlobal);
	}

	/**
	 * Returns true if a text field has the keyboard for its text, or is given it in this frame.
	 *
	 * Dear ImGui gives a shortcut to whoever asked for it in the frame before, and a text field asks for the keys of
	 * its own only from the frame after the one in which it got the keyboard. So in the first two frames of a field,
	 * the keys that it has a meaning for are still given to the menu bar, while the user sees a field with its text
	 * selected. In the second of the two the library says that a field wants text. In the first it knows only that
	 * something is given the keyboard without the mouse, as F2 gives it to the field that renames: a click gives it
	 * in the frame of the click, and the library takes in no key that comes after a mouse button in the same frame.
	 */
	bool IsTextFieldTakingKeyboard()
	{
		return ImGui::GetIO().WantTextInput || GImGui->NavActivateId != 0;
	}

	/** Sets what dragging the gizmo of the viewport does. */
	void SetGizmoMode(FEditor& Editor, EGizmoMode Mode)
	{
		FGizmoSettings Settings = Editor.GetGizmoSettings();
		Settings.Mode = Mode;
		Editor.SetGizmoSettings(Settings);
	}

	/**
	 * Carries out the keys of the viewport that are single letters: F to bring the camera to what is selected, and
	 * those that set what dragging the gizmo does: W to move, E to turn, R to size, and Space for the next of the
	 * three.
	 */
	void CarryOutViewportShortcuts(FUiFrame& Frame)
	{
		// The keys are asked for in every frame, also in those in which a mouse button keeps them from doing
		// anything. Dear ImGui gives a key to whoever asked for it in the frame before: a frame without the question
		// would cost the key that goes down in the first frame after it, the one in which the button comes up.
		const bool bWantsFocus = IsShortcutPressed(ImGuiKey_F);
		const bool bWantsMove = IsShortcutPressed(ImGuiKey_W);
		const bool bWantsRotate = IsShortcutPressed(ImGuiKey_E);
		const bool bWantsScale = IsShortcutPressed(ImGuiKey_R);

		// Space also presses the button that the keyboard has been taken to. While the mark of that is shown, the
		// key is the button's, and is not asked for at all: asking would take it from the button. A field that is
		// given the keyboard without a click leaves the mark as it found it (FUiKeyboardFocus), so that Space is the
		// gizmo's again once the field is done with, unless the user showed the mark before.
		const bool bWantsNext = !ImGui::GetIO().NavVisible && IsShortcutPressed(ImGuiKey_Space);

		// While a mouse button is held, these keys are the camera's: W and E fly it, and the others are best left
		// alone until the hand is free again. A camera that went somewhere else in the middle of a drag of the
		// gizmo would leave the drag measuring from where the camera was.
		if (ImGui::IsAnyMouseDown())
		{
			return;
		}

		// While the viewport gives the game its keys, they are the game's.
		if (Frame.bIsGameFedFromViewport)
		{
			return;
		}

		// A letter that comes as a text field opens is meant for the field. The library keeps a letter from a
		// shortcut only once the field has the keyboard, which is a frame later.
		if (IsTextFieldTakingKeyboard())
		{
			return;
		}

		FEditor& Editor = Frame.Editor;
		if (bWantsFocus)
		{
			FUiCommands::FocusSelection(Editor);
		}
		if (bWantsMove)
		{
			SetGizmoMode(Editor, EGizmoMode::Translate);
		}
		if (bWantsRotate)
		{
			SetGizmoMode(Editor, EGizmoMode::Rotate);
		}
		if (bWantsScale)
		{
			SetGizmoMode(Editor, EGizmoMode::Scale);
		}
		if (bWantsNext)
		{
			SetGizmoMode(Editor, FGizmoSettings::GetNextMode(Editor.GetGizmoSettings().Mode));
		}
	}

	/**
	 * Does what the user asked of the game, if the state of the game allows it now: a request of the toolbar from
	 * the frame before may have been overtaken by a key or an entry of a menu.
	 */
	void CarryOutPlayAction(FEditor& Editor, EUiPlayAction Action)
	{
		const EPlayState State = Editor.GetPlayState();
		switch (Action)
		{
			case EUiPlayAction::Start:
				if (State == EPlayState::Stopped)
				{
					FUiCommands::StartPlay(Editor);
				}
				break;
			case EUiPlayAction::Pause:
				if (State == EPlayState::Playing)
				{
					FUiCommands::PausePlay(Editor);
				}
				break;
			case EUiPlayAction::Resume:
				if (State == EPlayState::Paused)
				{
					FUiCommands::ResumePlay(Editor);
				}
				break;
			case EUiPlayAction::StepFrame:
				if (State == EPlayState::Paused)
				{
					FUiCommands::StepPlay(Editor, 1);
				}
				break;
			case EUiPlayAction::Stop:
				if (State != EPlayState::Stopped)
				{
					FUiCommands::StopPlay(Editor);
				}
				break;
			default:
				break;
		}
	}

	/**
	 * Returns true if Escape can close the Content Drawer or stop the game: nothing else takes it in this frame. Dear
	 * ImGui closes a menu or a list with Escape, lets go of an item that is held, as the picture of the viewport is
	 * while the camera flies or the gizmo is dragged, and takes the keyboard from the tabs of the panels, but only
	 * while nobody has asked for the key: once a shortcut asks for it, the key is the shortcut's from the next frame
	 * on. So the key is asked for only in a frame that begins with none of those to be done. A text field that is given
	 * the keyboard in this frame is not held yet, and the Escape that comes with it is meant to end its typing all the
	 * same. The mark of the keyboard is no reason to wait: it needs Escape only to be hidden, and waiting for it would
	 * cost a user who showed it with the arrow keys a press of Escape that seems to do nothing.
	 */
	bool IsEscapeFree()
	{
		const bool bIsListOpen = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
		const bool bIsItemHeld = ImGui::GetActiveID() != 0;
		return !bIsListOpen && !bIsItemHeld && !IsTextFieldTakingKeyboard() && GImGui->NavLayer == ImGuiNavLayer_Main;
	}

	/**
	 * Carries out Alt+P, which plays the game, or lets a paused game go on. It is taken before the other shortcuts,
	 * which then see the game as the rest of the frame does.
	 */
	void CarryOutPlayShortcut(FUiFrame& Frame)
	{
		FEditor& Editor = Frame.Editor;

		// Asked for in every frame, as the keys of the viewport are: a key goes to whoever asked for it the frame
		// before. While a mouse button is held, the hand is busy with something else, and a letter that comes as a
		// text field opens is meant for the field.
		const bool bWantsPlay = IsShortcutPressed(ImGuiMod_Alt | ImGuiKey_P);
		if (bWantsPlay && !ImGui::IsAnyMouseDown() && !IsTextFieldTakingKeyboard())
		{
			CarryOutPlayAction(
				Editor, Editor.GetPlayState() == EPlayState::Paused ? EUiPlayAction::Resume : EUiPlayAction::Start);
		}
	}

	/**
	 * Carries out Escape, which closes the Content Drawer while it is open, and otherwise stops the game. Like the key
	 * of the game, it is taken before the other shortcuts.
	 */
	void CarryOutEscape(FUiFrame& Frame)
	{
		FEditor& Editor = Frame.Editor;

		// Escape, like Space while the keyboard's mark is shown, is not asked for in every frame, so that it closes,
		// cancels and takes away whatever it always did, and does this only when there is nothing of that to do.
		const bool bHasUseForEscape = Frame.bIsContentDrawerOpen || Editor.IsPlaying();
		if (!bHasUseForEscape || !IsEscapeFree() || !IsShortcutPressed(ImGuiKey_Escape))
		{
			return;
		}

		// One press does one thing. The drawer, which the user has in front, goes first, and a game plays on behind it
		// until the next press.
		if (Frame.bIsContentDrawerOpen)
		{
			Frame.Requests.bToggleContentDrawer = true;
		}
		else
		{
			CarryOutPlayAction(Editor, EUiPlayAction::Stop);
		}
	}

	/**
	 * Returns true if a build of the scripts can be begun: the project has scripts, as was found last, which no editor
	 * without a project has, and no build runs. A game does not matter: what was built waits for it to stop.
	 */
	bool CanBuildScripts(const FEditor& Editor)
	{
		const FScriptBuild* const Build = Editor.GetScriptBuild();
		const bool bIsBuilding = Build != nullptr && Build->IsRunning();
		return Editor.GetScriptsState().bHasSources && !bIsBuilding;
	}

	/** Asks the outliner to let the user type a new name for the entity that was selected last. */
	void RenameSelection(FUiFrame& Frame)
	{
		const std::vector<int64> Selection = Frame.Editor.GetSelection();
		if (!Selection.empty())
		{
			Frame.Requests.EntityToRename = Selection.back();
		}
	}
}

void FMainMenuBar::Draw(FUiFrame& Frame)
{
	if (ImGui::BeginMainMenuBar())
	{
		// While a window is open that has to be answered first, the shortcuts must not change the scene behind it.
		const bool bIsBlocked = ImGui::GetTopMostPopupModal() != nullptr;
		if (!bIsBlocked)
		{
			// The game begins, pauses or stops first, as its keys and what the toolbar asked in the frame before say,
			// so that everything after it sees the game as the rest of the frame does: a window that acts on the scene
			// being edited, its file or the project must not open in the frame in which a game begins.
			CarryOutPlayShortcut(Frame);
			CarryOutEscape(Frame);
			if (Frame.Requests.PlayAction.has_value())
			{
				CarryOutPlayAction(Frame.Editor, *Frame.Requests.PlayAction);
			}

			// While a game plays, the scene being edited, its file and the project wait unchanged: the keys that would
			// act on them are still asked for, and what they ask is not done.
			const bool bIsPlaying = Frame.Editor.IsPlaying();
			if (IsShortcutPressed(ImGuiMod_Ctrl | ImGuiKey_N) && !bIsPlaying)
			{
				FUiCommands::NewScene(Frame.Editor);
			}
			if (IsShortcutPressed(ImGuiMod_Ctrl | ImGuiKey_O) && !bIsPlaying)
			{
				OpenSceneDialog.Open(Frame.Editor);
			}
			if (IsShortcutPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S) && !bIsPlaying)
			{
				SaveSceneDialog.Open(Frame.Editor);
			}
			// What another part of the user interface asked for, such as the toolbar's button, is done here too.
			// Ctrl+S saves the asset that the Save of its tab asked for with the rest, so that its file is not written
			// twice. Nothing is saved while a game plays (D-083): the tab's button cannot be pressed then, and a
			// request from the frame before a game began is dropped.
			const bool bWantsSave = IsShortcutPressed(ImGuiMod_Ctrl | ImGuiKey_S) || Frame.Requests.bSave;
			if (bWantsSave && !bIsPlaying)
			{
				Save(Frame);
			}
			else if (Frame.Requests.AssetToSave.has_value() && !bIsPlaying)
			{
				SaveAsset(Frame, *Frame.Requests.AssetToSave);
			}
			// A text field that is being typed into keeps the keys that it has a meaning for: Ctrl+Z and Ctrl+Y for
			// what was typed, Ctrl+C and Ctrl+V for its text, and Delete. They are what is pressed straight after a
			// field opens, to copy the name that it shows, to paste one or to clear it: in the frames in which the
			// library still gives them to the menu bar, they are lost, and not turned on the scene.
			const bool bIsFieldTakingKeyboard = IsTextFieldTakingKeyboard();

			// While the viewport gives the game its keys, they are the game's: of the menu bar's keys only Escape and
			// Alt+P, which stop and play the game, are carried out. The others are still asked for in every frame, as a
			// key goes to whoever asked for it in the frame before, and what they ask is thrown away (D-132).
			const bool bIsGameFed = Frame.bIsGameFedFromViewport;
			if (IsShortcutPressed(ImGuiMod_Ctrl | ImGuiKey_Z) && !bIsFieldTakingKeyboard && !bIsGameFed)
			{
				FUiCommands::Undo(Frame.Editor);
			}
			const bool bWantsRedo = IsShortcutPressed(ImGuiMod_Ctrl | ImGuiKey_Y) ||
				IsShortcutPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z);
			if (bWantsRedo && !bIsFieldTakingKeyboard && !bIsGameFed)
			{
				FUiCommands::Redo(Frame.Editor);
			}
			if (IsShortcutPressed(ImGuiMod_Ctrl | ImGuiKey_C) && !bIsFieldTakingKeyboard && !bIsGameFed)
			{
				FUiCommands::CopyEntitiesToClipboard(Frame.Editor, Frame.Clipboard, Frame.Editor.GetSelection());
			}
			if (IsShortcutPressed(ImGuiMod_Ctrl | ImGuiKey_V) && !bIsFieldTakingKeyboard && !bIsGameFed)
			{
				FUiCommands::PasteEntitiesFromClipboard(Frame.Editor, Frame.Clipboard);
			}
			if (IsShortcutPressed(ImGuiMod_Ctrl | ImGuiKey_D) && !bIsGameFed)
			{
				FUiCommands::DuplicateEntities(Frame.Editor, Frame.Editor.GetSelection());
			}
			if (IsShortcutPressed(ImGuiKey_Delete) && !bIsFieldTakingKeyboard && !bIsGameFed)
			{
				FUiCommands::DeleteEntities(Frame.Editor, Frame.Editor.GetSelection());
			}
			if (IsShortcutPressed(ImGuiKey_F2) && !bIsGameFed)
			{
				RenameSelection(Frame);
			}
			CarryOutViewportShortcuts(Frame);

			// Ctrl+Space opens the Content Drawer, or closes it, which the drawer does when it is laid out. Not while a
			// mouse button is held: what the hand is in the middle of, as a drag of the gizmo, would lose the keyboard
			// to the drawer. The question comes first, so that the key is asked for in every frame.
			if (IsShortcutPressed(ImGuiMod_Ctrl | ImGuiKey_Space) && !ImGui::IsAnyMouseDown() && !bIsGameFed)
			{
				Frame.Requests.bToggleContentDrawer = true;
			}

			// Builds the scripts, also while a game plays and while a mouse button is held: a build changes nothing
			// that is seen or held, and what it made is loaded by FEditor::Update, which waits for a game to stop and
			// for an open step of the history to end.
			if (IsShortcutPressed(ImGuiMod_Ctrl | ImGuiMod_Alt | ImGuiKey_F11) && !bIsGameFed &&
				CanBuildScripts(Frame.Editor))
			{
				FUiCommands::BuildScripts(Frame.Editor);
			}

			// A scene that the Content Browser asked for in the frame before. One that cannot be opened is asked for
			// in the window for it, which says why.
			if (Frame.Requests.SceneToOpen.has_value() && !bIsPlaying)
			{
				const FCommandResult Result = FUiCommands::OpenScene(Frame.Editor, *Frame.Requests.SceneToOpen);
				if (!Result.HasSucceeded())
				{
					OpenSceneDialog.Open(Frame.Editor, *Frame.Requests.SceneToOpen, Result.GetError());
				}
			}

			// The windows for projects are also asked for from outside the menu bar: the first when the editor
			// starts, and never while a game exists, during which no project is opened; the second by the first, for
			// someone who has no project to open yet.
			if (Frame.Requests.bOpenProject && !bIsPlaying)
			{
				OpenProjectDialog.Open(Frame.Editor);
			}
			if (Frame.Requests.bNewProject)
			{
				NewProjectDialog.Open(Frame.Editor);
			}

			// What the Content Browser asked to make in a folder of the project, also while a game plays: files and
			// folders of the content are nothing that the game has.
			if (Frame.Requests.ImportFolder.has_value())
			{
				ImportDialog.Open(*Frame.Requests.ImportFolder);
			}
			if (Frame.Requests.NewFolderParent.has_value())
			{
				NewFolderDialog.Open(Frame.Editor, *Frame.Requests.NewFolderParent);
			}
			if (Frame.Requests.NewMaterialFolder.has_value())
			{
				NewMaterialDialog.OpenInFolder(Frame.Editor, *Frame.Requests.NewMaterialFolder);
			}
			// What the outliner asked to make a prefab of, but not while a game exists: a prefab is made of the scene
			// being edited, which waits unchanged until the game stops, and the game may have begun in this frame.
			if (Frame.Requests.EntityToMakePrefabOf.has_value() && !bIsPlaying)
			{
				CreatePrefabDialog.Open(Frame.Editor, *Frame.Requests.EntityToMakePrefabOf);
			}
		}

		DrawFileMenu(Frame);
		DrawEditMenu(Frame);
		DrawWindowMenu(Frame);
		DrawToolsMenu(Frame);
		DrawBuildMenu(Frame);
		DrawHelpMenu(Frame);
		ImGui::EndMainMenuBar();
	}
	// A request that came while a window had to be answered is dropped with it, not kept for later.
	Frame.Requests.bSave = false;
	Frame.Requests.bOpenProject = false;
	Frame.Requests.bNewProject = false;
	Frame.Requests.PlayAction.reset();
	Frame.Requests.SceneToOpen.reset();
	Frame.Requests.AssetToSave.reset();
	Frame.Requests.ImportFolder.reset();
	Frame.Requests.NewFolderParent.reset();
	Frame.Requests.NewMaterialFolder.reset();
	Frame.Requests.EntityToMakePrefabOf.reset();

	DrawAboutWindow(Frame);
	OpenProjectDialog.Draw(Frame);
	NewProjectDialog.Draw(Frame);
	// The scene is saved once the user has read what could not be: one window to answer at a time, and a material
	// that cannot be written does not keep the scene from being saved. The window that the Save of an asset's tab
	// opened leads to nothing more: that Save is of the asset alone.
	if (NotSavedDialog.Draw(Frame) && bSavesSceneAfterNotSaved)
	{
		SaveScene(Frame);
	}
	SaveSceneDialog.Draw(Frame);
	OpenSceneDialog.Draw(Frame);
	NewMaterialDialog.Draw(Frame);
	CreatePrefabDialog.Draw(Frame);
	NewFolderDialog.Draw(Frame);
	ImportDialog.Draw(Frame);
	PluginsDialog.Draw(Frame);
	NewScriptDialog.Draw(Frame);
}

void FMainMenuBar::Save(FUiFrame& Frame)
{
	// The materials first, and the scene that may refer to them after them.
	std::vector<std::string> Problems;
	for (const std::string& AssetPath : Frame.Editor.GetEditedAssets().GetUnsaved())
	{
		const FCommandResult Result = FUiCommands::SaveAsset(Frame.Editor, AssetPath);
		if (!Result.HasSucceeded())
		{
			Problems.push_back(Result.GetError());
		}
	}

	// What could not be written must not look saved: the user is told at once, and the scene is saved after that.
	if (!Problems.empty())
	{
		bSavesSceneAfterNotSaved = true;
		NotSavedDialog.Open(std::move(Problems));
		return;
	}
	SaveScene(Frame);
}

void FMainMenuBar::SaveAsset(FUiFrame& Frame, const std::string& AssetPath)
{
	const FCommandResult Result = FUiCommands::SaveAsset(Frame.Editor, AssetPath);
	if (!Result.HasSucceeded())
	{
		bSavesSceneAfterNotSaved = false;
		NotSavedDialog.Open({Result.GetError()});
	}
}

void FMainMenuBar::SaveScene(FUiFrame& Frame)
{
	if (Frame.Editor.GetScenePath().empty())
	{
		SaveSceneDialog.Open(Frame.Editor);
		return;
	}

	// A scene that cannot be saved must not look saved: the user is told, and asked for another place.
	const FCommandResult Result = FUiCommands::SaveScene(Frame.Editor);
	if (!Result.HasSucceeded())
	{
		SaveSceneDialog.Open(Frame.Editor, Result.GetError());
	}
}

void FMainMenuBar::DrawFileMenu(FUiFrame& Frame)
{
	if (!BeginNamedMenu(Frame, "File"))
	{
		return;
	}

	// What acts on the scene being edited as a whole, its file or the project waits until a game stops.
	const bool bIsEditing = !Frame.Editor.IsPlaying();
	if (MenuEntry(Frame, "File", "New Project...", nullptr, bIsEditing))
	{
		NewProjectDialog.Open(Frame.Editor);
	}
	if (MenuEntry(Frame, "File", "Open Project...", nullptr, bIsEditing))
	{
		OpenProjectDialog.Open(Frame.Editor);
	}
	ImGui::Separator();
	if (MenuEntry(Frame, "File", "New Scene", "Ctrl+N", bIsEditing))
	{
		FUiCommands::NewScene(Frame.Editor);
	}
	if (MenuEntry(Frame, "File", "Open Scene...", "Ctrl+O", bIsEditing))
	{
		OpenSceneDialog.Open(Frame.Editor);
	}
	ImGui::Separator();
	if (MenuEntry(Frame, "File", "Save", "Ctrl+S", bIsEditing))
	{
		Save(Frame);
	}
	if (MenuEntry(Frame, "File", "Save Scene As...", "Ctrl+Shift+S", bIsEditing))
	{
		SaveSceneDialog.Open(Frame.Editor);
	}
	ImGui::Separator();
	// Assets belong to a project.
	if (MenuEntry(Frame, "File", "New Material...", nullptr, Frame.Editor.GetProject() != nullptr))
	{
		NewMaterialDialog.Open(Frame.Editor);
	}
	ImGui::EndMenu();
}

void FMainMenuBar::DrawEditMenu(FUiFrame& Frame)
{
	if (!BeginNamedMenu(Frame, "Edit"))
	{
		bIsEditMenuOpen = false;
		return;
	}

	// Whether there is something to paste is found out once, when the menu opens: the clipboard may hold a great deal
	// of text, which is not read and taken apart in every frame for the sake of one entry.
	if (!bIsEditMenuOpen)
	{
		bCanPasteEntities = FUiCommands::CanPasteEntities(Frame.Clipboard);
		bIsEditMenuOpen = true;
	}

	// Each entry says what it would undo or redo, as the history calls it.
	const FUndoHistory& History = Frame.Editor.GetHistory();
	const std::vector<std::string> UndoSteps = History.GetUndoStepNames();
	const std::vector<std::string> RedoSteps = History.GetRedoStepNames();
	const std::string UndoLabel = UndoSteps.empty() ? "Undo" : std::format("Undo {}", UndoSteps.front());
	const std::string RedoLabel = RedoSteps.empty() ? "Redo" : std::format("Redo {}", RedoSteps.front());

	// The part after ### is what Dear ImGui knows the entry by, so that it stays the same entry as its text changes.
	// While a game plays, the history waits.
	const bool bIsEditing = !Frame.Editor.IsPlaying();
	if (ImGui::MenuItem(std::format("{}###Undo", UndoLabel).c_str(), "Ctrl+Z", false, bIsEditing && !UndoSteps.empty()))
	{
		FUiCommands::Undo(Frame.Editor);
	}
	Frame.Items.NameLastItem("Menu/Edit/Undo");

	if (ImGui::MenuItem(std::format("{}###Redo", RedoLabel).c_str(), "Ctrl+Y", false, bIsEditing && !RedoSteps.empty()))
	{
		FUiCommands::Redo(Frame.Editor);
	}
	Frame.Items.NameLastItem("Menu/Edit/Redo");

	// What follows is about the entities that are selected.
	ImGui::Separator();
	const std::vector<int64> Selection = Frame.Editor.GetSelection();
	const bool bHasSelection = !Selection.empty();
	if (MenuEntry(Frame, "Edit", "Copy", "Ctrl+C", bHasSelection))
	{
		FUiCommands::CopyEntitiesToClipboard(Frame.Editor, Frame.Clipboard, Selection);
	}
	// What is pasted is what the clipboard holds, whatever is selected.
	if (MenuEntry(Frame, "Edit", "Paste", "Ctrl+V", bCanPasteEntities))
	{
		FUiCommands::PasteEntitiesFromClipboard(Frame.Editor, Frame.Clipboard);
	}
	if (MenuEntry(Frame, "Edit", "Duplicate", "Ctrl+D", bHasSelection))
	{
		FUiCommands::DuplicateEntities(Frame.Editor, Selection);
	}
	if (MenuEntry(Frame, "Edit", "Delete", "Del", bHasSelection))
	{
		FUiCommands::DeleteEntities(Frame.Editor, Selection);
	}
	if (MenuEntry(Frame, "Edit", "Rename", "F2", bHasSelection))
	{
		RenameSelection(Frame);
	}
	if (MenuEntry(Frame, "Edit", "Focus", "F", bHasSelection))
	{
		FUiCommands::FocusSelection(Frame.Editor);
	}

	// What dragging the gizmo of the viewport does.
	ImGui::Separator();
	const EGizmoMode GizmoMode = Frame.Editor.GetGizmoSettings().Mode;
	if (MenuChoice(Frame, "Edit", "Move", "W", GizmoMode == EGizmoMode::Translate))
	{
		SetGizmoMode(Frame.Editor, EGizmoMode::Translate);
	}
	if (MenuChoice(Frame, "Edit", "Rotate", "E", GizmoMode == EGizmoMode::Rotate))
	{
		SetGizmoMode(Frame.Editor, EGizmoMode::Rotate);
	}
	if (MenuChoice(Frame, "Edit", "Scale", "R", GizmoMode == EGizmoMode::Scale))
	{
		SetGizmoMode(Frame.Editor, EGizmoMode::Scale);
	}

	// The game, as the toolbar's buttons play it. The menu bar is laid out first in a frame, so what an entry does is
	// done before anything else lays out the scene.
	ImGui::Separator();
	const EPlayState State = Frame.Editor.GetPlayState();
	const bool bIsPaused = State == EPlayState::Paused;
	if (MenuEntry(Frame, "Edit", "Play", "Alt+P", State != EPlayState::Playing))
	{
		CarryOutPlayAction(Frame.Editor, bIsPaused ? EUiPlayAction::Resume : EUiPlayAction::Start);
	}
	if (MenuChoice(Frame, "Edit", "Pause", nullptr, bIsPaused, State != EPlayState::Stopped))
	{
		CarryOutPlayAction(Frame.Editor, bIsPaused ? EUiPlayAction::Resume : EUiPlayAction::Pause);
	}
	if (MenuEntry(Frame, "Edit", "Step Frame", nullptr, bIsPaused))
	{
		CarryOutPlayAction(Frame.Editor, EUiPlayAction::StepFrame);
	}
	if (MenuEntry(Frame, "Edit", "Stop", "Esc", State != EPlayState::Stopped))
	{
		CarryOutPlayAction(Frame.Editor, EUiPlayAction::Stop);
	}

	// Plugins are enabled for a project, which waits unchanged while a game plays.
	ImGui::Separator();
	if (MenuEntry(Frame, "Edit", "Plugins...", nullptr, Frame.Editor.GetProject() != nullptr && bIsEditing))
	{
		PluginsDialog.Open();
	}
	ImGui::EndMenu();
}

void FMainMenuBar::DrawWindowMenu(FUiFrame& Frame)
{
	if (!BeginNamedMenu(Frame, "Window"))
	{
		return;
	}

	MenuToggle(Frame, "Window", "Viewport", Frame.Workspace.bShowViewport);
	MenuToggle(Frame, "Window", "Outliner", Frame.Workspace.bShowOutliner);
	MenuToggle(Frame, "Window", "Details", Frame.Workspace.bShowDetails);
	MenuToggle(Frame, "Window", "Content Browser", Frame.Workspace.bShowContentBrowser);
	MenuToggle(Frame, "Window", "Output Log", Frame.Workspace.bShowOutputLog);
	// The drawer is no panel that is open or closed with the others. It has no tick: it is closed whenever a menu is
	// open, which has the keyboard then.
	ImGui::Separator();
	if (MenuEntry(Frame, "Window", "Content Drawer", "Ctrl+Space"))
	{
		Frame.Requests.bToggleContentDrawer = true;
	}
	ImGui::Separator();
	if (MenuEntry(Frame, "Window", "Load Default Layout", nullptr))
	{
		Frame.Workspace = FUiWorkspace();
	}
	ImGui::EndMenu();
}

void FMainMenuBar::DrawToolsMenu(FUiFrame& Frame)
{
	if (!BeginNamedMenu(Frame, "Tools"))
	{
		return;
	}

	// Scripts belong to a project, and are files that no game has: one can be made while a game plays.
	if (MenuEntry(Frame, "Tools", "New Script...", nullptr, Frame.Editor.GetProject() != nullptr))
	{
		NewScriptDialog.Open();
	}
	ImGui::EndMenu();
}

void FMainMenuBar::DrawBuildMenu(FUiFrame& Frame)
{
	if (!BeginNamedMenu(Frame, "Build"))
	{
		return;
	}

	if (MenuEntry(Frame, "Build", "Build Scripts", "Ctrl+Alt+F11", CanBuildScripts(Frame.Editor)))
	{
		FUiCommands::BuildScripts(Frame.Editor);
	}
	ImGui::EndMenu();
}

void FMainMenuBar::DrawHelpMenu(FUiFrame& Frame)
{
	if (!BeginNamedMenu(Frame, "Help"))
	{
		return;
	}

	if (MenuEntry(Frame, "Help", AboutWindowTitle, nullptr))
	{
		bWantsAboutWindow = true;
	}
	ImGui::EndMenu();
}

void FMainMenuBar::DrawAboutWindow(FUiFrame& Frame)
{
	// A window is opened where it is laid out, which is here and not inside the menu that asked for it.
	if (bWantsAboutWindow)
	{
		ImGui::OpenPopup(AboutWindowTitle);
		bWantsAboutWindow = false;
	}

	if (FUiDialog::Begin(Frame, AboutWindowTitle))
	{
		ImGui::TextUnformatted("White Wolf Engine");
		ImGui::TextUnformatted(std::format("Version {}", FEngineVersion::Current().ToString()).c_str());
		ImGui::Spacing();
		ImGui::TextUnformatted("A simple, production-grade 3D game engine for Windows.");
		ImGui::Spacing();
		const bool bWasCloseClicked = ImGui::Button("Close");
		Frame.Items.NameLastItem("About/Close");
		if (bWasCloseClicked || FUiDialog::IsAnswerKeyPressed(ImGuiKey_Escape))
		{
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}
