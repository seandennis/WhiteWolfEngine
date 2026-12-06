#include "History/CopiedEntities.h"

#include "Json/JsonValue.h"
#include "TestEditorObjects.h"

#include <doctest/doctest.h>

#include <utility>

namespace
{
	/** Returns a document that holds one entity with the given identifier: what is remembered is not looked into. */
	FJsonValue MakeDocument(int64 EntityId)
	{
		FJsonValue Entity = FJsonValue::MakeObject();
		Entity.SetMember("Id", EntityId);
		FJsonValue Entities = FJsonValue::MakeArray();
		Entities.AddElement(std::move(Entity));

		FJsonValue Document = FJsonValue::MakeObject();
		Document.SetMember("Format", "WhiteWolfEntities");
		Document.SetMember("Entities", std::move(Entities));
		return Document;
	}
}

TEST_SUITE("FCopiedEntities")
{
	TEST_CASE("While no document is remembered, no identifier of any document is followed")
	{
		const FCopiedEntities Copied;

		CHECK(Copied.FindSharedIdLimit(MakeDocument(3)) == 0);
		CHECK(Copied.FindSharedIdLimit(FJsonValue()) == 0);
		CHECK(Copied.FindSharedIdLimit(FJsonValue("")) == 0);
	}

	TEST_CASE("The identifiers of the document that was copied last are followed, up to the one the scene gives next")
	{
		FCopiedEntities Copied;
		Copied.NoteCopied(MakeDocument(3), 10);

		CHECK(Copied.FindSharedIdLimit(MakeDocument(3)) == 10);
		// Asking changes nothing.
		CHECK(Copied.FindSharedIdLimit(MakeDocument(3)) == 10);
	}

	TEST_CASE("A document is known by its values, however it was written down in between")
	{
		FCopiedEntities Copied;
		Copied.NoteCopied(MakeDocument(3), 10);

		// As a clipboard or an agent hands it back: text, with whatever space between its values.
		const FJsonValue Formatted = ParseTestJson(R"({
			"Format": "WhiteWolfEntities",
			"Entities": [ { "Id": 3 } ]
		})");
		CHECK(Copied.FindSharedIdLimit(Formatted) == 10);
		CHECK(Copied.FindSharedIdLimit(ParseTestJson(WriteTestJson(MakeDocument(3)))) == 10);
	}

	TEST_CASE("A document that differs from the one copied last in anything is from somewhere else")
	{
		FCopiedEntities Copied;
		Copied.NoteCopied(MakeDocument(3), 10);

		// Another value.
		CHECK(Copied.FindSharedIdLimit(MakeDocument(4)) == 0);
		// A member more.
		FJsonValue Longer = MakeDocument(3);
		Longer.SetMember("Version", 1);
		CHECK(Copied.FindSharedIdLimit(Longer) == 0);
		// The same members in another order.
		CHECK(Copied.FindSharedIdLimit(ParseTestJson(R"({"Entities": [{"Id": 3}], "Format": "WhiteWolfEntities"})")) ==
			0);
		// A number where a whole number was, as a program that reads and writes JSON by its own rules may leave one.
		CHECK(Copied.FindSharedIdLimit(
				  ParseTestJson(R"({"Format": "WhiteWolfEntities", "Entities": [{"Id": 3.0}]})")) == 0);
		CHECK(Copied.FindSharedIdLimit(FJsonValue()) == 0);
	}

	TEST_CASE("A document that is copied takes the place of the one before")
	{
		FCopiedEntities Copied;
		Copied.NoteCopied(MakeDocument(3), 10);
		Copied.NoteCopied(MakeDocument(4), 12);

		CHECK(Copied.FindSharedIdLimit(MakeDocument(3)) == 0);
		CHECK(Copied.FindSharedIdLimit(MakeDocument(4)) == 12);
	}

	TEST_CASE("An undo takes away what the state it goes to has not made, and a redo brings it back")
	{
		FCopiedEntities Copied;
		const FJsonValue Document = MakeDocument(3);
		Copied.NoteCopied(Document, 10);

		Copied.NoteStateRestored(5);
		CHECK(Copied.FindSharedIdLimit(Document) == 5);

		// Further back, and forward again: each state says for itself what it has.
		Copied.NoteStateRestored(2);
		CHECK(Copied.FindSharedIdLimit(Document) == 2);
		Copied.NoteStateRestored(7);
		CHECK(Copied.FindSharedIdLimit(Document) == 7);
		Copied.NoteStateRestored(10);
		CHECK(Copied.FindSharedIdLimit(Document) == 10);
	}

	TEST_CASE("A state that has made more than the scene had when the document was copied adds nothing")
	{
		FCopiedEntities Copied;
		const FJsonValue Document = MakeDocument(3);
		Copied.NoteCopied(Document, 10);

		// What was made after the copy is not in it, whatever undo and redo do to that.
		Copied.NoteStateRestored(14);
		CHECK(Copied.FindSharedIdLimit(Document) == 10);

		// Nor does a step that is recorded in that state.
		Copied.NoteStepRecorded();
		CHECK(Copied.FindSharedIdLimit(Document) == 10);
	}

	TEST_CASE("A step that is recorded after an undo ends what a redo could have brought back")
	{
		FCopiedEntities Copied;
		const FJsonValue Document = MakeDocument(3);
		Copied.NoteCopied(Document, 10);
		Copied.NoteStateRestored(5);

		Copied.NoteStepRecorded();
		CHECK(Copied.FindSharedIdLimit(Document) == 5);

		// The history now goes on from there: its states have other things under the identifiers from 5 on.
		Copied.NoteStateRestored(10);
		CHECK(Copied.FindSharedIdLimit(Document) == 5);
		Copied.NoteStateRestored(3);
		CHECK(Copied.FindSharedIdLimit(Document) == 3);
		Copied.NoteStateRestored(8);
		CHECK(Copied.FindSharedIdLimit(Document) == 5);

		// A step that is recorded in such a state gives nothing back: what it has from 5 on was made after the undo.
		Copied.NoteStepRecorded();
		CHECK(Copied.FindSharedIdLimit(Document) == 5);
	}

	TEST_CASE("A step that is recorded without an undo before it takes nothing away")
	{
		FCopiedEntities Copied;
		const FJsonValue Document = MakeDocument(3);
		Copied.NoteCopied(Document, 10);

		Copied.NoteStepRecorded();
		CHECK(Copied.FindSharedIdLimit(Document) == 10);

		// Nor does one after a redo that brought everything back.
		Copied.NoteStateRestored(5);
		Copied.NoteStateRestored(10);
		Copied.NoteStepRecorded();
		CHECK(Copied.FindSharedIdLimit(Document) == 10);
	}

	TEST_CASE("A document that is copied after an undo is of the scene as it is then")
	{
		FCopiedEntities Copied;
		Copied.NoteCopied(MakeDocument(3), 10);
		Copied.NoteStateRestored(5);

		// The scene has made three things since the undo, which no step has recorded yet, and they are copied.
		const FJsonValue Document = MakeDocument(6);
		Copied.NoteCopied(Document, 8);
		CHECK(Copied.FindSharedIdLimit(Document) == 8);

		// The step that records them is none after an undo, for this document.
		Copied.NoteStepRecorded();
		CHECK(Copied.FindSharedIdLimit(Document) == 8);
	}

	TEST_CASE("A document that is copied in a game after an undo is of the game's copy of the scene as it is then")
	{
		FCopiedEntities Copied;
		Copied.NoteCopied(MakeDocument(3), 10);
		// An undo, and a game in the state that it went to, which makes four things of its own and copies one.
		Copied.NoteStateRestored(5);

		const FJsonValue Document = MakeDocument(6);
		Copied.NoteCopiedInGame(Document, 9);
		CHECK(Copied.FindSharedIdLimit(Document) == 9);

		// Only the game's end takes them away.
		Copied.NoteGameStopped(5);
		CHECK(Copied.FindSharedIdLimit(Document) == 5);
	}

	TEST_CASE("A game that stops takes with it what only its copy of the scene had")
	{
		FCopiedEntities Copied;
		const FJsonValue Document = MakeDocument(12);
		// Copied in a game, which had made five things in its copy of a scene that gives out 10 next.
		Copied.NoteCopiedInGame(Document, 15);
		CHECK(Copied.FindSharedIdLimit(Document) == 15);

		Copied.NoteGameStopped(10);
		CHECK(Copied.FindSharedIdLimit(Document) == 10);

		// Nothing of the scene being edited is what the game had made, whatever its history holds.
		Copied.NoteStateRestored(15);
		CHECK(Copied.FindSharedIdLimit(Document) == 10);
	}

	TEST_CASE("A game that stops adds nothing, whatever the scene being edited gives out next")
	{
		FCopiedEntities Copied;
		const FJsonValue Document = MakeDocument(12);
		Copied.NoteCopiedInGame(Document, 15);

		// What the scene being edited has under the identifiers from 15 on is not what the document was written from.
		Copied.NoteGameStopped(18);
		CHECK(Copied.FindSharedIdLimit(Document) == 15);
	}

	TEST_CASE("A game takes nothing from a document that was copied before it")
	{
		FCopiedEntities Copied;
		const FJsonValue Document = MakeDocument(3);
		Copied.NoteCopied(Document, 12);
		// An undo, and then a game in the state that it went to.
		Copied.NoteStateRestored(10);

		Copied.NoteGameStopped(10);
		CHECK(Copied.FindSharedIdLimit(Document) == 10);

		// The redo brings back what the undo took away, as it does without a game.
		Copied.NoteStateRestored(12);
		CHECK(Copied.FindSharedIdLimit(Document) == 12);
	}

	TEST_CASE("Only the game that a document was copied in takes anything from it")
	{
		FCopiedEntities Copied;
		const FJsonValue Document = MakeDocument(3);
		Copied.NoteCopiedInGame(Document, 15);
		Copied.NoteGameStopped(10);

		// An undo, a second game in the state that it went to, and a redo after it.
		Copied.NoteStateRestored(4);
		Copied.NoteGameStopped(4);
		CHECK(Copied.FindSharedIdLimit(Document) == 4);
		Copied.NoteStateRestored(10);
		CHECK(Copied.FindSharedIdLimit(Document) == 10);
	}

	TEST_CASE("A document that is forgotten is followed no more, and another can be remembered after it")
	{
		FCopiedEntities Copied;
		const FJsonValue Document = MakeDocument(3);
		Copied.NoteCopiedInGame(Document, 15);
		Copied.NoteStateRestored(5);

		Copied.Forget();
		CHECK(Copied.FindSharedIdLimit(Document) == 0);

		// Nothing of what was said of the first is left for the second.
		Copied.NoteCopied(Document, 9);
		CHECK(Copied.FindSharedIdLimit(Document) == 9);
		Copied.NoteStepRecorded();
		Copied.NoteGameStopped(2);
		CHECK(Copied.FindSharedIdLimit(Document) == 9);
	}
}
