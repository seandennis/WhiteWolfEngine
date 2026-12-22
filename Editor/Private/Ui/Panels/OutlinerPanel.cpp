#include "Ui/Panels/OutlinerPanel.h"

#include "Editor.h"
#include "Object/ObjectPtr.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Ui/ImGuiLibrary.h"
#include "Ui/Panels/UiPanel.h"
#include "Ui/UiCommands.h"
#include "Ui/UiFrame.h"
#include "Ui/UiIcons.h"
#include "Ui/UiItems.h"
#include "Ui/UiKeyboardFocus.h"
#include "Ui/UiRequests.h"
#include "Ui/UiText.h"
#include "Ui/UiWorkspace.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <limits>
#include <optional>
#include <string>
#include <utility>

namespace
{
	/** What Dear ImGui calls the thing that is dragged when a row is: the identifier of the row's entity. */
	constexpr const char* EntityPayloadType = "WhiteWolfEntity";

	/**
	 * Returns the entities that go where a dragged row goes: everything that is selected if the row is among it,
	 * and the row's entity alone if it is not.
	 */
	std::vector<int64> GetDraggedEntities(const FEditor& Editor, int64 DraggedEntityId)
	{
		std::vector<int64> Selection = Editor.GetSelection();
		if (std::ranges::find(Selection, DraggedEntityId) != Selection.end())
		{
			return Selection;
		}
		return {DraggedEntityId};
	}

	/**
	 * Lays out an entry of a menu of the outliner, and gives it the name "Outliner/Menu/<Label>".
	 *
	 * @param bIsEnabled False for an entry that is laid out as one that cannot be chosen, which it then is not.
	 * @return True if the entry was chosen.
	 */
	bool MenuEntry(FUiFrame& Frame, const char* Label, const char* Shortcut = nullptr, bool bIsEnabled = true)
	{
		const bool bWasChosen = ImGui::MenuItem(Label, Shortcut, false, bIsEnabled);
		Frame.Items.NameLastItem(std::format("Outliner/Menu/{}", Label));
		return bWasChosen;
	}

	/** How wide the tooltip that shows a name whole is at most, in heights of a letter. */
	constexpr float TooltipWidth = 40.0f;

	/**
	 * Returns true if the mouse is over the room of the window being laid out in which what it holds is laid out and
	 * seen: where the rows of the outliner are. The library takes all of a window to be under the mouse, also the bar
	 * along its top and the line around it, and of what is no part of that room only the buttons on the bar, the bars
	 * that the window is scrolled by and the edges and corners that it is sized by are items too. So the bar of a panel
	 * that floats is under the mouse as the window, and as no item.
	 */
	bool IsMouseOverContent()
	{
		// The library cuts what is laid out in the window to this room, and takes none of it to be under the mouse
		// outside it.
		return ImGui::GetCurrentWindowRead()->InnerClipRect.Contains(ImGui::GetIO().MousePos);
	}
}

void FOutlinerPanel::Draw(FUiFrame& Frame)
{
	Pending = FPending();
	if (!DrawWindow(Frame))
	{
		// A name is typed only in a panel that is in sight. What was asked of one that is not does not wait until it
		// is, when the user is doing something else, and a renaming that the panel was in the middle of has been left,
		// which the library does not say of a text field that is not laid out.
		Frame.Requests.EntityToRename.reset();
		CommitRenaming(Frame.Editor);
	}

	// A renaming ends within this function, in whichever way it ends: with Enter or Escape, by going elsewhere, out of
	// sight, or given up in the frame after it began. Its field held the keyboard until then, and the mark of the
	// keyboard that the field showed is hidden again if it was hidden before, before the next frame would give Space to
	// what the mark is on.
	if (!RenamedEntityId.has_value())
	{
		Frame.KeyboardFocus.Release(Title);
	}
}

bool FOutlinerPanel::DrawWindow(FUiFrame& Frame)
{
	if (!Frame.Workspace.bShowOutliner)
	{
		return false;
	}

	// The panel does not scroll sideways. The library gives a row the room of its whole name, also where the name is
	// cut off, and would let the wheel scroll a panel with a long name in it sideways: the rows and their eyes would
	// leave the panel, and nothing more of the name would come into sight, as the row ends where its eye begins.
	constexpr float Unchanged = -1.0f;
	ImGui::SetNextWindowScroll(ImVec2(0.0f, Unchanged));
	const bool bIsInSight = FUiPanel::Begin(Frame, Title, Frame.Workspace.bShowOutliner);
	if (bIsInSight)
	{
		ImGui::SetNextItemWidth(-1.0f);
		ImGui::InputTextWithHint("##Search", "Search", &SearchText);
		Frame.Items.NameLastItem("Outliner/Search");

		BeginRenaming(Frame);

		const WScene& Scene = Frame.Editor.GetScene();
		if (SearchText.empty())
		{
			for (const TObjectPtr<WEntity>& Root : Scene.GetRootEntities())
			{
				DrawTree(Frame, *Root);
			}
		}
		else
		{
			// What is searched for is listed by itself, without the entities around it.
			for (const WEntity* const Entity : Scene.GetAllEntities())
			{
				if (FUiText::ContainsIgnoringCase(Entity->GetName(), SearchText))
				{
					DrawRow(Frame, *Entity, false);
				}
			}
		}

		DrawEmptySpace(Frame);
		CarryOut(Frame);
	}
	ImGui::End();
	return bIsInSight;
}

void FOutlinerPanel::BeginRenaming(FUiFrame& Frame)
{
	// The library gives the text field the keyboard in the frame after the one in which it was asked to, as the
	// renaming began, and wherever the keyboard is by then: it would take it back from a window that has to be answered
	// and opened since, so that what is typed for that window became the name. And the field is from then on the item
	// that the library holds: a button of the mouse that went down in that frame would lose its click to the field,
	// where it went down on something that is laid out before the field, or not be taken at all, where on something
	// after it. So a renaming that has lost the keyboard by then, or in whose frame a button of the mouse is down, is
	// given up before its field is laid out: the row is a row, and a press is taken where it lands. No button was down
	// when the renaming began, so one that is down went down in this frame, and nothing was typed into the field yet.
	const bool bIsKeyboardDueNow = bIsKeyboardDue;
	bIsKeyboardDue = false;
	if (bIsKeyboardDueNow && (!ImGui::IsWindowFocused() || ImGui::IsAnyMouseDown()))
	{
		RenamedEntityId.reset();
	}

	// What was asked does not wait, whatever keeps it from being done in this frame.
	const std::optional<int64> RequestedEntityId = Frame.Requests.EntityToRename;
	Frame.Requests.EntityToRename.reset();
	if (!RequestedEntityId.has_value())
	{
		return;
	}

	// A window that has to be answered is answered first: no name is typed below it, and asking for the keyboard would
	// make this panel the window that has it at once. Nor is a name typed while a button of the mouse is down: the
	// field would take the keyboard from what the button holds, a drag of the gizmo or a flight of the camera, which
	// would end there, or from what the button went down on in this frame, whose click would be lost. And the entity
	// whose name is being typed is being renamed already: what was typed for it stays as it is.
	const bool bIsAnswerAwaited = ImGui::GetTopMostPopupModal() != nullptr;
	const bool bIsBeingRenamed = RenamedEntityId == RequestedEntityId;
	if (bIsAnswerAwaited || ImGui::IsAnyMouseDown() || bIsBeingRenamed)
	{
		return;
	}
	const WEntity* const Entity = Frame.Editor.GetScene().FindEntityById(*RequestedEntityId);
	if (Entity == nullptr)
	{
		return;
	}

	// A name that is being typed for another entity is given to that one first, as going elsewhere gives it. Giving it
	// is a command, after which nothing of the scene is used that was found before: the name to begin with is read
	// first.
	std::string Name = Entity->GetName();
	CommitRenaming(Frame.Editor);
	RenamedEntityId = RequestedEntityId;
	RenameText = std::move(Name);
	bFocusRenameField = true;
}

void FOutlinerPanel::DrawTree(FUiFrame& Frame, const WEntity& Entity)
{
	const std::vector<TObjectPtr<WEntity>>& Children = Entity.GetChildren();
	if (DrawRow(Frame, Entity, !Children.empty()))
	{
		for (const TObjectPtr<WEntity>& Child : Children)
		{
			DrawTree(Frame, *Child);
		}
		ImGui::TreePop();
	}
}

bool FOutlinerPanel::DrawRow(FUiFrame& Frame, const WEntity& Entity, bool bHasChildRows)
{
	const int64 EntityId = Entity.GetId();
	const bool bIsBeingRenamed = RenamedEntityId == EntityId;

	ImGuiTreeNodeFlags Flags = ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_DefaultOpen |
		ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick;
	if (!bHasChildRows)
	{
		// A row with nothing below it has no arrow, and nothing has to be closed after it.
		Flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
	}
	if (Frame.Editor.IsSelected(EntityId))
	{
		Flags |= ImGuiTreeNodeFlags_Selected;
	}
	if (bIsBeingRenamed)
	{
		// The text field lies on the row, where the name was.
		Flags |= ImGuiTreeNodeFlags_AllowOverlap;
	}

	// The name is measured before the row is laid out, as the library measures it for the row: a row is as high as its
	// name, a line of text or more where the name has line breaks in it, and where it ends has to be known first.
	const char* const Label = bIsBeingRenamed ? "" : Entity.GetName().c_str();
	const ImVec2 LabelSize = ImGui::CalcTextSize(Label);

	// A game shows everything, and nothing is hidden in it: there are no eyes while one plays. An eye is a square as
	// high as its row, at the end of the row, and begins on a whole pixel.
	const bool bHasEye = !Frame.Editor.IsPlaying();
	const float RowLeft = ImGui::GetCursorScreenPos().x;
	const float RowRight = RowLeft + ImGui::GetContentRegionAvail().x;
	const float EyeSize = LabelSize.y;
	const float EyeLeft = std::floor(RowRight - EyeSize);
	const float NameRight = RowLeft + ImGui::GetTreeNodeToLabelSpacing() + LabelSize.x;
	const bool bIsNameCut = NameRight > (bHasEye ? EyeLeft : RowRight);

	// What the viewport leaves out has its name in the colour of what cannot be used.
	const bool bIsLeftOut = Frame.Editor.IsLeftOutOfViewport(EntityId);
	if (bIsLeftOut)
	{
		ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetColorU32(ImGuiCol_TextDisabled));
	}
	if (bHasEye)
	{
		// The row ends where its eye begins: its name and the bar behind it are cut off there, and the library takes
		// an item to be under the mouse only where it can be seen. So nothing of a row lies on its eye, the mouse on
		// the eye is on the eye alone from the first frame on, and a row is used as it was before there were eyes.
		constexpr float Unbounded = std::numeric_limits<float>::max();
		ImGui::PushClipRect(ImVec2(-Unbounded, -Unbounded), ImVec2(EyeLeft, Unbounded), true);
	}
	// Dear ImGui tells rows apart by the identifier, so two entities may have the same name.
	const void* const RowId = reinterpret_cast<const void*>(static_cast<std::intptr_t>(EntityId));
	const bool bIsOpen = ImGui::TreeNodeEx(RowId, Flags, "%s", Label);
	// Named while it is cut off: the row is what can be seen of it.
	Frame.Items.NameLastItem(std::format("Outliner/{}", EntityId));
	if (bHasEye)
	{
		ImGui::PopClipRect();
	}
	if (bIsLeftOut)
	{
		ImGui::PopStyleColor();
	}
	const float RowTop = ImGui::GetItemRectMin().y;

	// A click on the arrow opens or closes the row and selects nothing. Pressing the button on a row that is
	// selected with others may be the start of dragging them all, so it selects that row alone only once the
	// button comes up again without the mouse having gone anywhere.
	const ImGuiIO& Io = ImGui::GetIO();
	const bool bIsOneOfSeveral = Frame.Editor.IsSelected(EntityId) && !Io.KeyCtrl;
	if (bIsOneOfSeveral)
	{
		const bool bWasDragged =
			Io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] >= Io.MouseDragThreshold * Io.MouseDragThreshold;
		if (ImGui::IsItemHovered() && ImGui::IsMouseReleased(ImGuiMouseButton_Left) && !bWasDragged)
		{
			Pending.ClickedEntityId = EntityId;
		}
	}
	else if (ImGui::IsItemClicked(ImGuiMouseButton_Left) && !ImGui::IsItemToggledOpen())
	{
		Pending.ClickedEntityId = EntityId;
	}

	if (ImGui::BeginDragDropSource())
	{
		ImGui::SetDragDropPayload(EntityPayloadType, &EntityId, sizeof(EntityId));
		const std::size_t DraggedCount = GetDraggedEntities(Frame.Editor, EntityId).size();
		if (DraggedCount == 1)
		{
			ImGui::TextUnformatted(Entity.GetName().c_str());
		}
		else
		{
			ImGui::TextUnformatted(std::format("{} entities", DraggedCount).c_str());
		}
		ImGui::EndDragDropSource();
	}
	AcceptDroppedEntities(Frame, EntityId);

	DrawRowMenu(Frame, Entity);

	// A name that its row cuts off is shown whole while the mouse rests on the row. Not while something is dragged:
	// what is dragged is then named beside the mouse.
	if (bIsNameCut && ImGui::GetDragDropPayload() == nullptr && ImGui::BeginItemTooltip())
	{
		ImGui::PushTextWrapPos(ImGui::GetFontSize() * TooltipWidth);
		ImGui::TextUnformatted(Label);
		Frame.Items.NameLastItem(std::format("Outliner/{}/Whole", EntityId));
		ImGui::PopTextWrapPos();
		ImGui::EndTooltip();
	}

	if (bIsBeingRenamed)
	{
		DrawRenameField(Frame, EntityId, bHasEye ? RowRight - EyeLeft + ImGui::GetStyle().ItemSpacing.x : 0.0f);
	}
	if (bHasEye)
	{
		DrawEye(Frame, Entity, FVector2f(EyeLeft, RowTop), EyeSize);
	}
	return bIsOpen && bHasChildRows;
}

void FOutlinerPanel::DrawEye(FUiFrame& Frame, const WEntity& Entity, const FVector2f& Corner, float Size)
{
	const int64 EntityId = Entity.GetId();
	ImGui::SameLine();
	ImGui::SetCursorScreenPos(ImVec2(Corner.x, Corner.y));
	ImGui::PushID(reinterpret_cast<const void*>(static_cast<std::intptr_t>(EntityId)));
	const bool bIsHidden = Frame.Editor.IsHidden(EntityId);
	const bool bWasClicked = bIsHidden ? FUiIcons::HiddenButton("##Eye", Size) : FUiIcons::ShownButton("##Eye", Size);
	ImGui::PopID();
	Frame.Items.NameLastItem(std::format("Outliner/{}/Eye", EntityId));
	ImGui::SetItemTooltip("%s", bIsHidden ? "Show in the viewport" : "Hide in the viewport");
	if (bWasClicked)
	{
		Pending.EyeClickedEntityId = EntityId;
	}
	// The row is no place to drop on where its eye is, so the eye is one itself: what is let go of anywhere along the
	// row goes below the row's entity.
	AcceptDroppedEntities(Frame, EntityId);
}

void FOutlinerPanel::DrawRowMenu(FUiFrame& Frame, const WEntity& Entity)
{
	const int64 EntityId = Entity.GetId();

	// A right click on a row that is not selected selects it first: the menu is about what is selected.
	if (ImGui::IsItemClicked(ImGuiMouseButton_Right) && !Frame.Editor.IsSelected(EntityId))
	{
		Pending.ClickedEntityId = EntityId;
	}

	if (ImGui::BeginPopupContextItem())
	{
		if (MenuEntry(Frame, "Create Child Entity"))
		{
			Pending.bCreateEntity = true;
			Pending.NewEntityParentId = EntityId;
		}
		ImGui::Separator();
		if (MenuEntry(Frame, "Rename", "F2"))
		{
			Frame.Requests.EntityToRename = EntityId;
		}
		if (MenuEntry(Frame, "Duplicate", "Ctrl+D"))
		{
			Pending.bDuplicateSelection = true;
		}
		if (MenuEntry(Frame, "Delete", "Del"))
		{
			Pending.bDeleteSelection = true;
		}
		// A prefab is a file of the project, made of the scene being edited, which waits unchanged while a game plays.
		// It is of the row's entity, which is not the one selected last where the row is one of several selected.
		ImGui::Separator();
		const bool bCanMakePrefab = Frame.Editor.GetProject() != nullptr && !Frame.Editor.IsPlaying();
		if (MenuEntry(Frame, "Create Prefab...", nullptr, bCanMakePrefab))
		{
			Frame.Requests.EntityToMakePrefabOf = EntityId;
		}
		ImGui::EndPopup();
	}
}

void FOutlinerPanel::DrawRenameField(FUiFrame& Frame, int64 EntityId, float RightMargin)
{
	Pending.bIsRenameFieldLaidOut = true;
	ImGui::SameLine();
	if (bFocusRenameField)
	{
		// The field that is laid out next has the keyboard from the next frame on, if the panel still has it then and
		// no button of the mouse is down. It holds the keyboard until the renaming ends (Draw).
		Frame.KeyboardFocus.Ask(Title);
		bFocusRenameField = false;
		bIsKeyboardDue = true;
	}
	ImGui::SetNextItemWidth(-std::max(RightMargin, 1.0f));
	// The library knows a field by the names around it, which the rows that have no rows below them share, and holds
	// what is being typed under that. In the scope of its entity, the field of one renaming is not the field of the
	// one before it, whose text the library would otherwise go on writing into this one.
	ImGui::PushID(reinterpret_cast<const void*>(static_cast<std::intptr_t>(EntityId)));
	const bool bWasEntered = ImGui::InputText(
		"##Rename", &RenameText, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
	ImGui::PopID();
	Frame.Items.NameLastItem("Outliner/Rename");

	// Enter gives the entity the name, and so does going elsewhere; Escape leaves it as it was.
	const bool bWasLeft = ImGui::IsItemDeactivated();
	const bool bWasCancelled = bWasLeft && ImGui::IsKeyPressed(ImGuiKey_Escape);
	if (bWasCancelled)
	{
		RenamedEntityId.reset();
	}
	else if (bWasEntered || bWasLeft)
	{
		Pending.bCommitRename = true;
	}
}

void FOutlinerPanel::AcceptDroppedEntities(FUiFrame& Frame, std::optional<int64> ParentId)
{
	if (!ImGui::BeginDragDropTarget())
	{
		return;
	}

	// What is being dragged is looked at before it is accepted, so that a place where it cannot go does not
	// light up as one where it can.
	const ImGuiPayload* const Dragged = ImGui::GetDragDropPayload();
	const bool bIsEntity =
		Dragged != nullptr && Dragged->IsDataType(EntityPayloadType) && Dragged->DataSize == sizeof(int64);
	if (bIsEntity)
	{
		int64 DraggedEntityId = 0;
		std::memcpy(&DraggedEntityId, Dragged->Data, sizeof(DraggedEntityId));
		std::vector<int64> EntityIds = GetDraggedEntities(Frame.Editor, DraggedEntityId);
		const bool bCanDrop = FUiCommands::CanAttachEntities(Frame.Editor, EntityIds, ParentId);
		if (bCanDrop && ImGui::AcceptDragDropPayload(EntityPayloadType) != nullptr)
		{
			Pending.DroppedEntityIds = std::move(EntityIds);
			Pending.DropParentId = ParentId;
		}
	}
	ImGui::EndDragDropTarget();
}

void FOutlinerPanel::DrawEmptySpace(FUiFrame& Frame)
{
	// Whatever room the rows leave, and at least a row's worth, so that there is always a place to drop on.
	const ImVec2 Available = ImGui::GetContentRegionAvail();
	ImGui::Dummy(ImVec2(Available.x, std::max(Available.y, ImGui::GetFrameHeight())));
	Frame.Items.NameLastItem("Outliner/Empty");
	AcceptDroppedEntities(Frame, std::nullopt);

	// A right click beside the rows opens the menu, and so does the key that opens menus. The library would take a
	// right click on the bar of the panel, where the panel floats, for one beside the rows too, and open the menu
	// there, or open it there again where it is open. So in a frame in which the right button comes up over the panel,
	// as the library asks that, but not over the room of its rows, the menu is laid out if it is open, and is not
	// opened. Where the button comes up over another window, the library opens nothing for it, and the key opens the
	// menu in that frame too.
	constexpr const char* MenuName = "##EmptySpaceMenu";
	constexpr ImGuiPopupFlags MenuFlags = ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems;
	const bool bIsReleasedOffRows = ImGui::IsMouseReleased(ImGuiMouseButton_Right) &&
		ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByPopup) && !IsMouseOverContent();
	const bool bIsMenuOpen =
		bIsReleasedOffRows ? ImGui::BeginPopup(MenuName) : ImGui::BeginPopupContextWindow(MenuName, MenuFlags);
	if (bIsMenuOpen)
	{
		if (MenuEntry(Frame, "Create Entity"))
		{
			Pending.bCreateEntity = true;
		}
		ImGui::EndPopup();
	}
}

void FOutlinerPanel::CarryOut(FUiFrame& Frame)
{
	FEditor& Editor = Frame.Editor;

	if (Pending.ClickedEntityId.has_value())
	{
		// With Ctrl held, a click adds an entity to what is selected or takes it out; without, it selects it alone.
		if (ImGui::GetIO().KeyCtrl)
		{
			FUiCommands::ToggleSelection(Editor, *Pending.ClickedEntityId);
		}
		else
		{
			FUiCommands::SetSelection(Editor, {*Pending.ClickedEntityId});
		}
	}
	else
	{
		// A click on the empty part of the list selects nothing. A press on the bar of the panel, where it floats, is
		// none: it drags the panel, or folds it up or unfolds it, and the bar is no item but no part of the list.
		const bool bClickedEmptySpace = ImGui::IsWindowHovered() && !ImGui::IsAnyItemHovered() &&
			IsMouseOverContent() && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
		if (bClickedEmptySpace && !Editor.GetSelection().empty())
		{
			FUiCommands::SetSelection(Editor, {});
		}
	}

	// A renaming goes on only while its text field is laid out, which it is with the row of its entity. Where that row
	// is below a row that is closed, or left out by what is searched for, the renaming has been left, which the library
	// does not say of a field that is not laid out.
	if (Pending.bCommitRename || !Pending.bIsRenameFieldLaidOut)
	{
		CommitRenaming(Editor);
	}

	if (Pending.bCreateEntity)
	{
		FUiCommands::CreateEntity(Editor, NewEntityName, Pending.NewEntityParentId);
	}
	if (Pending.bDuplicateSelection)
	{
		FUiCommands::DuplicateEntities(Editor, Editor.GetSelection());
	}
	if (Pending.bDeleteSelection)
	{
		FUiCommands::DeleteEntities(Editor, Editor.GetSelection());
	}
	if (!Pending.DroppedEntityIds.empty())
	{
		FUiCommands::AttachEntities(Editor, Pending.DroppedEntityIds, Pending.DropParentId);
	}
	if (Pending.EyeClickedEntityId.has_value())
	{
		FUiCommands::ToggleHidden(Editor, *Pending.EyeClickedEntityId);
	}
}

void FOutlinerPanel::CommitRenaming(FEditor& Editor)
{
	if (!RenamedEntityId.has_value())
	{
		return;
	}

	// A name that is confirmed as it was changes nothing, and is no step of the history.
	const WEntity* const Entity = Editor.GetScene().FindEntityById(*RenamedEntityId);
	if (Entity != nullptr && Entity->GetName() != RenameText)
	{
		FUiCommands::RenameEntity(Editor, *RenamedEntityId, RenameText);
	}
	RenamedEntityId.reset();
}
