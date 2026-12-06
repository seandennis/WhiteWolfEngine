#pragma once

#include "CoreMinimal.h"

#include <optional>
#include <string>

class FJsonValue;

/**
 * What the editor remembers of the entities that were copied last (Entity.Copy): the document that they were written
 * as, and how far the identifiers in it still name what they named when it was written.
 *
 * A document of entities (FSceneSerializer::SaveEntitiesToJson) names what it does not hold by identifier: the parent
 * of an entity that was copied without it, and whatever else of the scene a property refers to. Pasted into the scene
 * that it was copied from, it finds those again, as a duplicate does: FSceneSerializer::LoadEntitiesFromJson follows
 * the identifiers below a limit. That is right only while an identifier means what it meant. A scene gives each
 * identifier out once, so it does, until the scene is taken back to before something was made and then makes
 * something else, which gets the same identifier: after an undo that is followed by a change, and after a game that
 * the entities were copied in. This is told what happens to the scene that the editor shows, and says how far the
 * identifiers of a document can be followed.
 *
 * Only the document that was copied last is known, and only as it was written: a document that is not the same, value
 * for value, is taken to be from somewhere else, and none of its identifiers is followed.
 */
class FCopiedEntities
{
public:
	/**
	 * Remembers a document as the one that was copied last, in the place of the one before: one that was written
	 * from the scene being edited.
	 *
	 * @param Document The document, as FSceneSerializer::SaveEntitiesToJson returned it.
	 * @param NextId The identifier that the scene it was written from gives out next: every identifier in the document
	 * is below it.
	 */
	EDITOR_API void NoteCopied(const FJsonValue& Document, int64 NextId);

	/**
	 * Remembers a document as NoteCopied does, as one that was written from the copy of the scene that a game plays
	 * in: what only that copy has is gone when the game stops (NoteGameStopped).
	 */
	EDITOR_API void NoteCopiedInGame(const FJsonValue& Document, int64 NextId);

	/**
	 * Says that an undo or a redo has put the scene being edited into another state of the history. What the scene
	 * makes from now on has the identifiers that the state has not given out, so those are followed no longer; a redo
	 * that brings back what had them says so by its own call.
	 *
	 * @param NextId The identifier that the scene gives out next in that state.
	 */
	EDITOR_API void NoteStateRestored(int64 NextId);

	/**
	 * Says that a step of the history was recorded. The steps that could have been redone are then forgotten, and with
	 * them what an undo took away: nothing brings that back, and its identifiers are followed no more.
	 */
	EDITOR_API void NoteStepRecorded();

	/**
	 * Says that a game has stopped, and that the scene being edited is shown again. Of a document that was copied
	 * during the game, the identifiers that only the game's copy of the scene had are followed no more.
	 *
	 * @param NextId The identifier that the scene being edited gives out next.
	 */
	EDITOR_API void NoteGameStopped(int64 NextId);

	/** Forgets the document: what is said when its scene is gone, whose identifiers mean nothing in another. */
	EDITOR_API void Forget();

	/**
	 * Returns how far the identifiers of a document can be followed in the scene that the editor shows: those below
	 * what is returned name there what they named when the document was written, if they name anything. It is what
	 * FSceneSerializer::LoadEntitiesFromJson takes as its SharedIdLimit.
	 *
	 * @return 0, which lets none be followed, for a document that is not the one copied last.
	 */
	EDITOR_API int64 FindSharedIdLimit(const FJsonValue& Document) const;

private:
	/** The document that was copied last, as compact JSON, which is what documents are compared as; empty for none. */
	std::string Text;

	/** The identifiers of the document below this one are followed, unless RestoredNextId is lower still. */
	int64 IdLimit = 0;

	/**
	 * The next identifier of the state that the history was put into last since the document was copied, while no step
	 * has been recorded since: what the scene makes in that state has the identifiers from there on, and a redo can
	 * still bring back what had them before.
	 */
	std::optional<int64> RestoredNextId;

	/** True while the document is one that was copied in a game that has not stopped. */
	bool bWasCopiedInGame = false;
};
