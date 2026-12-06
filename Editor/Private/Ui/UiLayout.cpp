#include "Ui/UiLayout.h"

#include "Editor.h"
#include "Settings/EditorSettings.h"
#include "Ui/EditorUi.h"
#include "Ui/ImGuiLibrary.h"
#include "Ui/Panels/ContentBrowserPanel.h"
#include "Ui/Panels/DetailsPanel.h"
#include "Ui/Panels/OutlinerPanel.h"
#include "Ui/Panels/OutputLogPanel.h"
#include "Ui/Panels/ViewportPanel.h"
#include "Ui/UiLayoutText.h"
#include "Ui/UiWorkspace.h"

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace
{
	/** The part of Dear ImGui's settings that is the editor's own, and the one entry that it has. */
	constexpr const char* SettingsTypeName = "WhiteWolfEditor";
	constexpr const char* PanelsEntryName = "Panels";

	/** A panel that is open or closed: its title, and where a workspace says which of the two it is. */
	struct FPanel
	{
		const char* Title;
		bool FUiWorkspace::*OpenFlag;
	};

	constexpr std::array<FPanel, 5> Panels{{
		{FViewportPanel::Title, &FUiWorkspace::bShowViewport},
		{FOutlinerPanel::Title, &FUiWorkspace::bShowOutliner},
		{FDetailsPanel::Title, &FUiWorkspace::bShowDetails},
		{FContentBrowserPanel::Title, &FUiWorkspace::bShowContentBrowser},
		{FOutputLogPanel::Title, &FUiWorkspace::bShowOutputLog},
	}};

	// A workspace is the flags of its panels and the one that asks for the default layout. A panel whose flag is added
	// there without a line here would be open at every start of the editor, however it was left.
	static_assert(sizeof(FUiWorkspace) == (Panels.size() + 1) * sizeof(bool),
		"A panel that a workspace opens and closes needs a line in Panels, or the layout does not remember it.");

	/** Returns the panels of a workspace that are open, a bit for each, in the order of Panels. */
	uint32 GetOpenPanels(const FUiWorkspace& Workspace)
	{
		uint32 OpenPanels = 0;
		for (std::size_t Index = 0; Index < Panels.size(); ++Index)
		{
			if (Workspace.*Panels[Index].OpenFlag)
			{
				OpenPanels |= static_cast<uint32>(1) << Index;
			}
		}
		return OpenPanels;
	}

	/** What Dear ImGui calls for an entry of the editor's part of its settings: returns the workspace for the panels.
	 */
	void* OpenPanelsEntry(ImGuiContext*, ImGuiSettingsHandler* Handler, const char* Name)
	{
		return std::string_view(Name) == PanelsEntryName ? Handler->UserData : nullptr;
	}

	/**
	 * What Dear ImGui calls for a line of that entry: the title of a panel, "=", and 1 for a panel that is open or 0
	 * for one that is closed. A line that is anything else says nothing, and a panel that no line names stays as it is.
	 */
	void ReadPanelLine(ImGuiContext*, ImGuiSettingsHandler*, void* Entry, const char* Line)
	{
		FUiWorkspace& Workspace = *static_cast<FUiWorkspace*>(Entry);
		const std::string_view Text(Line);
		const std::size_t Separator = Text.rfind('=');
		if (Separator == std::string_view::npos)
		{
			return;
		}

		const std::string_view Title = Text.substr(0, Separator);
		const std::string_view Value = Text.substr(Separator + 1);
		const bool bIsOpen = Value == "1";
		if (!bIsOpen && Value != "0")
		{
			return;
		}
		for (const FPanel& Panel : Panels)
		{
			if (Title == Panel.Title)
			{
				Workspace.*Panel.OpenFlag = bIsOpen;
			}
		}
	}

	/** What Dear ImGui calls to have the editor's part of its settings written. */
	void WritePanels(ImGuiContext*, ImGuiSettingsHandler* Handler, ImGuiTextBuffer* Buffer)
	{
		const FUiWorkspace& Workspace = *static_cast<const FUiWorkspace*>(Handler->UserData);
		Buffer->appendf("[%s][%s]\n", Handler->TypeName, PanelsEntryName);
		for (const FPanel& Panel : Panels)
		{
			Buffer->appendf("%s=%d\n", Panel.Title, Workspace.*Panel.OpenFlag ? 1 : 0);
		}
		Buffer->append("\n");
	}

	/** Has an editor remember the layout of the context that is current, as it is now. */
	void StoreLayout(FEditor& Editor)
	{
		std::size_t Size = 0;
		const char* const Settings = ImGui::SaveIniSettingsToMemory(&Size);
		// Dear ImGui leaves it to whoever saves its settings to say that they are saved.
		ImGui::GetIO().WantSaveIniSettings = false;
		Editor.SetUiLayout(FUiLayoutText::Seal(std::string_view(Settings, Size)));
	}
}

void FUiLayout::Attach(const FEditor& Editor, FUiWorkspace& Workspace)
{
	ImGuiSettingsHandler Handler;
	Handler.TypeName = SettingsTypeName;
	Handler.TypeHash = ImHashStr(SettingsTypeName);
	Handler.ReadOpenFn = OpenPanelsEntry;
	Handler.ReadLineFn = ReadPanelLine;
	Handler.WriteAllFn = WritePanels;
	Handler.UserData = &Workspace;
	ImGui::AddSettingsHandler(&Handler);

	ImGuiIO& Io = ImGui::GetIO();
	Io.IniSavingRate = static_cast<float>(FEditorUi::LayoutSaveSeconds);
	// The day on which a window was last shown is of no use to the editor, which has the same few panels every day,
	// and would make the layout another one on every day.
	Io.ConfigIniSettingsSaveLastUsedDate = false;

	const std::string& Remembered = Editor.GetSettings().GetUiLayout();
	if (!Remembered.empty())
	{
		std::string Error;
		const std::optional<std::string_view> Settings = FUiLayoutText::Open(Remembered, Error);
		if (Settings.has_value())
		{
			ImGui::LoadIniSettingsFromMemory(Settings->data(), Settings->size());
			Workspace.bWantsDefaultLayout = false;
			bHasTabsToBringInFront = true;
		}
		else
		{
			WW_LOG(LogEditor, Warning, "The layout of the user interface was not restored: {}.", Error);
		}
	}
	OpenPanels = GetOpenPanels(Workspace);
}

void FUiLayout::NoteNewLayout()
{
	bHasTabsToBringInFront = true;
}

void FUiLayout::EndPanels()
{
	if (!bHasTabsToBringInFront)
	{
		return;
	}
	bHasTabsToBringInFront = false;

	// The panels of a layout that was taken have just appeared, each taking the keyboard from the one before, so that
	// the one laid out last is the one that Dear ImGui would show in front of its row from the next frame on; those of
	// the default layout were put in their places with the keyboard wherever the user had it. A panel that the layout
	// has in front, as its row was told or because it has no row, comes after all the others in the order that the
	// keyboard goes back through, and is given the keyboard: the row then shows it, and goes on showing it when the
	// keyboard comes back from a menu or a window, which goes to the panel that had it last.
	for (const FPanel& Panel : Panels)
	{
		ImGuiWindow* const Window = ImGui::FindWindowByName(Panel.Title);
		if (Window == nullptr)
		{
			continue;
		}

		const ImGuiDockNode* const Row = Window->DockNode;
		const bool bIsInFront = Row == nullptr || Row->SelectedTabId == Window->TabId;
		if (bIsInFront)
		{
			ImGui::BringWindowToFocusFront(Window->RootWindow);
			// A window that has to be answered keeps the keyboard, as it does from a panel that appears below it.
			ImGui::FocusWindow(Window, ImGuiFocusRequestFlags_UnlessBelowModal);
		}
	}
}

void FUiLayout::EndFrame(FEditor& Editor, const FUiWorkspace& Workspace)
{
	bWasLaidOut = true;

	// Dear ImGui knows where its windows are, and not which of the panels the editor lays out at all: that one was
	// opened or closed is a change that it has to be told of.
	const uint32 NowOpen = GetOpenPanels(Workspace);
	if (NowOpen != OpenPanels)
	{
		OpenPanels = NowOpen;
		ImGui::MarkIniSettingsDirty();
	}

	if (ImGui::GetIO().WantSaveIniSettings)
	{
		StoreLayout(Editor);
	}
}

void FUiLayout::Finish(FEditor& Editor) const
{
	if (bWasLaidOut)
	{
		StoreLayout(Editor);
	}
}
