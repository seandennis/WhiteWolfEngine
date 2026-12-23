#include "Ui/ContentBrowser.h"

#include "Assets/AssetManager.h"
#include "Assets/AssetPictures.h"
#include "Assets/ContentIndex.h"
#include "Assets/EditedAssets.h"
#include "Editor.h"
#include "Math/Color.h"
#include "Object/Class.h"
#include "Rendering/EnvironmentMap.h"
#include "Rendering/Material.h"
#include "Rendering/StaticMesh.h"
#include "Rendering/Texture.h"
#include "Ui/ImGuiLibrary.h"
#include "Ui/ImportQueue.h"
#include "Ui/UiAsset.h"
#include "Ui/UiContent.h"
#include "Ui/UiDraggedContent.h"
#include "Ui/UiDroppedFiles.h"
#include "Ui/UiFrame.h"
#include "Ui/UiItems.h"
#include "Ui/UiKeyboardFocus.h"
#include "Ui/UiKeys.h"
#include "Ui/UiPictures.h"
#include "Ui/UiRectangle.h"
#include "Ui/UiRequests.h"
#include "Ui/UiStatistics.h"
#include "Ui/UiText.h"
#include "Ui/UiTheme.h"
#include "Ui/UiThumbnails.h"
#include "Viewport/ViewportDrop.h"
#include "Viewport/ViewportDropAction.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string_view>
#include <utility>

namespace
{
	/** How many lines the name of a tile has at most. */
	constexpr int32 NameLineCount = 2;

	/** How wide the tooltip of a tile is at most where it says why the tile has no picture, in heights of a letter. */
	constexpr float TooltipWidth = 30.0f;

	/** The flags of every row of the tree: a click on the arrow opens it, and a click beside goes to its place. */
	constexpr ImGuiTreeNodeFlags RowFlags =
		ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick | ImGuiTreeNodeFlags_SpanAvailWidth;

	/** Returns the folder that holds a path relative to the content directory, "" for one at its top. */
	std::string GetParentFolder(std::string_view Path)
	{
		const std::size_t Slash = Path.rfind('/');
		return Slash == std::string_view::npos ? std::string() : std::string(Path.substr(0, Slash));
	}

	/** Returns the last part of a path: the name of a folder or a file. */
	std::string_view GetLastPart(std::string_view Path)
	{
		const std::size_t Slash = Path.rfind('/');
		return Slash == std::string_view::npos ? Path : Path.substr(Slash + 1);
	}

	/** Returns the name of a file without what it ends in, as its tile shows it: "Crate" for "Models/Crate.glb". */
	std::string GetStem(std::string_view Path)
	{
		const std::string_view Name = GetLastPart(Path);
		const std::size_t Dot = Name.rfind('.');
		return std::string(Dot == std::string_view::npos || Dot == 0 ? Name : Name.substr(0, Dot));
	}

	/** Returns the part of an asset path after its "#": the name of the asset within its file. */
	std::string_view GetKey(std::string_view Path)
	{
		const std::size_t KeyStart = Path.find('#');
		return KeyStart == std::string_view::npos ? Path : Path.substr(KeyStart + 1);
	}

	/**
	 * Returns a text that Dear ImGui can know a widget by, made of a path. Every "#" is followed by a character that no
	 * path has, so that there is no "###" in it, after which the library would forget what came before.
	 */
	std::string MakeIdText(std::string_view Path)
	{
		constexpr char Separator = '\x01';
		std::string Text;
		Text.reserve(Path.size());
		for (const char Character : Path)
		{
			Text.push_back(Character);
			if (Character == '#')
			{
				Text.push_back(Separator);
			}
		}
		return Text;
	}

	/** Returns what an asset of a file of several is, by its class: nothing for a class that has no kind. */
	std::optional<EContentKind> FindKindOfAsset(const FUiAsset& Asset)
	{
		const WClass* const Class = WClass::FindByName(Asset.ClassName);
		if (Class == nullptr)
		{
			return std::nullopt;
		}
		if (Class->IsChildOf(WStaticMesh::StaticClass()))
		{
			return EContentKind::Mesh;
		}
		if (Class->IsChildOf(WMaterial::StaticClass()))
		{
			return EContentKind::Material;
		}
		if (Class->IsChildOf(WTexture::StaticClass()))
		{
			return EContentKind::Picture;
		}
		if (Class->IsChildOf(WEnvironmentMap::StaticClass()))
		{
			return EContentKind::Environment;
		}
		return std::nullopt;
	}

	/**
	 * Returns true if a tile of a kind shows the picture of its asset (FAssetPictures): a picture, an environment, a
	 * material, a mesh, a sound, whose picture is its waveform (D-128), or a prefab, a copy of its tree (D-135). A
	 * model file is not looked into for a picture (D-075), and a scene and a folder have none. A double click on a tile
	 * of such a kind opens the asset's editor in a tab of its own (FAssetEditors).
	 */
	bool HasPicture(const std::optional<EContentKind>& Kind)
	{
		return Kind == EContentKind::Picture || Kind == EContentKind::Environment || Kind == EContentKind::Material ||
			Kind == EContentKind::Mesh || Kind == EContentKind::Sound || Kind == EContentKind::Prefab;
	}

	/** The kinds that the list of kinds to show offers, in their order. */
	constexpr EContentKind FilterKinds[] = {EContentKind::Model,
		EContentKind::Mesh,
		EContentKind::Picture,
		EContentKind::Environment,
		EContentKind::Material,
		EContentKind::Sound,
		EContentKind::Prefab,
		EContentKind::Scene};

	/** Returns the word for the things of a kind, as the list of kinds to show says it. */
	const char* GetKindsWord(EContentKind Kind)
	{
		switch (Kind)
		{
			case EContentKind::Model:
				return "Models";
			case EContentKind::Mesh:
				return "Meshes";
			case EContentKind::Picture:
				return "Pictures";
			case EContentKind::Environment:
				return "Environments";
			case EContentKind::Material:
				return "Materials";
			case EContentKind::Sound:
				return "Sounds";
			case EContentKind::Prefab:
				return "Prefabs";
			case EContentKind::Scene:
				return "Scenes";
			default:
				return "Assets";
		}
	}

	/** Returns true if a path relative to the content directory is in a folder or below it; every path is below "". */
	bool IsBelow(std::string_view Path, std::string_view Folder)
	{
		return Folder.empty() ||
			(Path.size() > Folder.size() && Path.starts_with(Folder) && Path[Folder.size()] == '/');
	}

	/** Returns the word that says what a tile is, which is written where its picture will be. */
	const char* GetKindWord(const std::optional<EContentKind>& Kind)
	{
		if (!Kind.has_value())
		{
			return "Folder";
		}
		switch (*Kind)
		{
			case EContentKind::Model:
				return "Model";
			case EContentKind::Mesh:
				return "Mesh";
			case EContentKind::Picture:
				return "Picture";
			case EContentKind::Environment:
				return "Environment";
			case EContentKind::Material:
				return "Material";
			case EContentKind::Sound:
				return "Sound";
			case EContentKind::Prefab:
				return "Prefab";
			case EContentKind::Scene:
				return "Scene";
			default:
				return "Asset";
		}
	}

	ImU32 ToImColor(FColor Color)
	{
		return IM_COL32(Color.R, Color.G, Color.B, Color.A);
	}

	float MeasureText(std::string_view Text)
	{
		return ImGui::CalcTextSize(Text.data(), Text.data() + Text.size()).x;
	}

	/** Writes a text in the middle of a width, at a height. */
	void WriteCentered(ImDrawList& DrawList, const ImVec2& Corner, float Width, std::string_view Text, ImU32 Color)
	{
		const float Indent = std::max(0.0f, (Width - MeasureText(Text)) * 0.5f);
		DrawList.AddText(ImVec2(Corner.x + Indent, Corner.y), Color, Text.data(), Text.data() + Text.size());
	}

	/**
	 * Returns true if what is in a folder of the content can be named by an asset path, and so be imported or made
	 * there: not in a folder whose path has a "#", which begins the key of an asset.
	 */
	bool CanHoldAssets(std::string_view Folder)
	{
		return Folder.find('#') == std::string_view::npos;
	}
}

FContentBrowser::FContentBrowser(std::string InItemPrefix)
	: ItemPrefix(std::move(InItemPrefix))
{
}

void FContentBrowser::Draw(FUiFrame& Frame)
{
	Pending = FPending();
	KeepPlaceValid(Frame);

	// A model that is shown opened, and that can be looked into, stays loaded while it is shown, as its file is: the
	// pictures of its assets are drawn from it, one in each frame, and it would otherwise be read again for each.
	const bool bShowsFileOfContent = Place.Root == ERoot::Content && !Place.File.empty() && Frame.Content.HasProject();
	if (bShowsFileOfContent && Frame.Content.OpenFile(Frame.Editor, Place.File).Error.empty())
	{
		Frame.Content.HoldPackage(Frame.Editor, Place.File);
	}

	DrawToolbar(Frame);

	// The tree on the left, as wide as the user drags it, and the tiles beside it, both down to the bottom. A tree that
	// is given its width, as the default layout gives it, takes that in the place of the one it was dragged to, cannot
	// be dragged in that frame, and goes on from that width in the next.
	if (bResetTreeWidth)
	{
		ImGui::SetNextWindowSize(ImVec2(FUiTheme::GetContentTreeWidth(), 0.0f));
		bResetTreeWidth = false;
	}
	// The library remembers the width that a tree was dragged to with its settings, which the editor keeps from one run
	// to the next as its layout, unless the window that the view is in is no part of them: its tree then is none
	// either.
	const ImGuiWindowFlags TreeFlags = ImGui::GetCurrentWindowRead()->Flags & ImGuiWindowFlags_NoSavedSettings;
	if (ImGui::BeginChild("##Tree",
			ImVec2(FUiTheme::GetContentTreeWidth(), 0.0f),
			ImGuiChildFlags_ResizeX | ImGuiChildFlags_Borders,
			TreeFlags))
	{
		FUiKeys::KeepSceneKeys();
		DrawTree(Frame);
	}
	ImGui::EndChild();
	Frame.Items.NameLastItem(ItemPrefix + "/Tree");
	ImGui::SameLine();
	// What was made is selected among the tiles, and the keyboard goes with it: Delete, F2 and Ctrl+D are then the
	// view's, which shows what they would act on. The window that made it gave the keyboard back to where it was
	// before, earlier in the frame.
	if (bFocusTiles)
	{
		ImGui::SetNextWindowFocus();
		bFocusTiles = false;
	}
	// The tiles of another place, of another filter or of another project are shown from their top: the tiles are one
	// window whatever they show, which would otherwise keep where the tiles before were scrolled to. The same place
	// read again keeps it.
	const bool bShowsOtherTiles =
		TilesPlace != Place || TilesFilter != Filter || TilesContentDirectory != Frame.Content.GetContentDirectory();
	if (bShowsOtherTiles)
	{
		ImGui::SetNextWindowScroll(ImVec2(0.0f, 0.0f));
	}
	if (ImGui::BeginChild("##Tiles", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders))
	{
		FUiKeys::KeepSceneKeys();
		DrawTiles(Frame);

		// A right click beside the tiles is for the folder that is shown.
		constexpr ImGuiPopupFlags PlaceMenuFlags = ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems;
		if (IsFolderPlace(Frame) && ImGui::BeginPopupContextWindow("##PlaceMenu", PlaceMenuFlags))
		{
			DrawFolderMenuEntries(Frame, Place.Folder);
			ImGui::EndPopup();
		}
	}
	ImGui::EndChild();
	Frame.Items.NameLastItem(ItemPrefix + "/Tiles");

	// Files dropped anywhere else on the view go into the folder that is shown: where the mouse is, also while a list
	// is open, as one may have been when the user went to the program the files came from, and while the keyboard
	// holds an item active, as a number that Space began to change. What waits for an answer still keeps them away.
	constexpr ImGuiHoveredFlags ViewDropFlags = ImGuiHoveredFlags_ChildWindows |
		ImGuiHoveredFlags_AllowWhenBlockedByPopup | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem;
	if (Frame.DroppedFiles.IsWaiting() && ImGui::IsWindowHovered(ViewDropFlags))
	{
		const bool bIsFolder = Place.Root == ERoot::Content && Place.File.empty();
		TakeDrop(Frame, bIsFolder ? std::optional<std::string>(Place.Folder) : std::nullopt);
	}

	// A tile that is let go of in this frame, wherever, is dragged no more: the viewport, laid out before the view, has
	// taken it if it was let go of there. The library would keep what the drag carries until the end of the next
	// frame, and in that frame ask for Escape for a drag that is over, ahead of the menu bar, which a game would not
	// stop for.
	if (ImGui::IsMouseReleased(ImGuiMouseButton_Left) && FUiDraggedContent::FindDragged().has_value())
	{
		ImGui::ClearDragDrop();
	}

	CarryOut(Frame);
}

void FContentBrowser::TakeDropOnItem(FUiFrame& Frame, const std::optional<std::string>& Folder)
{
	// The item under the mouse, whatever the user was in the middle of: also while a list is open or the keyboard holds
	// an item active, and not the one with the keyboard's mark, which the library would otherwise take for the one
	// hovered while the mark is shown.
	constexpr ImGuiHoveredFlags ItemDropFlags = ImGuiHoveredFlags_AllowWhenBlockedByPopup |
		ImGuiHoveredFlags_AllowWhenBlockedByActiveItem | ImGuiHoveredFlags_NoNavOverride;
	if (Frame.DroppedFiles.IsWaiting() && ImGui::IsItemHovered(ItemDropFlags))
	{
		TakeDrop(Frame, Folder);
	}
}

void FContentBrowser::TakeDrop(FUiFrame& Frame, const std::optional<std::string>& Folder)
{
	Frame.DroppedFiles.bIsTaken = true;
	if (!Frame.Content.HasProject())
	{
		WW_LOG(LogEditor, Warning, "What was dropped was not imported: no project is open, to put it in.");
		return;
	}
	if (!Folder.has_value())
	{
		WW_LOG(LogEditor,
			Warning,
			"What was dropped was not imported: files are imported into a folder of the project's content, and not "
			"into what the engine has built in or into a file.");
		return;
	}
	if (!CanHoldAssets(*Folder))
	{
		WW_LOG(LogEditor,
			Warning,
			"What was dropped was not imported: no asset path can name what is in \"{}\", whose path has a \"#\".",
			*Folder);
		return;
	}
	Frame.Imports.Add(Frame.Editor, Frame.DroppedFiles.Files, *Folder);
}

void FContentBrowser::TakeMadeContent(FUiFrame& Frame)
{
	if (!Frame.Requests.ContentToSelect.has_value())
	{
		return;
	}

	// The window that made it was laid out after the content was read in this frame: it is read again, which the
	// command that made it asked for by changing the content's revision, or the place would be taken for gone. What
	// was made is then shown whole, where it is, in the project that is open now.
	constexpr bool bForceRead = false;
	Frame.Content.Refresh(Frame.Editor, bForceRead);
	ShownContentDirectory = Frame.Content.GetContentDirectory();
	const std::string& Path = *Frame.Requests.ContentToSelect;
	Place = FPlace{ERoot::Content, GetParentFolder(Path), std::string()};
	SelectedPath = Path;
	Filter = FContentFilter();
	bRevealPlace = true;
	bFocusTiles = true;
	Frame.Requests.ContentToSelect.reset();
}

void FContentBrowser::SelectImported(const FUiFrame& Frame)
{
	if (!Frame.Requests.ImportedToSelect.has_value())
	{
		return;
	}

	// A view that was not laid out since the project was opened, as that of a drawer that was not opened yet, still has
	// the place of the project before, or of none. It is brought to this project first, where it begins at the top, as
	// it is when it is next laid out: what is selected here would be thrown away with that place otherwise.
	KeepPlaceValid(Frame);

	// What was dropped and imported is selected where it is shown, and nothing moves for it: the files may have been
	// dropped on another folder, and the user may be doing something else in the view by then.
	const std::string& Imported = *Frame.Requests.ImportedToSelect;
	if (Place == FPlace{ERoot::Content, GetParentFolder(Imported), std::string()})
	{
		SelectedPath = Imported;
	}
}

void FContentBrowser::ResetTreeWidth()
{
	bResetTreeWidth = true;
}

void FContentBrowser::FocusSearch()
{
	bFocusSearch = true;
}

bool FContentBrowser::IsFolderPlace(const FUiFrame& Frame) const
{
	return Frame.Content.HasProject() && Place.Root == ERoot::Content && Place.File.empty() &&
		CanHoldAssets(Place.Folder);
}

void FContentBrowser::DrawFolderMenu(FUiFrame& Frame, const std::string& Folder)
{
	if (!CanHoldAssets(Folder))
	{
		return;
	}
	// The menu of the item that was laid out last: its own, as Dear ImGui knows that item by an identifier of its own.
	if (ImGui::BeginPopupContextItem())
	{
		DrawFolderMenuEntries(Frame, Folder);
		ImGui::EndPopup();
	}
}

void FContentBrowser::DrawFolderMenuEntries(FUiFrame& Frame, const std::string& Folder)
{
	// The menu has the keyboard while it is open, and the keys that act on the scene's selection do nothing in it.
	FUiKeys::KeepSceneKeys();
	// Files dropped on the menu are for its folder, which it offers to import into, wherever the menu lies: it opens at
	// the mouse and reaches over the rows or tiles of other folders, none of which counts as hovered under it, or lies
	// beside the tiles of the folder that is shown.
	if (Frame.DroppedFiles.IsWaiting() && ImGui::IsWindowHovered())
	{
		TakeDrop(Frame, Folder);
	}
	if (ImGui::MenuItem("New Folder..."))
	{
		Pending.NewFolderParent = Folder;
	}
	Frame.Items.NameLastItem(ItemPrefix + "/Menu/New Folder...");
	if (ImGui::MenuItem("New Material..."))
	{
		Pending.NewMaterialFolder = Folder;
	}
	Frame.Items.NameLastItem(ItemPrefix + "/Menu/New Material...");
	ImGui::Separator();
	if (ImGui::MenuItem("Import..."))
	{
		Pending.ImportFolder = Folder;
	}
	Frame.Items.NameLastItem(ItemPrefix + "/Menu/Import...");
}

void FContentBrowser::KeepPlaceValid(const FUiFrame& Frame)
{
	// Another project, or none: the view begins again at the top.
	const FUiContent& Content = Frame.Content;
	if (Content.GetContentDirectory() != ShownContentDirectory)
	{
		ShownContentDirectory = Content.GetContentDirectory();
		Place = FPlace();
		SelectedPath.clear();
		return;
	}
	if (Place.Root != ERoot::Content)
	{
		return;
	}

	// A folder or a model that is gone since, which another program may have taken away: the nearest place that is
	// still there.
	while (!Place.Folder.empty() && !Content.HasFolder(Place.Folder))
	{
		Place.Folder = GetParentFolder(Place.Folder);
		Place.File.clear();
	}
	if (!Place.File.empty())
	{
		const std::vector<const FContentIndex::FFile*> Files = Content.GetFiles(Place.Folder);
		const bool bHasFile =
			std::ranges::any_of(Files, [this](const FContentIndex::FFile* File) { return File->Path == Place.File; });
		if (!bHasFile)
		{
			Place.File.clear();
		}
	}
}

void FContentBrowser::DrawToolbar(FUiFrame& Frame)
{
	// A file is imported into the folder that is shown, which a model that is opened or the top of Engine is not.
	ImGui::BeginDisabled(!IsFolderPlace(Frame));
	if (ImGui::Button("Import"))
	{
		Pending.ImportFolder = Place.Folder;
	}
	ImGui::EndDisabled();
	Frame.Items.NameLastItem(ItemPrefix + "/Import");
	ImGui::SetItemTooltip("%s", "Import a file into the folder that is shown");

	ImGui::SameLine();
	if (ImGui::Button("Refresh"))
	{
		Pending.bRefresh = true;
	}
	Frame.Items.NameLastItem(ItemPrefix + "/Refresh");
	ImGui::SetItemTooltip("%s", "Read the content of the project again, for what another program changed");

	// The button is in the accent while some kinds are asked for, as a button that says what is in force is.
	ImGui::SameLine();
	const bool bHasKinds = !Filter.Kinds.empty();
	if (bHasKinds)
	{
		FUiTheme::PushChosenButtonColors();
	}
	if (ImGui::Button("Filters"))
	{
		ImGui::OpenPopup("##Kinds");
	}
	if (bHasKinds)
	{
		FUiTheme::PopChosenButtonColors();
	}
	Frame.Items.NameLastItem(ItemPrefix + "/Filters");
	ImGui::SetItemTooltip("%s", "Show only assets of some kinds");
	if (ImGui::BeginPopup("##Kinds"))
	{
		// Several kinds can be ticked one after another: the list stays open until the user goes elsewhere.
		ImGui::PushItemFlag(ImGuiItemFlags_AutoClosePopups, false);
		for (const EContentKind Kind : FilterKinds)
		{
			if (ImGui::MenuItem(GetKindsWord(Kind), nullptr, Filter.HasKind(Kind)))
			{
				Filter.ToggleKind(Kind);
			}
			Frame.Items.NameLastItem(std::format("{}/Filters/{}", ItemPrefix, GetKindsWord(Kind)));
		}
		ImGui::PopItemFlag();
		ImGui::EndPopup();
	}

	ImGui::SameLine();
	ImGui::SetNextItemWidth(-1.0f);
	if (bFocusSearch)
	{
		// The field that is laid out next has the keyboard from the next frame on. It holds the keyboard under the
		// view's prefix, until whoever asked for it releases it.
		Frame.KeyboardFocus.Ask(ItemPrefix);
		bFocusSearch = false;
	}
	// A field that is given the keyboard without a click, as here or with Tab, has what it holds selected, so that what
	// is typed next takes its place. The library selects it by itself only where the field is not the one that was
	// typed into last, to which it would otherwise add.
	const bool bIsGivenKeyboard = ImGui::GetCurrentContext()->NavActivateId == ImGui::GetID("##Search");
	const ImGuiInputTextFlags SearchFlags =
		bIsGivenKeyboard ? ImGuiInputTextFlags_AutoSelectAll : ImGuiInputTextFlags_None;
	ImGui::InputTextWithHint("##Search", "Search", &Filter.SearchText, SearchFlags);
	Frame.Items.NameLastItem(ItemPrefix + "/Search");
}

void FContentBrowser::DrawTree(FUiFrame& Frame)
{
	const FUiContent& Content = Frame.Content;
	if (Content.HasProject())
	{
		const std::vector<std::string>& TopFolders = Content.GetChildFolders(std::string());
		ImGuiTreeNodeFlags Flags = RowFlags | ImGuiTreeNodeFlags_DefaultOpen;
		if (TopFolders.empty())
		{
			Flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
		}
		if (Place.Root == ERoot::Content && Place.Folder.empty())
		{
			Flags |= ImGuiTreeNodeFlags_Selected;
		}
		if (bRevealPlace && Place.Root == ERoot::Content)
		{
			ImGui::SetNextItemOpen(true);
		}
		const bool bIsOpen = ImGui::TreeNodeEx("Content", Flags);
		Frame.Items.NameLastItem(ItemPrefix + "/Tree/Content");
		if (ImGui::IsItemClicked(ImGuiMouseButton_Left) && !ImGui::IsItemToggledOpen())
		{
			Pending.PlaceToShow = FPlace();
		}
		DrawFolderMenu(Frame, std::string());
		TakeDropOnItem(Frame, std::string());
		if (bIsOpen && !TopFolders.empty())
		{
			for (const std::string& Folder : TopFolders)
			{
				DrawFolderRow(Frame, Folder);
			}
			ImGui::TreePop();
		}
	}

	// What the engine has built in is there with or without a project, each file of it a place of its own.
	ImGuiTreeNodeFlags EngineFlags = RowFlags | ImGuiTreeNodeFlags_DefaultOpen;
	if (Place.Root == ERoot::Engine && Place.File.empty())
	{
		EngineFlags |= ImGuiTreeNodeFlags_Selected;
	}
	const bool bIsEngineOpen = ImGui::TreeNodeEx("Engine", EngineFlags);
	Frame.Items.NameLastItem(ItemPrefix + "/Tree/Engine");
	if (ImGui::IsItemClicked(ImGuiMouseButton_Left) && !ImGui::IsItemToggledOpen())
	{
		Pending.PlaceToShow = FPlace{ERoot::Engine, std::string(), std::string()};
	}
	TakeDropOnItem(Frame, std::nullopt);
	if (bIsEngineOpen)
	{
		for (const std::string& File : FAssetManager::GetBuiltInFiles())
		{
			ImGuiTreeNodeFlags FileFlags = RowFlags | ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
			if (Place.Root == ERoot::Engine && Place.File == File)
			{
				FileFlags |= ImGuiTreeNodeFlags_Selected;
			}
			// A row without rows below it pushes nothing, so the scope of its own can end right after it.
			ImGui::PushID(MakeIdText(File).c_str());
			ImGui::TreeNodeEx("Row", FileFlags, "%s", std::string(GetLastPart(File)).c_str());
			ImGui::PopID();
			Frame.Items.NameLastItem(std::format("{}/Tree/{}", ItemPrefix, File));
			if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
			{
				Pending.PlaceToShow = FPlace{ERoot::Engine, std::string(), File};
			}
			TakeDropOnItem(Frame, std::nullopt);
		}
		ImGui::TreePop();
	}

	bRevealPlace = false;
}

void FContentBrowser::DrawFolderRow(FUiFrame& Frame, const std::string& Folder)
{
	const std::vector<std::string>& Children = Frame.Content.GetChildFolders(Folder);
	ImGuiTreeNodeFlags Flags = RowFlags;
	if (Children.empty())
	{
		Flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
	}
	if (Place.Root == ERoot::Content && Place.Folder == Folder)
	{
		Flags |= ImGuiTreeNodeFlags_Selected;
	}
	// The tree opens down to a place that was gone to from a tile, and at it.
	const bool bIsAtPlace = Place.Folder == Folder || Place.Folder.starts_with(Folder + "/");
	if (bRevealPlace && Place.Root == ERoot::Content && bIsAtPlace)
	{
		ImGui::SetNextItemOpen(true);
	}

	// Dear ImGui knows the row by its path and shows its name whole, whatever is in it (D-076).
	const ImGuiID RowId = ImGui::GetID(MakeIdText(Folder).c_str());
	const bool bIsOpen = ImGui::TreeNodeEx(reinterpret_cast<const void*>(static_cast<std::uintptr_t>(RowId)),
		Flags,
		"%s",
		std::string(GetLastPart(Folder)).c_str());
	Frame.Items.NameLastItem(std::format("{}/Tree/Content/{}", ItemPrefix, Folder));
	if (ImGui::IsItemClicked(ImGuiMouseButton_Left) && !ImGui::IsItemToggledOpen())
	{
		Pending.PlaceToShow = FPlace{ERoot::Content, Folder, std::string()};
	}
	DrawFolderMenu(Frame, Folder);
	TakeDropOnItem(Frame, Folder);
	if (bIsOpen && !Children.empty())
	{
		for (const std::string& Child : Children)
		{
			DrawFolderRow(Frame, Child);
		}
		ImGui::TreePop();
	}
}

void FContentBrowser::DrawTiles(FUiFrame& Frame)
{
	if (Place.Root == ERoot::Content && !Frame.Content.HasProject())
	{
		ImGui::TextDisabled("%s", "No project is open. Its content is shown here once one is.");
		Frame.Items.NameLastItem(ItemPrefix + "/NoProject");
		return;
	}

	GatherTiles(Frame);
	if (!TilesError.empty())
	{
		const FColor ErrorColor = FUiTheme::GetErrorColor();
		ImGui::PushStyleColor(ImGuiCol_Text, ToImColor(ErrorColor));
		ImGui::TextWrapped("%s", TilesError.c_str());
		ImGui::PopStyleColor();
		Frame.Items.NameLastItem(ItemPrefix + "/Error");
	}
	if (Tiles.empty())
	{
		// Where something could not be read, that is why nothing is shown: it cannot be said to hold nothing.
		if (TilesError.empty())
		{
			const bool bIsNarrowing = Filter.IsNarrowing();
			ImGui::TextDisabled("%s", bIsNarrowing ? "Nothing here has that name and kind." : "Nothing is here.");
			Frame.Items.NameLastItem(ItemPrefix + (bIsNarrowing ? "/NothingFound" : "/Empty"));
		}
		return;
	}

	// As many tiles to a row as there is room for, and only the rows in sight laid out.
	const float TileWidth = FUiTheme::GetContentTileSize();
	const float Spacing = ImGui::GetStyle().ItemSpacing.x;
	const int32 ColumnCount =
		std::max(1, static_cast<int32>((ImGui::GetContentRegionAvail().x + Spacing) / (TileWidth + Spacing)));
	const int32 TileCount = static_cast<int32>(Tiles.size());
	ImGuiListClipper Clipper;
	Clipper.Begin((TileCount + ColumnCount - 1) / ColumnCount);
	while (Clipper.Step())
	{
		for (int32 Row = Clipper.DisplayStart; Row < Clipper.DisplayEnd; ++Row)
		{
			for (int32 Column = 0; Column < ColumnCount; ++Column)
			{
				const int32 TileIndex = Row * ColumnCount + Column;
				if (TileIndex >= TileCount)
				{
					break;
				}
				if (Column > 0)
				{
					ImGui::SameLine();
				}
				DrawTile(Frame, Tiles[static_cast<std::size_t>(TileIndex)]);
			}
		}
	}
	Clipper.End();

	// A click beside the tiles selects none.
	if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsAnyItemHovered())
	{
		SelectedPath.clear();
	}
}

void FContentBrowser::GatherTiles(FUiFrame& Frame)
{
	const FUiContent& Content = Frame.Content;
	const bool bIsGathered = TilesReadCount == Content.GetReadCount() && TilesPlace == Place && TilesFilter == Filter;
	if (bIsGathered)
	{
		return;
	}
	++Frame.Statistics.TileGatheringCount;
	TilesReadCount = Content.GetReadCount();
	TilesPlace = Place;
	TilesFilter = Filter;
	TilesContentDirectory = Content.GetContentDirectory();
	Tiles.clear();
	TilesError.clear();

	if (Place.Root == ERoot::Content && !Content.GetIndex().GetReadError().empty())
	{
		TilesError =
			std::format("Not all of the content of the project could be read: {}.", Content.GetIndex().GetReadError());
	}
	if (!Place.File.empty() || Filter.IsNarrowing())
	{
		GatherMatchingTiles(Frame);
		return;
	}

	if (Place.Root == ERoot::Engine)
	{
		for (const std::string& File : FAssetManager::GetBuiltInFiles())
		{
			const std::string Name(GetLastPart(File));
			Tiles.push_back({File, Name, Name, std::nullopt, ETileOpening::File});
		}
		return;
	}
	for (const std::string& Folder : Content.GetChildFolders(Place.Folder))
	{
		const std::string Name(GetLastPart(Folder));
		Tiles.push_back({Folder, Name, Name, std::nullopt, ETileOpening::Folder});
	}
	for (const FContentIndex::FFile* const File : Content.GetFiles(Place.Folder))
	{
		Tiles.push_back(MakeFileTile(*File));
	}
}

void FContentBrowser::GatherMatchingTiles(FUiFrame& Frame)
{
	// The assets of a file of several that is looked into: the place, or each file that the engine has built in.
	FUiContent& Content = Frame.Content;
	const auto AddAssets = [this, &Frame, &Content](const std::string& File)
	{
		const FUiContent::FOpenedFile& Opened = Content.OpenFile(Frame.Editor, File);
		if (!Opened.Error.empty())
		{
			TilesError = Opened.Error;
		}
		// The assets of a model ask for their pictures with the stamp of the model's file, as the content was read:
		// what a picture is drawn from while the model is not loaded. What the engine has built in has none.
		const FContentIndex::FFile* const IndexFile = Content.FindFile(File);
		const FFileStamp Stamp =
			IndexFile != nullptr ? FFileStamp{IndexFile->Size, IndexFile->WriteTime} : FFileStamp();
		for (const FUiAsset& Asset : Opened.Assets)
		{
			const std::optional<EContentKind> Kind = FindKindOfAsset(Asset);
			// An asset is named by its key, which names it in its file; the end of its path may be a mere number.
			const std::string Key(GetKey(Asset.Path));
			const bool bIsShown = Kind.has_value() ? Filter.Matches(Key, *Kind) : !Filter.IsNarrowing();
			if (bIsShown)
			{
				// An asset that has a picture has an editor, which a double click opens; any other is only shown.
				const ETileOpening Opening = HasPicture(Kind) ? ETileOpening::AssetEditor : ETileOpening::Nothing;
				Tiles.push_back({Asset.Path, Key, Key, Kind, Opening, Stamp});
			}
		}
	};
	if (!Place.File.empty())
	{
		AddAssets(Place.File);
		return;
	}
	if (Place.Root == ERoot::Engine)
	{
		for (const std::string& File : FAssetManager::GetBuiltInFiles())
		{
			AddAssets(File);
		}
		return;
	}

	// The files of the place and of every folder below it. A model is not looked into for its assets: it may be
	// large, and is looked into only when it is opened (D-075).
	for (const FContentIndex::FFile& File : Content.GetIndex().GetFiles())
	{
		if (IsBelow(File.Path, Place.Folder) && Filter.Matches(GetStem(File.Path), File.Kind))
		{
			Tiles.push_back(MakeFileTile(File));
		}
	}
}

FContentBrowser::FTile FContentBrowser::MakeFileTile(const FContentIndex::FFile& File)
{
	// Every other file of the content is one asset, as a picture, a material or a sound is, which has an editor.
	ETileOpening Opening = ETileOpening::AssetEditor;
	if (File.Kind == EContentKind::Model)
	{
		Opening = ETileOpening::File;
	}
	else if (File.Kind == EContentKind::Scene)
	{
		Opening = ETileOpening::Scene;
	}
	return {File.Path,
		GetStem(File.Path),
		std::string(GetLastPart(File.Path)),
		File.Kind,
		Opening,
		FFileStamp{File.Size, File.WriteTime}};
}

void FContentBrowser::DrawTile(FUiFrame& Frame, const FTile& Tile)
{
	const ImGuiStyle& Style = ImGui::GetStyle();
	const float Width = FUiTheme::GetContentTileSize();
	const float LineHeight = ImGui::GetTextLineHeight();
	const ImVec2 Size(Width, Width + Style.ItemInnerSpacing.y + LineHeight * static_cast<float>(NameLineCount));
	const std::string ItemName =
		std::format("{}/{}/{}", ItemPrefix, Tile.Opening == ETileOpening::Folder ? "Folder" : "Tile", Tile.Path);

	++Frame.Statistics.LaidOutTileCount;
	// The tile has no text of its own, so that whatever its name holds is shown whole (D-076).
	ImGui::PushID(MakeIdText(Tile.Path).c_str());
	const ImVec2 Corner = ImGui::GetCursorScreenPos();
	if (ImGui::Selectable("##Tile", Tile.Path == SelectedPath, ImGuiSelectableFlags_AllowDoubleClick, Size))
	{
		SelectedPath = Tile.Path;
		if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
		{
			switch (Tile.Opening)
			{
				case ETileOpening::Folder:
					Pending.PlaceToShow = FPlace{ERoot::Content, Tile.Path, std::string()};
					Pending.bRevealPlace = true;
					break;
				case ETileOpening::File:
					// A file that a narrowing found below the place is opened where it is, and shown whole: what was
					// looked for among files is not what its assets are called.
					Pending.PlaceToShow = FPlace{Place.Root,
						Place.Root == ERoot::Content ? GetParentFolder(Tile.Path) : Place.Folder,
						Tile.Path};
					Pending.bEndNarrowing = true;
					Pending.bRevealPlace = true;
					break;
				case ETileOpening::Scene:
					// The menu bar opens it, unless a game exists then, when the scene being edited waits unchanged
					// (D-083).
					Pending.SceneToOpen = Tile.Path;
					break;
				case ETileOpening::AssetEditor:
					// Opened when the second press comes up, below: it may yet begin a drag.
				case ETileOpening::Nothing:
				default:
					break;
			}
		}
	}
	// The tab of an asset opens in front, over the viewport, and takes the keyboard, which would end a drag that the
	// tile is held for: the second press of a double click that goes on to drag the tile to the viewport is a drag, and
	// opens nothing. So the editor is opened as that press comes up without the mouse having moved a drag's distance.
	const bool bIsDoubleClickReleased = ImGui::IsItemDeactivated() && ImGui::IsMouseReleased(ImGuiMouseButton_Left) &&
		ImGui::GetIO().MouseClickedLastCount[ImGuiMouseButton_Left] == 2 &&
		!ImGui::IsMouseDragPastThreshold(ImGuiMouseButton_Left);
	if (bIsDoubleClickReleased && Tile.Opening == ETileOpening::AssetEditor)
	{
		// The editors of assets open it in the next frame (FAssetEditors).
		Pending.AssetToOpen = Tile.Path;
	}
	Frame.Items.NameLastItem(ItemName);
	const bool bIsDragged = DragTile(Frame, Tile);
	// Only a tile in sight asks for its picture: the others would have pictures made that nobody sees.
	FUiThumbnails::FFound Picture;
	if (HasPicture(Tile.Kind) && ImGui::IsItemVisible())
	{
		FUiThumbnails::FRequest Request;
		Request.AssetPath = Tile.Path;
		Request.FileStamp = Tile.FileStamp;
		Request.Size = std::clamp(static_cast<int32>(std::lround(Width)), 1, FAssetPictures::MaxSize);
		Picture = Frame.Thumbnails.Find(Frame.Editor, Request);
	}
	if (Tile.Opening == ETileOpening::Folder)
	{
		DrawFolderMenu(Frame, Tile.Path);
		TakeDropOnItem(Frame, Tile.Path);
	}

	// A tile that is dragged has the tooltip of the drag by the mouse instead of its own.
	if (!bIsDragged && ImGui::BeginItemTooltip())
	{
		ImGui::TextUnformatted(Tile.WholeName.c_str());
		Frame.Items.NameLastItem(ItemName + "/Tooltip");
		ImGui::TextDisabled("%s", GetKindWord(Tile.Kind));
		Frame.Items.NameLastItem(ItemName + "/Tooltip/Kind");
		ImGui::TextDisabled("%s", Tile.Path.c_str());
		if (Tile.Opening == ETileOpening::Scene && Frame.Editor.IsPlaying())
		{
			ImGui::TextUnformatted("It can be opened once the game has stopped.");
			Frame.Items.NameLastItem(ItemName + "/Tooltip/Playing");
		}
		if (!Picture.Error.empty())
		{
			ImGui::PushTextWrapPos(ImGui::GetFontSize() * TooltipWidth);
			ImGui::TextUnformatted(Picture.Error.c_str());
			Frame.Items.NameLastItem(ItemName + "/Tooltip/Unreadable");
			ImGui::PopTextWrapPos();
		}
		// An asset that shows nothing, as a prefab of a light alone, has nothing wrong with it: its tile is as before a
		// picture is drawn, and the tooltip says why none comes.
		if (!Picture.NothingToShow.empty())
		{
			ImGui::PushTextWrapPos(ImGui::GetFontSize() * TooltipWidth);
			ImGui::TextDisabled("%s", Picture.NothingToShow.c_str());
			Frame.Items.NameLastItem(ItemName + "/Tooltip/NothingToShow");
			ImGui::PopTextWrapPos();
		}
		ImGui::EndTooltip();
	}

	// The picture of the asset: once it is made, as large as fits its square; until then, the word that says what the
	// asset is; and if it cannot be made, that it cannot be read. Along the bottom edge of the square, over what is
	// there of the picture, a band in the colour of the asset's kind.
	ImDrawList& DrawList = *ImGui::GetWindowDrawList();
	const ImVec2 PictureMax(Corner.x + Width, Corner.y + Width);
	DrawList.AddRectFilled(Corner, PictureMax, ImGui::GetColorU32(ImGuiCol_FrameBg));
	FUiRectangle PictureArea;
	PictureArea.Left = Corner.x;
	PictureArea.Top = Corner.y;
	PictureArea.Right = PictureMax.x;
	PictureArea.Bottom = PictureMax.y;
	const ImVec2 WordCorner(Corner.x, Corner.y + (Width - LineHeight) * 0.5f);
	if (Picture.Texture != nullptr)
	{
		FUiPictures::DrawInSquare(Frame, DrawList, *Picture.Texture, Corner, Width);
		Frame.Items.NamePart(ItemName + "/Picture", PictureArea);
	}
	else
	{
		const bool bIsUnreadable = !Picture.Error.empty();
		DrawList.PushClipRect(Corner, PictureMax, true);
		WriteCentered(DrawList,
			WordCorner,
			Width,
			bIsUnreadable ? "Cannot be read" : GetKindWord(Tile.Kind),
			bIsUnreadable ? ToImColor(FUiTheme::GetErrorColor()) : ImGui::GetColorU32(ImGuiCol_TextDisabled));
		DrawList.PopClipRect();
		if (bIsUnreadable)
		{
			Frame.Items.NamePart(ItemName + "/Unreadable", PictureArea);
		}
	}
	const float BandHeight = FUiTheme::GetContentBandHeight();
	DrawList.AddRectFilled(
		ImVec2(Corner.x, PictureMax.y - BandHeight), PictureMax, ToImColor(FUiTheme::GetContentKindColor(Tile.Kind)));

	// The name below it, on as many lines as it needs and the tile has.
	float LineTop = PictureMax.y + Style.ItemInnerSpacing.y;
	for (const std::string& Line : FUiText::FitLines(Tile.Name, Width, NameLineCount, MeasureText))
	{
		WriteCentered(DrawList, ImVec2(Corner.x, LineTop), Width, Line, ImGui::GetColorU32(ImGuiCol_Text));
		LineTop += LineHeight;
	}

	// A material whose changes are not saved yet has a mark, as its file does not say what it is.
	const bool bIsUnsaved =
		Tile.Kind == EContentKind::Material && Frame.Editor.GetEditedAssets().HasUnsavedChanges(Tile.Path);
	if (bIsUnsaved)
	{
		const float Radius = FUiTheme::GetContentBandHeight();
		const ImVec2 Center(PictureMax.x - Radius * 2.0f, Corner.y + Radius * 2.0f);
		DrawList.AddCircleFilled(Center, Radius, ToImColor(FUiTheme::GetWarningColor()));
		FUiRectangle Mark;
		Mark.Left = Center.x - Radius;
		Mark.Top = Center.y - Radius;
		Mark.Right = Center.x + Radius;
		Mark.Bottom = Center.y + Radius;
		Frame.Items.NamePart(ItemName + "/Unsaved", Mark);
	}
	ImGui::PopID();
}

bool FContentBrowser::DragTile(FUiFrame& Frame, const FTile& Tile)
{
	// The library drags only the item that holds the mouse, and takes every key for it from the moment it is asked to:
	// asked before the mouse has gone the distance of a drag, it would take the key of a shortcut that a click on a
	// tile ends with (D-070).
	const bool bMayBeDragged = Tile.Kind.has_value() && ImGui::IsMouseDragging(ImGuiMouseButton_Left);
	if (!bMayBeDragged ||
		!ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceNoHoldToOpenOthers | ImGuiDragDropFlags_PayloadAutoExpire))
	{
		return false;
	}
	SelectedPath = Tile.Path;
	FUiDraggedContent{*Tile.Kind, Tile.Path}.SetAsPayload();

	ImGui::TextUnformatted(Tile.WholeName.c_str());
	Frame.Items.NameLastItem(ItemPrefix + "/Drag");
	ImGui::TextDisabled("%s", GetKindWord(Tile.Kind));
	Frame.Items.NameLastItem(ItemPrefix + "/Drag/Kind");
	if (Frame.Requests.ContentDrop.has_value())
	{
		const FViewportDrop& Drop = *Frame.Requests.ContentDrop;
		const bool bIsRefused = Drop.Action == EViewportDropAction::None;
		ImGui::PushTextWrapPos(ImGui::GetFontSize() * TooltipWidth);
		if (bIsRefused)
		{
			ImGui::PushStyleColor(ImGuiCol_Text, ToImColor(FUiTheme::GetWarningColor()));
		}
		ImGui::TextUnformatted(Drop.Sentence.c_str());
		Frame.Items.NameLastItem(ItemPrefix + (bIsRefused ? "/Drag/Refused" : "/Drag/Drop"));
		if (bIsRefused)
		{
			ImGui::PopStyleColor();
		}
		ImGui::PopTextWrapPos();
	}
	ImGui::EndDragDropSource();
	return true;
}

void FContentBrowser::CarryOut(FUiFrame& Frame)
{
	if (Pending.PlaceToShow.has_value() && *Pending.PlaceToShow != Place)
	{
		Place = *Pending.PlaceToShow;
		SelectedPath.clear();
		bRevealPlace = Pending.bRevealPlace;
	}
	if (Pending.bEndNarrowing)
	{
		Filter = FContentFilter();
	}
	if (Pending.SceneToOpen.has_value())
	{
		Frame.Requests.SceneToOpen = *Pending.SceneToOpen;
	}
	if (Pending.AssetToOpen.has_value())
	{
		Frame.Requests.AssetToOpen = std::move(*Pending.AssetToOpen);
	}
	if (Pending.bRefresh)
	{
		Frame.Content.Refresh(Frame.Editor, true);
	}

	// The windows for these are the menu bar's, which opens them at the start of the next frame.
	if (Pending.ImportFolder.has_value())
	{
		Frame.Requests.ImportFolder = *Pending.ImportFolder;
	}
	if (Pending.NewFolderParent.has_value())
	{
		Frame.Requests.NewFolderParent = *Pending.NewFolderParent;
	}
	if (Pending.NewMaterialFolder.has_value())
	{
		Frame.Requests.NewMaterialFolder = *Pending.NewMaterialFolder;
	}
}
