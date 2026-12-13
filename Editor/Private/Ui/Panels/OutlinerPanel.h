#pragma once

#include "CoreMinimal.h"

#include "Math/Vector.h"

#include <optional>
#include <string>
#include <vector>

class FEditor;
class WEntity;
struct FUiFrame;

/**
 * The panel that lists the entities of the scene being edited as the tree they form. The user selects entities in
 * it, renames them, creates, copies and deletes them, and drags them onto one another to change the tree.
 *
 * A name is typed into a text field that the row of its entity turns into, and a renaming goes on only while that field
 * is laid out. One that is asked for while the panel is out of sight, closed, behind another tab of its place or folded
 * up, while a window that has to be answered is open, or while a button of the mouse is down, is not begun, and nothing
 * waits for the panel. One whose row is not laid out, below a row that is closed or left out by what is searched for,
 * or whose panel goes out of sight, has been left like one that the user clicked away from: the entity is given the
 * name that was typed, which is its own where nothing was. So has one that is in progress when the renaming of another
 * entity is asked for, which then begins; a renaming that is asked for the entity whose name is being typed changes
 * nothing. And the library gives the field the keyboard a frame after the renaming began, wherever the keyboard is by
 * then, and holds the field from then on: a renaming that has lost the keyboard by then, to a window that has to be
 * answered and opened in that frame or to something that was pressed in it, or in whose frame a button of the mouse is
 * down, is given up before its field is laid out, which would take the keyboard back, and the press with it. The field
 * holds the keyboard through FUiKeyboardFocus until the renaming ends, in whichever way, after which the mark of the
 * keyboard is hidden again if it was hidden before the renaming began. The keyboard stays in the outliner.
 */
class FOutlinerPanel
{
public:
	/** What the panel is called on its tab. Dear ImGui also knows the panel by this. */
	static constexpr const char* Title = "Outliner";

	/** What a new entity is called until the user gives it a name. */
	static constexpr const char* NewEntityName = "Entity";

	/** Lays the panel out, and does what the user asked for in it. */
	void Draw(FUiFrame& Frame);

private:
	/**
	 * What the user asked for while the rows were laid out. It is done once they all are, because a command that
	 * creates, destroys or moves an entity changes the lists that the rows are laid out from.
	 */
	struct FPending
	{
		/** The entity whose row was clicked. */
		std::optional<int64> ClickedEntityId;

		/** Set if a new entity was asked for, with the entity it is to be attached to, if any. */
		bool bCreateEntity = false;
		std::optional<int64> NewEntityParentId;

		/** Set if the text field of the entity being renamed was confirmed or left. */
		bool bCommitRename = false;

		/** Set if the text field of the entity being renamed was laid out, which it is with the row of the entity. */
		bool bIsRenameFieldLaidOut = false;

		bool bDuplicateSelection = false;
		bool bDeleteSelection = false;

		/** The entities that were dropped, and the entity they were dropped on; on none if at the root. */
		std::vector<int64> DroppedEntityIds;
		std::optional<int64> DropParentId;

		/** The entity whose eye was clicked, which is to be hidden in the viewport, or shown again. */
		std::optional<int64> EyeClickedEntityId;
	};

	/**
	 * Lays out the panel's window with its rows, and does what the user asked for in it.
	 *
	 * @return True if the rows were laid out, which they are not while the panel is closed, behind another tab of its
	 * place or folded up.
	 */
	bool DrawWindow(FUiFrame& Frame);

	/**
	 * Gives up the renaming whose field would get the keyboard in this frame, if the keyboard has left the panel since
	 * or a button of the mouse is down. Then starts the renaming that another part of the user interface, or this
	 * panel's own menu, asked for, unless a window that has to be answered is open, a button of the mouse is down or
	 * the entity is the one whose name is being typed; a name that is being typed for another entity is given to that
	 * one first. What was asked is taken away, begun or not. Call it inside the panel's window, before its rows are
	 * laid out.
	 */
	void BeginRenaming(FUiFrame& Frame);

	/** Lays out the row of an entity and, if the row is open, the rows of its children below it. */
	void DrawTree(FUiFrame& Frame, const WEntity& Entity);

	/**
	 * Lays out the row of one entity, as high as its name, with its eye at its end. A name that the row cuts off is
	 * shown whole while the mouse rests on the row.
	 *
	 * @param bHasChildRows True if the rows of the entity's children are to follow when the row is open.
	 * @return True if the row is open and has child rows: they follow, and then ImGui::TreePop.
	 */
	bool DrawRow(FUiFrame& Frame, const WEntity& Entity, bool bHasChildRows);

	/** Lays out the menu that a right click on a row opens. */
	void DrawRowMenu(FUiFrame& Frame, const WEntity& Entity);

	/**
	 * Lays out the text field that stands in for the name of the entity being renamed, in the scope of that entity, so
	 * that the library takes the field of one renaming for no other's.
	 *
	 * @param EntityId The entity being renamed.
	 * @param RightMargin How much room the field leaves at the end of the row, in pixels: for the eye.
	 */
	void DrawRenameField(FUiFrame& Frame, int64 EntityId, float RightMargin);

	/**
	 * Lays out the eye at the end of the row of an entity, which hides the entity in the viewport, or shows it again:
	 * an open eye while the entity is not hidden itself, one that is struck through while it is. An entity below a
	 * hidden one keeps the eye that is its own; that the viewport leaves it out, its dimmed name says. The row ends
	 * where the eye begins, so the eye is no part of the row: a click on it is none on the row.
	 *
	 * @param Corner Where its top left corner is on the surface.
	 * @param Size How wide and high it is: as high as the row.
	 */
	void DrawEye(FUiFrame& Frame, const WEntity& Entity, const FVector2f& Corner, float Size);

	/** Makes the last item a place where dragged entities can be dropped, to become children of the given entity. */
	void AcceptDroppedEntities(FUiFrame& Frame, std::optional<int64> ParentId);

	/** Lays out the part of the panel below the rows: a place to drop entities and to ask for a new one. */
	void DrawEmptySpace(FUiFrame& Frame);

	/** Does what the user asked for while the panel was laid out. */
	void CarryOut(FUiFrame& Frame);

	/**
	 * Ends the renaming, if there is one, as confirming or leaving its text field does: the entity is given the name
	 * that was typed, unless it has that name already or is gone.
	 */
	void CommitRenaming(FEditor& Editor);

	/** What the user has typed into the search field; only entities whose names contain it are listed. */
	std::string SearchText;

	/** The entity whose name is being typed, and what has been typed so far. */
	std::optional<int64> RenamedEntityId;
	std::string RenameText;

	/** True until the library has been asked to give the text field for the name the keyboard, which its row does. */
	bool bFocusRenameField = false;

	/**
	 * True if the library was asked to give the text field the keyboard when the rows were last laid out: it does so in
	 * the frame after, wherever the keyboard is by then.
	 */
	bool bIsKeyboardDue = false;

	FPending Pending;
};
