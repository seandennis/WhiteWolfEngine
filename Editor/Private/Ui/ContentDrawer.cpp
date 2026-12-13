#include "Ui/ContentDrawer.h"

#include "Editor.h"
#include "Ui/ImGuiLibrary.h"
#include "Ui/UiFrame.h"
#include "Ui/UiItems.h"
#include "Ui/UiRectangle.h"
#include "Ui/UiRequests.h"

#include <algorithm>
#include <cmath>

namespace
{
	/** How much of the height of the main window the drawer takes, where the bars of the window leave that much. */
	constexpr float HeightFraction = 0.4f;

	/**
	 * The least that the drawer is wide and high, in pixels, where the bars of the window leave less. The library sizes
	 * a window that is given no size by what it holds, which the drawer never is.
	 */
	constexpr float MinSize = 1.0f;

	/**
	 * Returns true if the keyboard is in a window or in a window inside it, as the tree and the tiles of a view are
	 * inside the window of the view. A list or a menu that was opened from the window is no part of it here, as it is
	 * for ImGui::IsWindowFocused with the windows inside: none is open in the frame after a window appeared, which is
	 * when this is asked.
	 */
	bool IsKeyboardInWindow(const char* Name)
	{
		const ImGuiWindow* const Window = ImGui::FindWindowByName(Name);
		const ImGuiWindow* const WindowWithKeyboard = ImGui::GetCurrentContext()->NavWindow;
		return Window != nullptr && WindowWithKeyboard != nullptr && WindowWithKeyboard->RootWindow == Window;
	}

	/** Returns true if the mouse is over a window or over a window inside it, and nothing lies over that there. */
	bool IsMouseOverWindow(const char* Name)
	{
		const ImGuiWindow* const Window = ImGui::FindWindowByName(Name);
		const ImGuiWindow* const WindowUnderMouse = ImGui::GetCurrentContext()->HoveredWindow;
		return Window != nullptr && WindowUnderMouse != nullptr && WindowUnderMouse->RootWindow == Window;
	}

	/** Returns true if a button of the mouse went down in this frame. */
	bool HasMouseButtonGoneDown()
	{
		return ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsMouseClicked(ImGuiMouseButton_Right) ||
			ImGui::IsMouseClicked(ImGuiMouseButton_Middle);
	}
}

bool FContentDrawer::IsOpen() const
{
	return bIsOpen;
}

void FContentDrawer::Draw(FUiFrame& Frame)
{
	// What was dropped and imported is selected where the view shows its folder, and the default layout has the tree of
	// the view as wide as it first is, also while the drawer is closed: it is like that when it is next opened.
	Browser.SelectImported(Frame);
	if (Frame.bHasNewDefaultLayout)
	{
		Browser.ResetTreeWidth();
	}

	// A window that has to be answered is answered first: while one is open, the drawer is neither opened nor closed.
	const bool bIsAnswerAwaited = ImGui::GetTopMostPopupModal() != nullptr;
	const bool bHasOpenedInFrameBefore = bHasOpened;
	bHasOpened = false;
	if (Frame.Requests.bToggleContentDrawer)
	{
		Frame.Requests.bToggleContentDrawer = false;
		if (!bIsAnswerAwaited)
		{
			bIsOpen = !bIsOpen;
			bHasOpened = bIsOpen;
			if (bIsOpen)
			{
				bWasKeyboardMarkShown = ImGui::GetIO().NavVisible;
			}
			else
			{
				HideKeyboardMarkAgain();
			}
		}
	}

	// The library gives the search field the keyboard in the frame after the one in which it was asked to, as the
	// drawer opened, and wherever the keyboard is by then: it would take it back from a window that has to be answered
	// and opened since, and bring the drawer in front of that window. And the field is from then on the item that the
	// library holds, before everything that is laid out after it: a button of the mouse that went down in that frame
	// would lose its click to the field, or not be taken at all. So the drawer that has lost the keyboard by then, or
	// beside which a button of the mouse went down in that frame, is closed again, before its field is laid out. The
	// field has shown no mark of the keyboard yet: there is none to hide.
	const bool bIsPressedElsewhere = HasMouseButtonGoneDown() && !IsMouseOverWindow(Title);
	if (bIsOpen && bHasOpenedInFrameBefore && (!IsKeyboardInWindow(Title) || bIsPressedElsewhere))
	{
		bIsOpen = false;
	}
	if (!bIsOpen)
	{
		return;
	}

	// What a window made in the content while the drawer is open is gone to here. The panel, which is asked after the
	// drawer, then finds nothing to go to, and stays where the user left it.
	Browser.TakeMadeContent(Frame);

	// Across the bottom of the room that this frame's bars leave, which is what the panels are docked in. What the
	// viewport gives as its work area is still the last frame's. Where the bars leave less room than the drawer takes,
	// it has the room that is left, and lies over neither bar: down to a sliver in a window whose bars leave none. It
	// is a whole number of pixels high: the library cuts where a window lies and how high it is to whole pixels, each
	// by itself, and a drawer of a height between two would end a pixel above the status bar.
	const ImGuiViewport* const MainViewport = ImGui::GetMainViewport();
	const ImRect Room = static_cast<const ImGuiViewportP*>(MainViewport)->GetBuildWorkRect();
	const float RoomHeight = std::floor(std::min(MainViewport->Size.y * HeightFraction, Room.GetHeight()));
	const float Height = std::max(RoomHeight, MinSize);
	ImGui::SetNextWindowPos(ImVec2(Room.Min.x, Room.Max.y - Height));
	ImGui::SetNextWindowSize(ImVec2(std::max(Room.GetWidth(), MinSize), Height));
	if (bHasOpened)
	{
		// The library brings a window that appears in front of the others and gives it the keyboard, which then goes to
		// the field that narrows what the drawer shows.
		Browser.FocusSearch();
	}
	// It lies where it is put: it has no bar to be moved by, and neither its edges nor a place beside its buttons
	// takes the mouse for moving or sizing it. Where it lies is set in every frame, but a window that the mouse can
	// take hold of is shown the places of the panels to dock at while its top is dragged. Nothing of it is part of the
	// layout that the editor remembers.
	constexpr ImGuiWindowFlags Flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove |
		ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings;
	bool bHasAskedForScene = false;
	// The library makes no window lower than the smallest that its style allows, which is higher than the room that a
	// low main window leaves: the drawer is as low as it is told to be.
	ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(MinSize, MinSize));
	const bool bIsShown = ImGui::Begin(Title, nullptr, Flags);
	ImGui::PopStyleVar();
	if (bIsShown)
	{
		const ImVec2 Corner = ImGui::GetWindowPos();
		const ImVec2 Size = ImGui::GetWindowSize();
		FUiRectangle Drawer;
		Drawer.Left = Corner.x;
		Drawer.Top = Corner.y;
		Drawer.Right = Corner.x + Size.x;
		Drawer.Bottom = Corner.y + Size.y;
		Frame.Items.Add("ContentDrawer", Drawer);

		const bool bHadSceneToOpen = Frame.Requests.SceneToOpen.has_value();
		Browser.Draw(Frame);
		bHasAskedForScene = !bHadSceneToOpen && Frame.Requests.SceneToOpen.has_value();
	}
	// The keyboard is in the drawer while it is in the drawer's window, in its tree or its tiles, or in a list or a
	// menu that was opened from one of them.
	const bool bHasKeyboard = ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows);
	ImGui::End();

	// The drawer is laid out in the frame in which it loses the keyboard, and closed from the next: its view has then
	// ended the drag of a tile that was let go of in this frame (FContentBrowser::Draw). A window that has to be
	// answered has the keyboard for as long as it is open, and gives it back.
	const bool bHasLostKeyboard = !bHasKeyboard && !bIsAnswerAwaited;
	// A scene that its view asked for is what the drawer was there for: the menu bar opens it at the start of the next
	// frame, or says in the window for scenes why it cannot be opened. Not during a game, in which no scene is opened
	// and the request comes to nothing.
	const bool bOpensScene = bHasAskedForScene && !Frame.Editor.IsPlaying();
	if (bHasLostKeyboard || bOpensScene)
	{
		bIsOpen = false;
		HideKeyboardMarkAgain();
	}
}

void FContentDrawer::HideKeyboardMarkAgain() const
{
	// The library shows the mark of the keyboard from when it gives the search field the keyboard, and would go on
	// showing it on whatever was used last in the panel that has the keyboard next, where Space would then press that
	// and no longer be the viewport's key. A hand that came with the mouse finds the mark hidden, as it left it. Most
	// clicks that take the keyboard from the drawer hide the mark by themselves, but not a press on the bar that a
	// panel is scrolled with or on an edge that a window is sized by, nor the right button that opens a menu: those
	// take the keyboard and leave the mark as it is.
	if (!bWasKeyboardMarkShown)
	{
		ImGui::SetNavCursorVisible(false);
	}
}
