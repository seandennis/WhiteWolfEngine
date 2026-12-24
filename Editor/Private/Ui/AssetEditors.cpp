#include "Ui/AssetEditors.h"

#include "Assets/Asset.h"
#include "Assets/AssetManager.h"
#include "Assets/AssetPath.h"
#include "Assets/AssetPictures.h"
#include "Assets/EditedAssets.h"
#include "Assets/SoundFacts.h"
#include "Audio/Sound.h"
#include "Editor.h"
#include "Math/Color.h"
#include "Object/Class.h"
#include "Object/ObjectGlobals.h"
#include "Project/Project.h"
#include "Reflection/ObjectProperties.h"
#include "Reflection/Property.h"
#include "Ui/Panels/UiPanel.h"
#include "Ui/UiCommands.h"
#include "Ui/UiContent.h"
#include "Ui/UiFrame.h"
#include "Ui/UiItems.h"
#include "Ui/UiKeys.h"
#include "Ui/UiPictures.h"
#include "Ui/UiRectangle.h"
#include "Ui/UiRequests.h"
#include "Ui/UiText.h"
#include "Ui/UiTheme.h"
#include "Ui/UiThumbnails.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <format>
#include <string_view>
#include <utility>

namespace
{
	/** The part of the room of a tab that the picture has at most, beside the values of the asset or above them. */
	constexpr float PictureFraction = 0.5f;

	/** The shortest that a side of the picture's square is, in pixels: a tab with no room still lays one out. */
	constexpr float MinPictureSide = 1.0f;

	float MeasureText(std::string_view Text)
	{
		return ImGui::CalcTextSize(Text.data(), Text.data() + Text.size()).x;
	}

	/**
	 * Returns what the tab of an asset is called: the name of the asset's file, and after it the asset's key in a file
	 * of several, as "Crate.glb#Materials/0" for "Models/Crate.glb#Materials/0".
	 */
	std::string MakeTabLabel(std::string_view AssetPath)
	{
		// The last slash before the key: a key may have slashes of its own.
		const std::size_t Slash = AssetPath.rfind('/', AssetPath.find('#'));
		return std::string(Slash == std::string_view::npos ? AssetPath : AssetPath.substr(Slash + 1));
	}

	/** Returns the room that the window being laid out takes up, with the row of tabs that it is docked below. */
	FUiRectangle GetWindowRectangle()
	{
		const ImVec2 Position = ImGui::GetWindowPos();
		const ImVec2 Size = ImGui::GetWindowSize();
		FUiRectangle Rectangle;
		Rectangle.Left = Position.x;
		Rectangle.Top = Position.y;
		Rectangle.Right = Position.x + Size.x;
		Rectangle.Bottom = Position.y + Size.y;
		return Rectangle;
	}
}

void FAssetEditors::Draw(FUiFrame& Frame, ImGuiID DockSpaceId)
{
	Pending = FPending();

	// The assets of another project are not this one's, and the default layout has no tabs of assets: the tabs are
	// closed, and what was asked for before goes with them. The editor's project is asked, not the content as it was
	// last read: a project that the menu bar opened earlier in this frame is the asset manager's already.
	const FProject* const Project = Frame.Editor.GetProject();
	std::filesystem::path Directory = Project != nullptr ? Project->GetContentDirectory() : std::filesystem::path();
	const bool bIsOtherProject = Directory != ContentDirectory;
	ContentDirectory = std::move(Directory);
	if (bIsOtherProject || Frame.bHasNewDefaultLayout)
	{
		Tabs.clear();
		Frame.Requests.AssetToOpen.reset();
	}
	if (Frame.Requests.AssetToOpen.has_value())
	{
		Open(*Frame.Requests.AssetToOpen);
		Frame.Requests.AssetToOpen.reset();
	}

	for (FTab& Tab : Tabs)
	{
		DrawTab(Frame, Tab, DockSpaceId);
	}
	std::erase_if(Tabs, [](const FTab& Tab) { return !Tab.bIsOpen; });

	CarryOut(Frame);
	// Also in a frame in which the tab whose widget began a step is closed or behind another: the widget is then gone.
	ChangeStep.EndFinished(Frame.Editor);
}

void FAssetEditors::Open(const std::string& AssetPath)
{
	const auto Existing = std::ranges::find(Tabs, AssetPath, &FTab::AssetPath);
	if (Existing != Tabs.end())
	{
		Existing->bComesInFront = true;
		return;
	}

	// The views of the content ask for assets by the paths of their tiles, which the content index and the asset
	// manager made: another text is a mistake of the code.
	std::string Error;
	const std::optional<FAssetPath> Path = FAssetPath::Parse(AssetPath, Error);
	WW_CHECKF(Path.has_value(),
		"A view of the content asked for the editor of \"{}\", which is no asset path: {}",
		AssetPath,
		Error);

	FTab Tab;
	Tab.AssetPath = AssetPath;
	Tab.File = Path->File;
	// An asset path has one "#" at most, so that neither part of the name ends early at "##" (D-076).
	Tab.WindowName = std::format("{}###AssetEditor/{}", MakeTabLabel(AssetPath), AssetPath);
	Tab.ItemName = std::format("AssetEditor/{}", AssetPath);
	Tabs.push_back(std::move(Tab));
}

void FAssetEditors::DrawTab(FUiFrame& Frame, FTab& Tab, ImGuiID DockSpaceId)
{
	if (Tab.bIsNew)
	{
		// Where the viewport is to begin with: the middle of the space that the panels are docked in. The library
		// shows a tab that is new to its row in front. Said once, so that the tab stays where the user then puts it.
		ImGui::SetNextWindowDockID(DockSpaceId, ImGuiCond_Always);
		Tab.bIsNew = false;
	}
	if (Tab.bComesInFront)
	{
		// The keyboard goes to the tab, and the row that it is docked in shows the tab that has it.
		ImGui::SetNextWindowFocus();
		Tab.bComesInFront = false;
	}

	// No tab is part of the layout that the editor remembers: none is open when the editor starts. A tab whose asset
	// has changes that are not saved has the library's mark for that on it.
	ImGuiWindowFlags Flags = ImGuiWindowFlags_NoSavedSettings;
	if (Frame.Editor.GetEditedAssets().HasUnsavedChanges(Tab.AssetPath))
	{
		Flags |= ImGuiWindowFlags_UnsavedDocument;
	}
	if (FUiPanel::Begin(Frame, Tab.WindowName.c_str(), std::format("Tab/{}", Tab.AssetPath), Tab.bIsOpen, Flags))
	{
		// The user looks at an asset here, not at the entities that are selected.
		FUiKeys::KeepSceneKeys();
		Frame.Items.Add(Tab.ItemName, GetWindowRectangle());

		if (const WAsset* const Asset = FindAsset(Frame, Tab))
		{
			DrawAsset(Frame, Tab, *Asset);
		}
		else
		{
			const FColor ErrorColor = FUiTheme::GetErrorColor();
			ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(ErrorColor.R, ErrorColor.G, ErrorColor.B, ErrorColor.A));
			ImGui::TextWrapped("%s", std::format("The asset could not be loaded: {}.", Tab.LoadError).c_str());
			ImGui::PopStyleColor();
			Frame.Items.NameLastItem(Tab.ItemName + "/Error");
		}
	}
	ImGui::End();

	// The file stays loaded while its tab is open, in front or not: its asset is then read once, and its picture drawn
	// from what was read. A tab of a file of the project's exists only while that project is open: Draw closes the
	// tabs of another before laying any out.
	Frame.Content.HoldPackage(Frame.Editor, Tab.File);
}

WAsset* FAssetEditors::FindAsset(FUiFrame& Frame, FTab& Tab)
{
	if (WAsset* const Loaded = FAssetManager::FindLoaded(Tab.AssetPath))
	{
		return Loaded;
	}

	// The asset is loaded once for each reading of the content at most. A file that could not be read is then not read
	// again in every frame: when the content has been read again, the file may be another. What was loaded is kept by
	// the hold on its file, which follows the tab's window in this frame, until the content is read again or the file
	// is found to be another, which is a reading of the content too (FUiContent::GetReadCount).
	const int64 ReadCount = Frame.Content.GetReadCount();
	if (Tab.TriedReadCount == ReadCount)
	{
		return nullptr;
	}
	Tab.TriedReadCount = ReadCount;
	return FAssetManager::Load(Tab.AssetPath, Tab.LoadError);
}

void FAssetEditors::DrawAsset(FUiFrame& Frame, const FTab& Tab, const WAsset& Asset)
{
	const bool bHasValues = !FObjectProperties::GetSaved(*Asset.GetClass()).empty();
	DrawHeading(Frame, Tab, Asset, bHasValues);

	// The picture has a square of the room that is left: as much of it as fits for an asset without values, and
	// otherwise half of it at most, to the left of the values where the room is wider than it is high, and above them
	// where it is not.
	const ImVec2 Room = ImGui::GetContentRegionAvail();
	const float MaxSide = FUiTheme::GetAssetPictureSize();
	if (!bHasValues)
	{
		DrawPicture(Frame, Tab, std::min({Room.x, Room.y, MaxSide}));
		return;
	}

	const bool bIsWide = Room.x > Room.y;
	const float Side = bIsWide ? std::min({Room.y, Room.x * PictureFraction, MaxSide})
							   : std::min({Room.x, Room.y * PictureFraction, MaxSide});
	DrawPicture(Frame, Tab, Side);
	if (bIsWide)
	{
		ImGui::SameLine();
	}
	// The values have the rest, and are scrolled by themselves where they need more.
	if (ImGui::BeginChild("##Values"))
	{
		DrawValues(Frame, Tab, Asset);
	}
	ImGui::EndChild();
}

void FAssetEditors::DrawHeading(FUiFrame& Frame, const FTab& Tab, const WAsset& Asset, bool bHasValues)
{
	// What the asset is, and its path: from its end where it does not fit, which says which asset it is.
	ImGui::TextUnformatted(FUiText::MakeClassLabel(Asset.GetClass()->GetName()).c_str());
	Frame.Items.NameLastItem(Tab.ItemName + "/Class");
	ImGui::SameLine();
	ImGui::TextDisabled("%s", FUiText::FitEnd(Tab.AssetPath, ImGui::GetContentRegionAvail().x, MeasureText).c_str());
	Frame.Items.NameLastItem(Tab.ItemName + "/Path");

	if (FEditedAssets::CanChange(Asset))
	{
		// The button can be pressed whenever no game plays, in which nothing is saved (D-083). Asset.Save writes the
		// file only where it is needed: for changes that are not saved, or for a file that another program has taken
		// away. Disabled while nothing is unsaved, the button would lose the press that ends the typing of a first
		// change, which the values below give only in the frame of that press, after the button has refused it.
		ImGui::BeginDisabled(Frame.Editor.IsPlaying());
		if (ImGui::Button("Save"))
		{
			Pending.AssetToSave = Tab.AssetPath;
		}
		ImGui::EndDisabled();
		Frame.Items.NameLastItem(Tab.ItemName + "/Save");
		// Worked out in every frame, so that undoing back to what the file says leaves nothing to save.
		if (Frame.Editor.GetEditedAssets().HasUnsavedChanges(Tab.AssetPath))
		{
			ImGui::SameLine();
			ImGui::TextDisabled("%s", "Not saved yet.");
			Frame.Items.NameLastItem(Tab.ItemName + "/Unsaved");
		}
	}
	else if (bHasValues)
	{
		ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
		ImGui::TextWrapped(
			"%s", "These values cannot be changed here: only a material that is a file of its own can be.");
		ImGui::PopStyleColor();
		Frame.Items.NameLastItem(Tab.ItemName + "/ReadOnly");
	}

	if (const WSound* const Sound = Cast<WSound>(&Asset))
	{
		ImGui::TextDisabled("%s", FSoundFacts::Describe(*Sound).c_str());
		Frame.Items.NameLastItem(Tab.ItemName + "/Facts");
	}
}

void FAssetEditors::DrawPicture(FUiFrame& Frame, const FTab& Tab, float Side)
{
	const float SquareSide = std::max(std::floor(Side), MinPictureSide);
	const ImVec2 Corner = ImGui::GetCursorScreenPos();
	ImGui::Dummy(ImVec2(SquareSide, SquareSide));
	// Only a picture in sight is asked for: one would otherwise be drawn that nobody sees.
	if (!ImGui::IsItemVisible())
	{
		return;
	}

	// One picture of the asset, at the size that the largest square has, whatever room the tab has now: a tab that is
	// made larger or smaller has none drawn anew. The asset is loaded, so the picture is of the asset as it was read
	// and as the editor has changed it, and needs no stamp of its file, which a tile gives for an asset that is not.
	FUiThumbnails::FRequest Request;
	Request.AssetPath = Tab.AssetPath;
	Request.Size =
		std::clamp(static_cast<int32>(std::lround(FUiTheme::GetAssetPictureSize())), 1, FAssetPictures::MaxSize);
	const FUiThumbnails::FFound Picture = Frame.Previews.Find(Frame.Editor, Request);

	ImDrawList& DrawList = *ImGui::GetWindowDrawList();
	const ImVec2 SquareMax(Corner.x + SquareSide, Corner.y + SquareSide);
	DrawList.AddRectFilled(Corner, SquareMax, ImGui::GetColorU32(ImGuiCol_FrameBg));
	FUiRectangle Square;
	Square.Left = Corner.x;
	Square.Top = Corner.y;
	Square.Right = SquareMax.x;
	Square.Bottom = SquareMax.y;
	if (Picture.Texture != nullptr)
	{
		FUiPictures::DrawInSquare(Frame, DrawList, *Picture.Texture, Corner, SquareSide);
		Frame.Items.NamePart(Tab.ItemName + "/Picture", Square);
	}
	else if (!Picture.Error.empty() || !Picture.NothingToShow.empty())
	{
		// Why there is no picture, where it would be: in the colour of errors where it cannot be drawn, and in that of
		// what is disabled where the asset shows nothing, as a prefab of a light alone, which is no fault of the asset.
		const bool bIsUnreadable = !Picture.Error.empty();
		const std::string& Sentence = bIsUnreadable ? Picture.Error : Picture.NothingToShow;
		const FColor ErrorColor = FUiTheme::GetErrorColor();
		const ImU32 Color = bIsUnreadable ? IM_COL32(ErrorColor.R, ErrorColor.G, ErrorColor.B, ErrorColor.A)
										  : ImGui::GetColorU32(ImGuiCol_TextDisabled);
		const float Padding = ImGui::GetStyle().FramePadding.x;
		DrawList.PushClipRect(Corner, SquareMax, true);
		DrawList.AddText(ImGui::GetFont(),
			ImGui::GetFontSize(),
			ImVec2(Corner.x + Padding, Corner.y + Padding),
			Color,
			Sentence.data(),
			Sentence.data() + Sentence.size(),
			std::max(SquareSide - Padding * 2.0f, MinPictureSide));
		DrawList.PopClipRect();
		Frame.Items.NamePart(Tab.ItemName + (bIsUnreadable ? "/Unreadable" : "/NothingToShow"), Square);
	}
}

void FAssetEditors::DrawValues(FUiFrame& Frame, const FTab& Tab, const WAsset& Asset)
{
	if (!FPropertyEditor::BeginRows("##Rows"))
	{
		return;
	}

	// The values of an asset that the editor cannot change are shown as they are. While a game plays, a material is
	// the game's copy's and the scene being edited's at once, and the editor refuses to change it (D-083).
	const bool bCanChange = FEditedAssets::CanChange(Asset);
	const bool bIsPlaying = Frame.Editor.IsPlaying();
	ImGui::BeginDisabled(!bCanChange || bIsPlaying);
	for (const FProperty* const Property : FObjectProperties::GetSaved(*Asset.GetClass()))
	{
		const std::string Label = FUiText::MakePropertyLabel(Property->GetName());
		// The arrow that puts back the value of a new object is for a value that can be changed.
		const FJsonValue* const Default =
			bCanChange ? Defaults.Find(*Asset.GetClass(), *Property, Frame.Editor.GetScene()) : nullptr;
		if (std::optional<FPropertyChange> Change = Properties.DrawProperty(Frame,
				*Property,
				Property->GetValuePtr(&Asset),
				Label,
				std::format("{}/Properties/{}", Tab.ItemName, Property->GetName()),
				Default))
		{
			Pending.Change = std::move(Change);
			Pending.ChangedAssetPath = Tab.AssetPath;
			Pending.ChangedPropertyName = Property->GetName();
			Pending.ChangedPropertyLabel = Label;
		}
	}
	ImGui::EndDisabled();

	if (bCanChange && bIsPlaying)
	{
		ImGui::TableNextRow();
		ImGui::TableNextColumn();
		ImGui::TextDisabled("%s", "Game");
		ImGui::TableNextColumn();
		ImGui::TextWrapped("%s", "Materials are changed and saved once the game is stopped.");
		Frame.Items.NameLastItem(Tab.ItemName + "/Playing");
	}
	FPropertyEditor::EndRows();
}

void FAssetEditors::CarryOut(FUiFrame& Frame)
{
	if (Pending.Change.has_value())
	{
		ChangeStep.Begin(Frame.Editor, *Pending.Change, Pending.ChangedPropertyLabel);
		FUiCommands::SetAssetProperty(
			Frame.Editor, Pending.ChangedAssetPath, Pending.ChangedPropertyName, Pending.Change->Value);
	}
	// The menu bar, which has the window that says what could not be saved, saves at the start of the next frame.
	if (Pending.AssetToSave.has_value())
	{
		Frame.Requests.AssetToSave = *Pending.AssetToSave;
	}
}
