#include "Ui/EditorUi.h"

#include "Editor.h"
#include "Input/FileDrop.h"
#include "Input/InputState.h"
#include "Input/MouseButton.h"
#include "Math/LinearColor.h"
#include "Rendering/RenderDevice.h"
#include "Rendering/RenderTarget.h"
#include "Rendering/SceneRenderer.h"
#include "Rendering/UiDrawList.h"
#include "Rendering/UiRenderer.h"
#include "Ui/AssetEditors.h"
#include "Ui/ContentDrawer.h"
#include "Ui/ImGuiLibrary.h"
#include "Ui/ImportQueue.h"
#include "Ui/MainMenuBar.h"
#include "Ui/MainToolbar.h"
#include "Ui/Panels/ContentBrowserPanel.h"
#include "Ui/Panels/DetailsPanel.h"
#include "Ui/Panels/OutlinerPanel.h"
#include "Ui/Panels/OutputLogPanel.h"
#include "Ui/Panels/ViewportPanel.h"
#include "Ui/ScopedUiFrame.h"
#include "Ui/StatusBar.h"
#include "Ui/UiClipboard.h"
#include "Ui/UiContent.h"
#include "Ui/UiDrawData.h"
#include "Ui/UiDroppedFiles.h"
#include "Ui/UiFrame.h"
#include "Ui/UiInput.h"
#include "Ui/UiItems.h"
#include "Ui/UiKeyboardFocus.h"
#include "Ui/UiLayout.h"
#include "Ui/UiRequests.h"
#include "Ui/UiStatistics.h"
#include "Ui/UiTextures.h"
#include "Ui/UiTheme.h"
#include "Ui/UiThumbnails.h"
#include "Ui/UiWorkspace.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace
{
	/** The part of the main window's width that the panels to the right of the viewport have in the default layout. */
	constexpr float RightColumnFraction = 0.22f;

	/** The part of that column's height that the Details panel has, below the outliner. */
	constexpr float DetailsFraction = 0.6f;

	/**
	 * The part of the height left of that column that the panels below the viewport have: room for a row of tiles of
	 * the Content Browser, with their names, in a window of 1280 by 720 pixels.
	 */
	constexpr float BottomFraction = 0.3f;

	/** The least width and height that a layout of panels is built for, in pixels. */
	constexpr float MinLayoutSize = 1.0f;

	/**
	 * In how many frames running the default layout is built once it is wanted. Dear ImGui puts the panels that were
	 * laid out in the frame before into their places at once, and a panel that was closed until then, or that there
	 * was none of yet, when it is laid out: behind the others in a row of tabs, whichever of them is laid out first,
	 * and with no window that the row could be told to show. In the frame after, every panel was laid out, and the
	 * layout built again has the tabs of a row in the order in which their panels are laid out, and the tab in front
	 * that it says.
	 */
	constexpr int32 DefaultLayoutFrameCount = 2;

	/** The shortest time a frame counts as taking: Dear ImGui cannot divide by no time at all. */
	constexpr float MinDeltaSeconds = 1.0e-5f;

	/** What a surface shows where the user interface leaves it uncovered, which it never does. */
	constexpr FLinearColor UncoveredColor(0.0f, 0.0f, 0.0f);

	/** Returns true if a mouse button was down when a frame began: one that is held, or that came up in the frame. */
	bool IsMouseButtonHeld(const FInputState& Input)
	{
		for (int32 Index = 0; Index <= static_cast<int32>(EMouseButton::Last); ++Index)
		{
			const EMouseButton Button = static_cast<EMouseButton>(Index);
			// A button that went one way only in the frame was the other way when it began; one that went both ways,
			// or neither, was as it is now.
			const bool bWasPressed = Input.WasMouseButtonPressed(Button);
			const bool bWasReleased = Input.WasMouseButtonReleased(Button);
			const bool bWasDown = bWasPressed != bWasReleased ? bWasReleased : Input.IsMouseButtonDown(Button);
			if (bWasDown)
			{
				return true;
			}
		}
		return false;
	}

	/**
	 * Returns true if the mouse is in use in the frame that Dear ImGui has begun: a button is down, or came up, which
	 * is when a click is acted on, on what was pressed.
	 */
	bool IsMouseInUse()
	{
		if (ImGui::IsAnyMouseDown())
		{
			return true;
		}
		for (ImGuiMouseButton Button = 0; Button < ImGuiMouseButton_COUNT; ++Button)
		{
			if (ImGui::IsMouseReleased(Button))
			{
				return true;
			}
		}
		return false;
	}
}

/** Everything the user interface holds. It lives here so that no Dear ImGui type appears in a public header. */
struct FEditorUi::FImplementation
{
	FImplementation(FEditor& InEditor, FRenderDevice& InDevice)
		: Editor(InEditor)
		, Device(InDevice)
	{
	}

	~FImplementation()
	{
		if (Context != nullptr)
		{
			ImGui::SetCurrentContext(Context);
			// The next user interface of the editor is laid out as this one is left.
			Layout.Finish(Editor);
			Textures.ReleaseAll(ImGui::GetPlatformIO().Textures);
			ImGui::DestroyContext(Context);
		}
	}

	FImplementation(const FImplementation&) = delete;
	FImplementation& operator=(const FImplementation&) = delete;

	/** Puts the panels where they are when the editor is first started. */
	void BuildDefaultLayout(ImGuiID DockSpaceId, const ImVec2& Size) const
	{
		ImGui::DockBuilderRemoveNode(DockSpaceId);
		ImGui::DockBuilderAddNode(DockSpaceId, ImGuiDockNodeFlags_DockSpace);
		ImGui::DockBuilderSetNodeSize(DockSpaceId, Size);

		// The viewport has the middle; what is split off around it takes the other panels.
		ImGuiID MiddleId = DockSpaceId;
		const ImGuiID RightId =
			ImGui::DockBuilderSplitNode(MiddleId, ImGuiDir_Right, RightColumnFraction, nullptr, &MiddleId);
		// The outliner has the top of the column on the right and the details of what is selected in it the rest.
		ImGuiID OutlinerId = RightId;
		const ImGuiID DetailsId =
			ImGui::DockBuilderSplitNode(OutlinerId, ImGuiDir_Down, DetailsFraction, nullptr, &OutlinerId);
		// Below the viewport are the content of the project and the log, as two tabs, in the order in which the two
		// are laid out (LayOut).
		const ImGuiID BottomId =
			ImGui::DockBuilderSplitNode(MiddleId, ImGuiDir_Down, BottomFraction, nullptr, &MiddleId);
		ImGui::DockBuilderDockWindow(FViewportPanel::Title, MiddleId);
		ImGui::DockBuilderDockWindow(FOutlinerPanel::Title, OutlinerId);
		ImGui::DockBuilderDockWindow(FDetailsPanel::Title, DetailsId);
		ImGui::DockBuilderDockWindow(FOutputLogPanel::Title, BottomId);
		ImGui::DockBuilderDockWindow(FContentBrowserPanel::Title, BottomId);
		// Of the two, the Content Browser is in front. The row is told so here, as a layout that the editor remembers
		// tells its rows in its settings, and shows it whichever panel had the keyboard, and also while none has it,
		// as below the window that asks for a project when the editor starts; the panels in front are then given the
		// keyboard (FUiLayout::EndPanels). A tab is known by its panel's window, which is there once a frame has laid
		// the panel out: the first of the frames that build this layout does that for the second.
		const ImGuiWindow* const ContentBrowserWindow = ImGui::FindWindowByName(FContentBrowserPanel::Title);
		if (ContentBrowserWindow != nullptr)
		{
			ImGui::DockBuilderGetNode(BottomId)->SelectedTabId = ContentBrowserWindow->TabId;
		}
		ImGui::DockBuilderFinish(DockSpaceId);
	}

	/**
	 * Lays out one frame of the user interface: the menu bar, the toolbar and the status bar, the space the panels are
	 * docked in between them, and the panels.
	 *
	 * @param Input The window's input of the frame, which the viewport gives a game that it feeds.
	 * @param bHasRegainedFocus Whether the window has come back from another program, which may have changed the files
	 *		  of the project.
	 * @return False, with the reason in OutError, if a panel could not get what it draws with.
	 */
	bool LayOut(const FInputState& Input, bool bHasRegainedFocus, std::string& OutError)
	{
		// What the frame before asked for of the pictures of tiles and tabs, and of the packages of opened files, is
		// kept. What letting go of a dragged tile would do is said anew in each frame.
		Thumbnails.BeginFrame(Editor);
		Previews.BeginFrame(Editor);
		Content.BeginFrame();
		Requests.ContentDrop.reset();

		// One piece of work in each frame, before the content is read for the frame, which then has it, and before the
		// status bar says how far the work has got: a file that was dropped on the Content Browser and waits to be
		// imported, or else the picture of an asset's tab, which the user looks at, or else a picture of a tile. Not in
		// a frame in which files are taken, nor while a drop waits to be taken or input waits to be taken in, nor while
		// the mouse is in use: what the user does is aimed at what the user saw, and a file that is imported first,
		// with a tile or a row that comes before what the user aimed at, would have it land on something else; and a
		// picture would hold a drag up.
		if (DroppedFiles.Files.empty() && WaitingDrops.empty() && !UiInput.HasWaitingInput() && !IsMouseInUse())
		{
			if (Imports.GetProgress().has_value())
			{
				Imports.ImportNext(Editor, Requests);
			}
			else if (Previews.GetProgress().has_value())
			{
				Previews.MakeNext(Editor);
			}
			else
			{
				Thumbnails.MakeNext(Editor);
			}
		}

		// The content is read again when the editor says that it changed, and when it may have changed elsewhere.
		Content.Refresh(Editor, bHasRegainedFocus);

		// The scripts are written in another program, as a rule. Looking at their files is too much for every frame.
		if (bHasRegainedFocus)
		{
			Editor.RefreshScriptsState();
		}

		FUiFrame Frame{Editor,
			Items,
			Textures,
			Workspace,
			Requests,
			Content,
			DroppedFiles,
			Imports,
			Thumbnails,
			Previews,
			Statistics,
			Clipboard,
			KeyboardFocus,
			Input};
		Frame.bIsContentDrawerOpen = ContentDrawer.IsOpen();
		Frame.bIsGameFedFromViewport = Viewport.IsFeedingGame();
		MenuBar.Draw(Frame);
		Toolbar.Draw(Frame);
		StatusBar.Draw(Frame);

		const ImGuiViewport* const MainViewport = ImGui::GetMainViewport();
		const ImGuiID DockSpaceId = ImGui::GetID("EditorDockSpace");
		if (Workspace.bWantsDefaultLayout)
		{
			Workspace.bWantsDefaultLayout = false;
			DefaultLayoutFramesLeft = DefaultLayoutFrameCount;
		}
		if (DefaultLayoutFramesLeft > 0)
		{
			--DefaultLayoutFramesLeft;
			// The layout is built for the room that this frame's bars leave. What the viewport gives as its work
			// area is still the last frame's, and in the first frame of all the whole window: a layout built for
			// that would be squeezed afterwards, and its panels a pixel off from where they are built now. A window
			// that is too small to have any room between its bars still gets its layout, for the smallest room there
			// can be: the panels are then where they belong once it is made larger.
			const ImRect WorkArea = static_cast<const ImGuiViewportP*>(MainViewport)->GetBuildWorkRect();
			const ImVec2 Room(
				std::max(WorkArea.GetWidth(), MinLayoutSize), std::max(WorkArea.GetHeight(), MinLayoutSize));
			BuildDefaultLayout(DockSpaceId, Room);
			Frame.bHasNewDefaultLayout = true;
			Layout.NoteNewLayout();
		}
		ImGui::DockSpaceOverViewport(DockSpaceId, MainViewport);

		// The panels in which something is typed for the scene come first. The Details panel is laid out before the
		// panels in which the user selects: a click that selects another entity also ends what was being typed for
		// the one that was selected, and that has to reach the entity it was typed for before the panel shows the
		// other one. The outliner is laid out before the viewport: a press on the picture is acted on at once, as
		// taking a handle of the gizmo begins a step of the history, and a name whose typing the same press ends has
		// to be given before that, or giving it would end the step of the drag. The tabs of assets, in which values are
		// typed for assets, come after the outliner and before the viewport, for the same reason; a tab that a view
		// asks for opens there in the next frame.
		Details.Draw(Frame);
		Outliner.Draw(Frame);
		AssetEditors.Draw(Frame, DockSpaceId);
		const bool bViewportSucceeded = Viewport.Draw(Frame, Device, OutError);
		// The Content Browser, in which nothing is typed for the scene, comes after the log, whose tab is before its
		// own in the default layout, and after the viewport, which says in the same frame what letting go of a tile
		// that is dragged from it would do there (FUiRequests::ContentDrop). So does the Content Drawer, which is asked
		// before the panel: while it is open, it is the view that goes to what a window made (ContentToSelect). Every
		// view has then looked at what was imported last of what was dropped, which is asked no more.
		OutputLog.Draw(Frame);
		ContentDrawer.Draw(Frame);
		ContentBrowser.Draw(Frame);
		Requests.ImportedToSelect.reset();
		// Of the panels of a row of tabs, the one that a layout which was just taken or built has in front is in front.
		Layout.EndPanels();

		// Files dropped where nothing takes them are not imported, and the user is told why.
		if (DroppedFiles.IsWaiting())
		{
			const bool bIsAnswerAwaited = ImGui::GetTopMostPopupModal() != nullptr;
			WW_LOG(LogEditor,
				Warning,
				"What was dropped on the window was not imported: {}",
				bIsAnswerAwaited ? "a window waits for an answer."
								 : "files are imported where they are dropped on the Content Browser, on a folder or "
								   "beside its tiles.");
		}
		return bViewportSucceeded;
	}

	FEditor& Editor;
	FRenderDevice& Device;

	/** The state of Dear ImGui for this user interface. Made current at the start of everything that uses it. */
	ImGuiContext* Context = nullptr;

	std::unique_ptr<FUiRenderer> UiRenderer;
	std::unique_ptr<FSceneRenderer> SceneRenderer;

	FUiInput UiInput;
	FUiTextures Textures;
	FUiItems Items;
	FUiWorkspace Workspace;

	/** What the editor remembers of how the panels are laid out, from one user interface to the next. */
	FUiLayout Layout;

	/** How many of the next frames build the default layout, which was wanted: see DefaultLayoutFrameCount. */
	int32 DefaultLayoutFramesLeft = 0;

	FUiRequests Requests;
	FUiContent Content;
	FUiDroppedFiles DroppedFiles;

	/** The drops of files that wait for a frame to take them, the oldest first: see Draw. */
	std::deque<FFileDrop> WaitingDrops;

	/** Adds the drops of files of a frame to those that wait, whether the frame is drawn or not. */
	void HoldDrops(const FInputState& Input)
	{
		WaitingDrops.insert(WaitingDrops.end(), Input.GetFileDrops().begin(), Input.GetFileDrops().end());
	}

	FImportQueue Imports;
	FUiThumbnails Thumbnails;

	/** See FUiFrame::Previews. */
	FUiThumbnails Previews{FUiThumbnails::DefaultMaxKeptPixelCount, "editor"};

	/** See FEditorUi::GetStatistics. */
	FUiStatistics Statistics;

	/** What the user interface, and Dear ImGui for its text fields, copies to and pastes from. */
	FUiClipboard Clipboard;

	/** What gives text fields the keyboard without a click, and hides the mark of the keyboard again after them. */
	FUiKeyboardFocus KeyboardFocus;

	/**
	 * True while the window had the keyboard in the last frame, which one that was drawn nothing had not. When it gets
	 * it back, the user was in another program, which may have changed the files of the project, and the content and
	 * the files of the scripts are looked at again.
	 */
	bool bHadFocus = true;

	/** By how much the sizes of the user interface are multiplied; see FEditorUi::SetScale. */
	float Scale = 1.0f;

	FMainMenuBar MenuBar;
	FMainToolbar Toolbar;
	FStatusBar StatusBar;
	FViewportPanel Viewport;
	FOutlinerPanel Outliner;
	FDetailsPanel Details;
	FOutputLogPanel OutputLog;
	FContentBrowserPanel ContentBrowser;
	FContentDrawer ContentDrawer;
	FAssetEditors AssetEditors;

	/** The triangles of the frame being drawn. Kept between frames so that its memory is used again. */
	FUiDrawList DrawList;
};

std::unique_ptr<FEditorUi> FEditorUi::Create(FEditor& Editor, FRenderDevice& Device, std::string& OutError)
{
	std::unique_ptr<FImplementation> NewImplementation = std::make_unique<FImplementation>(Editor, Device);

	NewImplementation->UiRenderer = FUiRenderer::Create(Device, OutError);
	if (NewImplementation->UiRenderer == nullptr)
	{
		return nullptr;
	}
	NewImplementation->SceneRenderer = FSceneRenderer::Create(Device, OutError);
	if (NewImplementation->SceneRenderer == nullptr)
	{
		return nullptr;
	}

	IMGUI_CHECKVERSION();
	NewImplementation->Context = ImGui::CreateContext();
	ImGui::SetCurrentContext(NewImplementation->Context);

	ImGuiIO& Io = ImGui::GetIO();
	// The editor reads and writes its own files; Dear ImGui is left none to write by itself. What it would keep in
	// one, the layout of the panels, the editor remembers with its settings (FUiLayout).
	Io.IniFilename = nullptr;
	Io.LogFilename = nullptr;
	Io.BackendPlatformName = "White Wolf Engine";
	Io.BackendRendererName = "White Wolf Engine";
	// Dear ImGui may create, update and destroy textures as it goes: FUiTextures does what it asks.
	Io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
	// The keyboard moves through menus and panels as it does in other programs: arrows, Enter, and Escape to close.
	Io.ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_NavEnableKeyboard;
	// A panel is moved by its tab; dragging inside it is for what the panel shows.
	Io.ConfigWindowsMoveFromTitleBarOnly = true;
	// Dear ImGui is built without a way to the clipboard of the system: its text fields copy to and paste from the
	// clipboard that the user interface is given.
	NewImplementation->Clipboard.Attach();

	FUiTheme::AddFonts();
	FUiTheme::Apply(NewImplementation->Scale);
	// The panels are where the last user interface of the editor left them, if the editor remembers that.
	NewImplementation->Layout.Attach(Editor, NewImplementation->Workspace);
	return std::make_unique<FEditorUi>(std::move(NewImplementation));
}

FEditorUi::FEditorUi(std::unique_ptr<FImplementation> InImplementation)
	: Implementation(std::move(InImplementation))
{
}

FEditorUi::~FEditorUi() = default;

bool FEditorUi::Draw(FRenderTarget& Target, const FInputState& Input, double DeltaSeconds, std::string& OutError)
{
	FImplementation& Ui = *Implementation;
	ImGui::SetCurrentContext(Ui.Context);
	const FScopedUiFrame UiFrame(Ui.Editor);

	// Files are taken where they were dropped, one drop in a frame, which Dear ImGui is told the mouse is at and
	// nothing else; the rest of the frame's input waits for the first frame that takes no drop (FUiInput::Feed): the
	// files and what the user did besides land on the picture that the user saw. A drop waits for a later frame while
	// it cannot be taken: while a mouse button is held from a frame before, by the hand or by Dear ImGui, whose
	// release may wait behind a frame in which the window got or lost the keyboard, the drag that it makes would be
	// taken to the place of the drop; and while Dear ImGui has yet to take in input that it was given before, as the
	// release of a click it took the press of, the place of the drop would wait behind that. A drop that comes while
	// another waits is taken after it.
	Ui.HoldDrops(Input);
	const bool bCanTakeDrop = !IsMouseButtonHeld(Input) && !ImGui::IsAnyMouseDown() && FUiInput::IsAllInputTaken();
	std::optional<FFileDrop> Taken;
	if (bCanTakeDrop && !Ui.WaitingDrops.empty())
	{
		Taken = std::move(Ui.WaitingDrops.front());
		Ui.WaitingDrops.pop_front();
	}

	ImGuiIO& Io = ImGui::GetIO();
	Io.DisplaySize = ImVec2(static_cast<float>(Target.GetWidth()), static_cast<float>(Target.GetHeight()));
	Io.DeltaTime = std::max(static_cast<float>(DeltaSeconds), MinDeltaSeconds);
	Ui.UiInput.Feed(Input, Io, Taken.has_value() ? &*Taken : nullptr);

	Ui.Textures.BeginFrame();
	Ui.Items.BeginFrame();
	Ui.DroppedFiles = FUiDroppedFiles{Taken.has_value() ? std::move(Taken->Paths) : std::vector<std::string>(), false};
	const bool bHasRegainedFocus = Input.HasFocus() && !Ui.bHadFocus;
	Ui.bHadFocus = Input.HasFocus();
	ImGui::NewFrame();
	const bool bWasLaidOut = Ui.LayOut(Input, bHasRegainedFocus, OutError);
	// A frame that was begun is ended whatever happened in it.
	ImGui::Render();
	if (!bWasLaidOut)
	{
		return false;
	}
	Ui.Layout.EndFrame(Ui.Editor, Ui.Workspace);

	// The scene first: the user interface that is drawn next shows that picture.
	if (!Ui.Viewport.RenderScene(*Ui.SceneRenderer, Ui.Editor, OutError))
	{
		return false;
	}

	ImDrawData* const DrawData = ImGui::GetDrawData();
	if (DrawData->Textures != nullptr && !Ui.Textures.Update(*DrawData->Textures, OutError))
	{
		return false;
	}
	FUiDrawData::Convert(*DrawData, Ui.Textures, Ui.DrawList);

	Target.Clear(UncoveredColor);
	return Ui.UiRenderer->Draw(Ui.DrawList, Target, OutError);
}

void FEditorUi::SetScale(float NewScale)
{
	const float AcceptedScale = std::isfinite(NewScale) ? std::clamp(NewScale, MinScale, MaxScale) : 1.0f;
	if (AcceptedScale != Implementation->Scale)
	{
		Implementation->Scale = AcceptedScale;
		ImGui::SetCurrentContext(Implementation->Context);
		FUiTheme::Apply(AcceptedScale);
	}
}

float FEditorUi::GetScale() const
{
	return Implementation->Scale;
}

void FEditorUi::SetClipboard(IClipboard* Clipboard)
{
	Implementation->Clipboard.SetClipboard(Clipboard);
}

std::optional<FUiRectangle> FEditorUi::FindItem(std::string_view Name) const
{
	return Implementation->Items.Find(Name);
}

void FEditorUi::AskForProject()
{
	Implementation->Requests.bOpenProject = true;
}

bool FEditorUi::WantsMouseCaptured() const
{
	return Implementation->Viewport.IsNavigating();
}

const FUiStatistics& FEditorUi::GetStatistics() const
{
	return Implementation->Statistics;
}

void FEditorUi::WorkWhileHidden(const FInputState& Input)
{
	// Files dropped in a frame that is not drawn wait for the first that is. A drop that waits to be taken, and input
	// that waits to be taken in, are aimed at the picture that was shown last, which an import would change.
	Implementation->HoldDrops(Input);
	ImGui::SetCurrentContext(Implementation->Context);

	// A window that is drawn nothing has no viewport with the keyboard: the game that it gave its keys and mouse to is
	// let go of now, not in the frame in which the window is drawn again.
	Implementation->Viewport.StopFeedingGame(Implementation->Editor);

	// The user is in another program meanwhile, and the keyboard is back before the first frame that is drawn: that one
	// is to find that it was gone, and to look at the files that the other program may have changed.
	Implementation->bHadFocus = false;
	if (Implementation->WaitingDrops.empty() && !Implementation->UiInput.HasWaitingInput())
	{
		Implementation->Imports.ImportNext(Implementation->Editor, Implementation->Requests);
	}
}
