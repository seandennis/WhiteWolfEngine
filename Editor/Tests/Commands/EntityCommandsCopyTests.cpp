#include "Commands/CommandResult.h"
#include "Editor.h"
#include "History/UndoHistory.h"
#include "Json/JsonFormat.h"
#include "Json/JsonValue.h"
#include "Json/JsonWriter.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "TestEditorObjects.h"

#include <doctest/doctest.h>

#include <cstddef>
#include <format>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
	/**
	 * An editor whose scene has a lamp, a mount, and an arm below the mount whose component looks at the lamp. The
	 * arm, copied by itself, names two things that are not copied with it: its parent, and what it looks at. The lamp
	 * and the mount were each made by a command, a step of the history each. The arm and its component were made
	 * without one, and are one step, which also holds where the mount was put.
	 */
	struct FCopyTest
	{
		FCopyTest()
		{
			Lamp = Create("Lamp", std::nullopt);
			Mount = Create("Mount", std::nullopt);
			// The mount is away from the origin, so that where the arm is in the world is not where it is below it.
			Editor.GetScene().FindEntityById(Mount)->SetWorldLocation(FVector(10.0, 0.0, 0.0));
			WEntity* const ArmEntity = Editor.GetScene().CreateEntity("Arm", Editor.GetScene().FindEntityById(Mount));
			REQUIRE(ArmEntity != nullptr);
			Arm = ArmEntity->GetId();
			FTransform Place;
			Place.Location = FVector(1.0, 2.0, 3.0);
			ArmEntity->SetRelativeTransform(Place);
			WEditorTestComponent* const Component = ArmEntity->AddComponent<WEditorTestComponent>();
			REQUIRE(Component != nullptr);
			Component->Health = 55;
			Component->TargetEntity = Editor.GetScene().FindEntityById(Lamp);
			RecordStep();
		}

		/** Gives Entity.Create, a step of the history, and returns the identifier of what it made. */
		int64 Create(std::string_view Name, std::optional<int64> Parent)
		{
			FJsonValue Arguments = FJsonValue::MakeObject();
			Arguments.SetMember("Name", Name);
			if (Parent.has_value())
			{
				Arguments.SetMember("Parent", *Parent);
			}
			const FCommandResult Result = Editor.ExecuteCommand("Entity.Create", Arguments);
			REQUIRE(Result.HasSucceeded());
			return Result.GetValue().FindMember("Id")->GetInteger();
		}

		/** Makes what the test did to the scene without a command a step of the history. */
		void RecordStep()
		{
			Editor.BeginStep("Set up");
			Editor.EndStep();
		}

		/** Gives Entity.Copy for entities, and returns the document, which the test expects to get. */
		FJsonValue Copy(const std::vector<int64>& EntityIds)
		{
			const FCommandResult Result = Editor.ExecuteCommand("Entity.Copy", MakeCopyArguments(EntityIds));
			REQUIRE(Result.HasSucceeded());
			return Result.GetValue();
		}

		static FJsonValue MakeCopyArguments(const std::vector<int64>& EntityIds)
		{
			FJsonValue Entities = FJsonValue::MakeArray();
			for (const int64 EntityId : EntityIds)
			{
				Entities.AddElement(EntityId);
			}
			FJsonValue Arguments = FJsonValue::MakeObject();
			Arguments.SetMember("Entities", std::move(Entities));
			return Arguments;
		}

		/** Gives Entity.Paste for a document. */
		FCommandResult Paste(const FJsonValue& Document)
		{
			FJsonValue Arguments = FJsonValue::MakeObject();
			Arguments.SetMember("Document", Document);
			return Editor.ExecuteCommand("Entity.Paste", Arguments);
		}

		/** Gives Entity.Paste for a document that holds one entity on top, and returns its copy. */
		WEntity* PasteOne(const FJsonValue& Document)
		{
			const FCommandResult Result = Paste(Document);
			REQUIRE(Result.HasSucceeded());
			const FJsonValue* const Copies = Result.GetValue().FindMember("Entities");
			REQUIRE(Copies != nullptr);
			REQUIRE(Copies->IsArray());
			REQUIRE(Copies->GetElements().size() == 1);
			WEntity* const Copy = Editor.GetScene().FindEntityById(Copies->GetElements()[0].GetInteger());
			REQUIRE(Copy != nullptr);
			return Copy;
		}

		/** Returns the entity that the component of a copy of the arm looks at. */
		static const WEntity* FindTarget(const WEntity& ArmCopy)
		{
			const WEditorTestComponent* const Component = ArmCopy.FindComponent<WEditorTestComponent>();
			REQUIRE(Component != nullptr);
			return Component->TargetEntity.Get();
		}

		/** Returns the sentences that a paste that succeeded returned as its warnings. */
		static std::vector<std::string> ReadWarnings(const FCommandResult& Result)
		{
			REQUIRE(Result.HasSucceeded());
			const FJsonValue* const Warnings = Result.GetValue().FindMember("Warnings");
			REQUIRE(Warnings != nullptr);
			REQUIRE(Warnings->IsArray());
			std::vector<std::string> Sentences;
			for (const FJsonValue& Warning : Warnings->GetElements())
			{
				REQUIRE(Warning.IsString());
				Sentences.push_back(Warning.GetString());
			}
			return Sentences;
		}

		/** Returns how many warnings a paste that succeeded returned. */
		static std::size_t CountWarnings(const FCommandResult& Result)
		{
			return ReadWarnings(Result).size();
		}

		const FScopedEditorTest EditorTest;
		FEditor Editor;
		int64 Lamp = 0;
		int64 Mount = 0;
		int64 Arm = 0;
	};
}

TEST_SUITE("Entity commands for copying")
{
	TEST_CASE("Entity.Copy returns the entities as a document, and changes neither the scene nor its history")
	{
		FCopyTest Test;
		const std::vector<std::string> StepsBefore = Test.Editor.GetHistory().GetUndoStepNames();
		const std::string StateBefore = Test.Editor.GetHistory().GetCurrentState();

		const FCommandResult Result =
			Test.Editor.ExecuteCommand("Entity.Copy", FCopyTest::MakeCopyArguments({Test.Mount}));

		REQUIRE(Result.HasSucceeded());
		CHECK(FSceneSerializer::IsEntitiesDocument(Result.GetValue()));
		// The mount and the arm below it, as the scene writes them.
		CHECK(WriteTestJson(Result.GetValue()) ==
			WriteTestJson(FSceneSerializer::SaveEntitiesToJson(Test.Editor.GetScene(), {Test.Mount})));
		REQUIRE(Result.GetValue().FindMember("Entities") != nullptr);
		CHECK(Result.GetValue().FindMember("Entities")->GetElements().size() == 2);

		CHECK(Test.Editor.GetScene().GetAllEntities().size() == 3);
		CHECK(Test.Editor.GetHistory().GetUndoStepNames() == StepsBefore);
		CHECK(Test.Editor.GetHistory().GetCurrentState() == StateBefore);
		CHECK_FALSE(Test.Editor.GetHistory().CanRedo());
	}

	TEST_CASE("Entity.Copy writes an entity that is below another of the given ones once")
	{
		FCopyTest Test;

		const FJsonValue Document = Test.Copy({Test.Arm, Test.Mount, Test.Arm});

		CHECK(WriteTestJson(Document) ==
			WriteTestJson(FSceneSerializer::SaveEntitiesToJson(Test.Editor.GetScene(), {Test.Mount})));
	}

	TEST_CASE("Entity.Copy of no entities gives a document without entities, which pastes nothing")
	{
		FCopyTest Test;

		const FJsonValue Document = Test.Copy({});

		CHECK(FSceneSerializer::IsEntitiesDocument(Document));
		REQUIRE(Document.FindMember("Entities") != nullptr);
		CHECK(Document.FindMember("Entities")->GetElements().empty());

		const FCommandResult Pasted = Test.Paste(Document);
		REQUIRE(Pasted.HasSucceeded());
		CHECK(WriteTestJson(Pasted.GetValue()) == R"({"Entities":[],"Warnings":[]})");
		CHECK(Test.Editor.GetScene().GetAllEntities().size() == 3);
	}

	TEST_CASE("Entity.Copy refuses what does not name entities of the scene, and the editor keeps what it remembered")
	{
		FCopyTest Test;
		const FJsonValue Remembered = Test.Copy({Test.Arm});
		const int64 Component =
			Test.Editor.GetScene().FindEntityById(Test.Arm)->FindComponent<WEditorTestComponent>()->GetId();
		std::string Arguments;
		std::string ExpectedError;

		SUBCASE("Something that is not an array")
		{
			Arguments = std::format(R"({{"Entities": {}}})", Test.Arm);
			ExpectedError = "Entities must be an array of entity identifiers, but is a number.";
		}
		SUBCASE("An array that holds a name")
		{
			Arguments = R"({"Entities": ["Arm"]})";
			ExpectedError = "Entities must hold entity identifiers, which are integers, but holds a string.";
		}
		SUBCASE("An entity that exists and one that does not")
		{
			Arguments = std::format(R"({{"Entities": [{}, 99]}})", Test.Lamp);
			ExpectedError = "There is no entity with the identifier 99.";
		}
		SUBCASE("The identifier of a component")
		{
			Arguments = std::format(R"({{"Entities": [{}]}})", Component);
			ExpectedError = std::format("There is no entity with the identifier {}.", Component);
		}

		const FCommandResult Result = Test.Editor.ExecuteCommand("Entity.Copy", ParseTestJson(Arguments));

		CHECK_FALSE(Result.HasSucceeded());
		CHECK(Result.GetError() == ExpectedError);

		// What was copied before is still what the editor knows: its copy finds the mount.
		const WEntity* const Copy = Test.PasteOne(Remembered);
		REQUIRE(Copy->GetParent() != nullptr);
		CHECK(Copy->GetParent()->GetId() == Test.Mount);
	}

	TEST_CASE("Entity.Paste makes copies of the entities of a document, and returns the ones that are on top")
	{
		FCopyTest Test;
		const WScene& Scene = Test.Editor.GetScene();
		const FJsonValue Document = Test.Copy({Test.Mount, Test.Lamp});

		const FCommandResult Result = Test.Paste(Document);

		REQUIRE(Result.HasSucceeded());
		CHECK(FCopyTest::CountWarnings(Result) == 0);
		REQUIRE(Scene.GetAllEntities().size() == 6);
		// In the order of the scene, whatever the order they were asked for in: the lamp's copy and the mount's.
		REQUIRE(Scene.GetRootEntities().size() == 4);
		const WEntity* const LampCopy = Scene.GetRootEntities()[2];
		const WEntity* const MountCopy = Scene.GetRootEntities()[3];
		CHECK(WriteTestJson(*Result.GetValue().FindMember("Entities")) ==
			std::format("[{},{}]", LampCopy->GetId(), MountCopy->GetId()));

		CHECK(LampCopy->GetName() == "Lamp");
		CHECK(MountCopy->GetName() == "Mount");
		CHECK(MountCopy->GetWorldLocation() == FVector(10.0, 0.0, 0.0));
		REQUIRE(MountCopy->GetChildren().size() == 1);
		const WEntity* const ArmCopy = MountCopy->GetChildren()[0];
		CHECK(ArmCopy->GetName() == "Arm");
		CHECK(ArmCopy->GetId() != Test.Arm);
		CHECK(ArmCopy->GetRelativeTransform().Location == FVector(1.0, 2.0, 3.0));
		const WEditorTestComponent* const Component = ArmCopy->FindComponent<WEditorTestComponent>();
		REQUIRE(Component != nullptr);
		CHECK(Component->Health == 55);
		// The lamp was copied with the arm: the arm's copy looks at the lamp's.
		CHECK(Component->TargetEntity == LampCopy);

		// The originals are as they were.
		CHECK(FCopyTest::FindTarget(*Scene.FindEntityById(Test.Arm)) == Scene.FindEntityById(Test.Lamp));
		CHECK(Scene.FindEntityById(Test.Mount)->GetChildren().size() == 1);
	}

	TEST_CASE("Entity.Paste is one step of the history, which an undo takes back whole")
	{
		FCopyTest Test;
		const FJsonValue Document = Test.Copy({Test.Mount});

		REQUIRE(Test.Paste(Document).HasSucceeded());
		CHECK(Test.Editor.GetScene().GetAllEntities().size() == 5);
		CHECK(Test.Editor.GetHistory().GetUndoStepNames().front() == "Entity.Paste");

		REQUIRE(Test.Editor.Undo() == std::optional<std::string>("Entity.Paste"));
		CHECK(Test.Editor.GetScene().GetAllEntities().size() == 3);

		REQUIRE(Test.Editor.Redo() == std::optional<std::string>("Entity.Paste"));
		CHECK(Test.Editor.GetScene().GetAllEntities().size() == 5);
	}

	TEST_CASE("Pasted where it was copied, an entity is below its original's parent and refers to what that did")
	{
		FCopyTest Test;
		const WScene& Scene = Test.Editor.GetScene();
		const FJsonValue Document = Test.Copy({Test.Arm});

		const FCommandResult Result = Test.Paste(Document);

		CHECK(FCopyTest::CountWarnings(Result) == 0);
		const WEntity* const Mount = Scene.FindEntityById(Test.Mount);
		REQUIRE(Mount->GetChildren().size() == 2);
		// The last child of the same parent, as a duplicate is.
		const WEntity* const Copy = Mount->GetChildren()[1];
		CHECK(WriteTestJson(*Result.GetValue().FindMember("Entities")) == std::format("[{}]", Copy->GetId()));
		CHECK(Copy->GetRelativeTransform().Location == FVector(1.0, 2.0, 3.0));
		CHECK(Copy->GetWorldLocation() == FVector(11.0, 2.0, 3.0));
		CHECK(FCopyTest::FindTarget(*Copy) == Scene.FindEntityById(Test.Lamp));

		// Again and again: the document is the same, and so is what it finds.
		const WEntity* const Second = Test.PasteOne(Document);
		CHECK(Second->GetParent() == Mount);
		CHECK(FCopyTest::FindTarget(*Second) == Scene.FindEntityById(Test.Lamp));
	}

	TEST_CASE("A document is known again after it was written as text and read from it")
	{
		FCopyTest Test;
		// As it comes back from the clipboard, or from an agent.
		const std::string Text = FJsonWriter::Write(Test.Copy({Test.Arm}), EJsonFormat::Pretty);

		const WEntity* const Copy = Test.PasteOne(ParseTestJson(Text));

		REQUIRE(Copy->GetParent() != nullptr);
		CHECK(Copy->GetParent()->GetId() == Test.Mount);
		CHECK(FCopyTest::FindTarget(*Copy) == Test.Editor.GetScene().FindEntityById(Test.Lamp));
	}

	TEST_CASE("What an original referred to and is gone since is not found, and the copy is put where it was")
	{
		FCopyTest Test;
		const WScene& Scene = Test.Editor.GetScene();
		const FJsonValue Document = Test.Copy({Test.Arm});
		REQUIRE(
			Test.Editor.ExecuteCommand("Entity.Delete", ParseTestJson(std::format(R"({{"Entity": {}}})", Test.Mount)))
				.HasSucceeded());
		REQUIRE(
			Test.Editor.ExecuteCommand("Entity.Delete", ParseTestJson(std::format(R"({{"Entity": {}}})", Test.Lamp)))
				.HasSucceeded());

		const FCommandResult Result = Test.Paste(Document);

		REQUIRE(Scene.GetRootEntities().size() == 1);
		const WEntity* const Copy = Scene.GetRootEntities()[0];
		CHECK(Copy->GetName() == "Arm");
		CHECK(Copy->GetWorldLocation() == FVector(11.0, 2.0, 3.0));
		CHECK(FCopyTest::FindTarget(*Copy) == nullptr);

		// The lamp, which the component names, is warned of, in the sentence that names the copy. The parent is not:
		// an entity is pasted without it.
		const WEditorTestComponent* const Component = Copy->FindComponent<WEditorTestComponent>();
		REQUIRE(Component != nullptr);
		const std::vector<std::string> Warnings = FCopyTest::ReadWarnings(Result);
		REQUIRE(Warnings.size() == 1);
		CHECK(Warnings[0] ==
			std::format("component {} (WEditorTestComponent) of entity {}: property \"TargetEntity\": there is no "
						"entity or component with the identifier {}",
				Component->GetId(),
				Copy->GetId(),
				Test.Lamp));
	}

	TEST_CASE("A document that is not the one copied last is taken to be from another scene")
	{
		FCopyTest Test;
		const WScene& Scene = Test.Editor.GetScene();
		FJsonValue Document = Test.Copy({Test.Arm});

		SUBCASE("Another was copied since")
		{
			Test.Copy({Test.Lamp});
		}
		SUBCASE("It was changed since it was copied")
		{
			Document.SetMember("Note", "written by hand");
		}

		const FCommandResult Result = Test.Paste(Document);

		REQUIRE(Result.HasSucceeded());
		// Not below the mount, though the scene has it under the identifier that the document names: at the root,
		// where the arm is in the world, and looking at nothing.
		CHECK(Scene.FindEntityById(Test.Mount)->GetChildren().size() == 1);
		REQUIRE(Scene.GetRootEntities().size() == 3);
		const WEntity* const Copy = Scene.GetRootEntities()[2];
		CHECK(Copy->GetName() == "Arm");
		CHECK(Copy->GetWorldLocation() == FVector(11.0, 2.0, 3.0));
		CHECK(FCopyTest::FindTarget(*Copy) == nullptr);
		CHECK(FCopyTest::CountWarnings(Result) >= 1);
	}

	TEST_CASE("After an undo, what the scene makes next is not taken for what was copied")
	{
		FCopyTest Test;
		// A hook below the arm, and a copy of it, which names the arm as its parent.
		const int64 Hook = Test.Create("Hook", Test.Arm);
		const FJsonValue Document = Test.Copy({Hook});
		// Back to before the arm was made.
		REQUIRE(Test.Editor.Undo().has_value());
		REQUIRE(Test.Editor.Undo().has_value());
		REQUIRE(Test.Editor.GetScene().FindEntityById(Test.Arm) == nullptr);

		SUBCASE("Made by a command, which is a step")
		{
			REQUIRE(Test.Create("Other", std::nullopt) == Test.Arm);
		}
		SUBCASE("Made without a command, which no step has recorded yet")
		{
			const WEntity* const Other = Test.Editor.GetScene().CreateEntity("Other");
			REQUIRE(Other != nullptr);
			REQUIRE(Other->GetId() == Test.Arm);
		}

		// The identifier that the arm had is another entity's now. The hook's copy is not put below that.
		const WEntity* const Copy = Test.PasteOne(Document);

		CHECK(Copy->GetName() == "Hook");
		CHECK(Copy->GetParent() == nullptr);
		CHECK(Test.Editor.GetScene().FindEntityById(Test.Arm)->GetChildren().empty());
	}

	TEST_CASE("What an undo took away for good stays unknown, whatever the history does after it")
	{
		FCopyTest Test;
		const int64 Hook = Test.Create("Hook", Test.Arm);
		const FJsonValue Document = Test.Copy({Hook});
		REQUIRE(Test.Editor.Undo().has_value());
		REQUIRE(Test.Editor.Undo().has_value());
		// Two steps after the undo, the first of which gives the arm's identifier to another entity.
		REQUIRE(Test.Create("Other", std::nullopt) == Test.Arm);
		Test.Create("Further", std::nullopt);
		// An undo and a redo among the new steps: both go to states that have made the entity with that identifier.
		REQUIRE(Test.Editor.Undo().has_value());

		SUBCASE("After the undo")
		{
		}
		SUBCASE("After the redo")
		{
			REQUIRE(Test.Editor.Redo().has_value());
		}
		// A step that is recorded in such a state gives nothing back either: what the state has under the identifier
		// was made after the undo that took the arm away.
		SUBCASE("After the undo, and a step that follows it")
		{
			Test.Create("Again", std::nullopt);
		}
		SUBCASE("After the redo, and a step that follows it")
		{
			REQUIRE(Test.Editor.Redo().has_value());
			Test.Create("Again", std::nullopt);
		}

		const WEntity* const Copy = Test.PasteOne(Document);

		CHECK(Copy->GetParent() == nullptr);
		CHECK(Test.Editor.GetScene().FindEntityById(Test.Arm)->GetChildren().empty());
	}

	TEST_CASE("A redo brings back what an undo took away, and a paste finds it again")
	{
		FCopyTest Test;
		const int64 Hook = Test.Create("Hook", Test.Arm);
		const FJsonValue Document = Test.Copy({Hook});
		REQUIRE(Test.Editor.Undo().has_value());
		REQUIRE(Test.Editor.Undo().has_value());
		REQUIRE(Test.Editor.GetScene().FindEntityById(Test.Arm) == nullptr);

		SUBCASE("Between the undo and the redo, the parent is not there, and the copy is put at the root")
		{
			const WEntity* const Copy = Test.PasteOne(Document);
			CHECK(Copy->GetParent() == nullptr);
		}
		SUBCASE("After the redo of the step that made the parent")
		{
			REQUIRE(Test.Editor.Redo().has_value());
			const WEntity* const Copy = Test.PasteOne(Document);
			REQUIRE(Copy->GetParent() != nullptr);
			CHECK(Copy->GetParent()->GetId() == Test.Arm);
			CHECK(Copy->GetParent()->GetName() == "Arm");
		}
		SUBCASE("After the redo of every step")
		{
			REQUIRE(Test.Editor.Redo().has_value());
			REQUIRE(Test.Editor.Redo().has_value());
			const WEntity* const Copy = Test.PasteOne(Document);
			REQUIRE(Copy->GetParent() != nullptr);
			CHECK(Copy->GetParent()->GetId() == Test.Arm);
			// Beside the hook, which is back too.
			CHECK(Copy->GetParent()->GetChildren().size() == 2);
		}
		SUBCASE("After a game that was played in between, which takes nothing from what was copied before it")
		{
			Test.Editor.StartPlay();
			Test.Editor.StopPlay();
			REQUIRE(Test.Editor.Redo().has_value());
			const WEntity* const Copy = Test.PasteOne(Document);
			REQUIRE(Copy->GetParent() != nullptr);
			CHECK(Copy->GetParent()->GetId() == Test.Arm);
		}
	}

	TEST_CASE("What the scene made last before entities were copied is found by them, like everything before it")
	{
		FCopyTest Test;
		// A rack, the newest thing that the scene has, with the arm below it.
		const int64 Rack = Test.Create("Rack", std::nullopt);
		REQUIRE(Test.Editor
					.ExecuteCommand("Entity.SetParent",
						ParseTestJson(std::format(R"({{"Entity": {}, "Parent": {}}})", Test.Arm, Rack)))
					.HasSucceeded());
		FJsonValue Document;

		SUBCASE("Pasted in the state that they were copied in")
		{
			Document = Test.Copy({Test.Arm});
		}
		SUBCASE("Pasted after an undo that goes back to that state")
		{
			Document = Test.Copy({Test.Arm});
			Test.Create("Later", std::nullopt);
			REQUIRE(Test.Editor.Undo().has_value());
		}
		SUBCASE("Copied in a game, and pasted after it")
		{
			Test.Editor.StartPlay();
			Document = Test.Copy({Test.Arm});
			Test.Editor.StopPlay();
		}

		const WEntity* const Copy = Test.PasteOne(Document);

		REQUIRE(Copy->GetParent() != nullptr);
		CHECK(Copy->GetParent()->GetId() == Rack);
	}

	TEST_CASE("Entities that are copied before a game are pasted in it and after it where their originals are")
	{
		FCopyTest Test;
		const FJsonValue Document = Test.Copy({Test.Arm});

		Test.Editor.StartPlay();
		const WEntity* const InGame = Test.PasteOne(Document);
		// Below the mount of the game's copy of the scene, and looking at its lamp.
		REQUIRE(InGame->GetParent() != nullptr);
		CHECK(InGame->GetParent() == Test.Editor.GetScene().FindEntityById(Test.Mount));
		CHECK(FCopyTest::FindTarget(*InGame) == Test.Editor.GetScene().FindEntityById(Test.Lamp));
		Test.Editor.StopPlay();

		// The game's copy is gone with what was pasted into it, and the document finds the scene being edited.
		CHECK(Test.Editor.GetScene().GetAllEntities().size() == 3);
		const WEntity* const Afterwards = Test.PasteOne(Document);
		CHECK(Afterwards->GetParent() == Test.Editor.GetScene().FindEntityById(Test.Mount));
		CHECK(FCopyTest::FindTarget(*Afterwards) == Test.Editor.GetScene().FindEntityById(Test.Lamp));
	}

	TEST_CASE("Entities that are copied in a game are pasted after it without what only the game had")
	{
		FCopyTest Test;
		Test.Editor.StartPlay();
		// The game makes a crane, and a hook below it that looks at the lamp, which the scene being edited has too.
		const int64 Crane = Test.Create("Crane", std::nullopt);
		const int64 Hook = Test.Create("Hook", Crane);
		WEditorTestComponent* const Component =
			Test.Editor.GetScene().FindEntityById(Hook)->AddComponent<WEditorTestComponent>();
		REQUIRE(Component != nullptr);
		Component->TargetEntity = Test.Editor.GetScene().FindEntityById(Test.Lamp);
		const FJsonValue Document = Test.Copy({Hook});

		// In the game, the copy is below the crane.
		const WEntity* const InGame = Test.PasteOne(Document);
		REQUIRE(InGame->GetParent() != nullptr);
		CHECK(InGame->GetParent()->GetId() == Crane);
		CHECK(FCopyTest::FindTarget(*InGame) == Test.Editor.GetScene().FindEntityById(Test.Lamp));

		Test.Editor.StopPlay();
		// The scene being edited gives the crane's identifier to the next entity that it makes.
		REQUIRE(Test.Create("Other", std::nullopt) == Crane);

		const WEntity* const Afterwards = Test.PasteOne(Document);

		// Not below that entity. The lamp, which the scene being edited has as the game had it, is found.
		CHECK(Afterwards->GetName() == "Hook");
		CHECK(Afterwards->GetParent() == nullptr);
		CHECK(Test.Editor.GetScene().FindEntityById(Crane)->GetChildren().empty());
		CHECK(FCopyTest::FindTarget(*Afterwards) == Test.Editor.GetScene().FindEntityById(Test.Lamp));
	}

	TEST_CASE("Entities that are copied in a game that follows an undo find what the game made")
	{
		FCopyTest Test;
		// Back to before the arm was made, and a game in that state, which makes a crane with a hook below it.
		REQUIRE(Test.Editor.Undo().has_value());
		REQUIRE(Test.Editor.GetScene().FindEntityById(Test.Arm) == nullptr);
		Test.Editor.StartPlay();
		const int64 Crane = Test.Create("Crane", std::nullopt);
		const int64 Hook = Test.Create("Hook", Crane);
		const FJsonValue Document = Test.Copy({Hook});

		// The document is of the game's copy of the scene, whatever state the undo left the scene being edited in.
		const WEntity* const Copy = Test.PasteOne(Document);

		REQUIRE(Copy->GetParent() != nullptr);
		CHECK(Copy->GetParent()->GetId() == Crane);
		Test.Editor.StopPlay();
	}

	TEST_CASE("Another scene knows nothing of what was copied in the one before")
	{
		FCopyTest Test;
		const FJsonValue Document = Test.Copy({Test.Arm});
		REQUIRE(Test.Editor.ExecuteCommand("Scene.New", FJsonValue()).HasSucceeded());
		// The new scene gives out the same identifiers as the one before, to other entities.
		REQUIRE(Test.Create("First", std::nullopt) == Test.Lamp);
		REQUIRE(Test.Create("Second", std::nullopt) == Test.Mount);
		REQUIRE(Test.Create("Third", std::nullopt) == Test.Arm);

		const FCommandResult Result = Test.Paste(Document);

		REQUIRE(Result.HasSucceeded());
		const WScene& Scene = Test.Editor.GetScene();
		REQUIRE(Scene.GetRootEntities().size() == 4);
		const WEntity* const Copy = Scene.GetRootEntities()[3];
		CHECK(Copy->GetName() == "Arm");
		CHECK(Copy->GetWorldLocation() == FVector(11.0, 2.0, 3.0));
		CHECK(FCopyTest::FindTarget(*Copy) == nullptr);
		CHECK(Scene.FindEntityById(Test.Mount)->GetChildren().empty());

		// The command returns the sentence as the document's reader wrote it: it names the copy, and says that the
		// lamp's identifier is none that this scene shares with the document.
		const WEditorTestComponent* const Component = Copy->FindComponent<WEditorTestComponent>();
		REQUIRE(Component != nullptr);
		const std::vector<std::string> Warnings = FCopyTest::ReadWarnings(Result);
		REQUIRE(Warnings.size() == 1);
		CHECK(Warnings[0] ==
			std::format("component {} (WEditorTestComponent) of entity {}: property \"TargetEntity\": {} is the "
						"identifier of nothing in the document, and is not one that the document shares with the scene",
				Component->GetId(),
				Copy->GetId(),
				Test.Lamp));
	}

	TEST_CASE("Entity.Paste refuses what cannot be read as a document of entities, and creates nothing")
	{
		FCopyTest Test;
		const std::string StateBefore = FSceneSerializer::SaveToText(Test.Editor.GetScene());
		std::string Document;
		std::string ExpectedError;

		SUBCASE("Something that is no object")
		{
			Document = "5";
			ExpectedError = "The entities were not pasted: a document of entities must be a JSON object, not a number.";
		}
		SUBCASE("A scene")
		{
			Document = FSceneSerializer::SaveToText(Test.Editor.GetScene());
			ExpectedError = "The entities were not pasted: this is not a document of entities: \"Format\" must be "
							"\"WhiteWolfEntities\".";
		}
		SUBCASE("A document of a newer format")
		{
			Document = R"({"Format": "WhiteWolfEntities", "Version": 2, "Entities": []})";
			ExpectedError = "The entities were not pasted: the entities were written in format version 2, but this "
							"build reads only up to version 1.";
		}
		SUBCASE("A document whose second entity cannot be read")
		{
			Document = R"({"Format": "WhiteWolfEntities", "Version": 1, "Entities": [{"Id": 1}, {"Id": "two"}]})";
			ExpectedError =
				"The entities were not pasted: element 1 of \"Entities\" needs an \"Id\" that is a positive "
				"whole number.";
		}

		const FCommandResult Result = Test.Paste(ParseTestJson(Document));

		CHECK_FALSE(Result.HasSucceeded());
		CHECK(Result.GetError() == ExpectedError);
		CHECK(FSceneSerializer::SaveToText(Test.Editor.GetScene()) == StateBefore);
	}

	TEST_CASE("Entity.Paste needs a document")
	{
		FCopyTest Test;

		const FCommandResult Result = Test.Editor.ExecuteCommand("Entity.Paste", FJsonValue());

		CHECK_FALSE(Result.HasSucceeded());
		CHECK(Result.GetError() == "The command \"Entity.Paste\" needs the argument \"Document\".");
		CHECK(Test.Editor.GetScene().GetAllEntities().size() == 3);
	}
}
