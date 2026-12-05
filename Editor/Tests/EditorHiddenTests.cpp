#include "Commands/CommandResult.h"
#include "Editor.h"
#include "Json/JsonValue.h"
#include "Object/ObjectGlobals.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "TestEditorObjects.h"
#include "TestSupport/FatalErrorException.h"
#include "TestSupport/ScopedLogCapture.h"

#include <doctest/doctest.h>

#include <format>
#include <ostream>
#include <string>
#include <vector>

namespace
{
	/** Creates an entity with a command, so that it is a step of the history, and returns its identifier. */
	int64 CreateEntity(FEditor& Editor, const char* Name)
	{
		const FCommandResult Result =
			Editor.ExecuteCommand("Entity.Create", ParseTestJson(std::format(R"({{"Name": "{}"}})", Name)));
		REQUIRE(Result.HasSucceeded());
		return Result.GetValue().FindMember("Id")->GetInteger();
	}
}

TEST_SUITE("FEditor hidden entities")
{
	TEST_CASE("A new editor hides nothing")
	{
		const FScopedEditorTest EditorTest;
		const FEditor Editor;

		CHECK(Editor.GetHiddenEntities().empty());
		CHECK_FALSE(Editor.IsHidden(1));
	}

	TEST_CASE("SetHiddenEntities hides the given entities, each once and in the given order, and shows the others")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		const int64 Wall = Editor.GetScene().CreateEntity("Wall")->GetId();
		const int64 Roof = Editor.GetScene().CreateEntity("Roof")->GetId();
		const int64 Floor = Editor.GetScene().CreateEntity("Floor")->GetId();

		Editor.SetHiddenEntities({Roof, Wall, Roof});

		CHECK(Editor.GetHiddenEntities() == std::vector<int64>{Roof, Wall});
		CHECK(Editor.IsHidden(Roof));
		CHECK(Editor.IsHidden(Wall));
		CHECK_FALSE(Editor.IsHidden(Floor));

		Editor.SetHiddenEntities({Floor});
		CHECK(Editor.GetHiddenEntities() == std::vector<int64>{Floor});
		CHECK_FALSE(Editor.IsHidden(Roof));

		Editor.SetHiddenEntities({});
		CHECK(Editor.GetHiddenEntities().empty());
	}

	TEST_CASE("An identifier that no entity has is ignored, also once an entity gets it, and so is one of a component")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		WEntity* const Wall = Editor.GetScene().CreateEntity("Wall");
		const int64 Component = Wall->AddComponent<WEditorTestComponent>()->GetId();
		const int64 NextIdentifier = Editor.GetScene().GetNextId();

		Editor.SetHiddenEntities({NextIdentifier, Component, Wall->GetId()});
		CHECK(Editor.GetHiddenEntities() == std::vector<int64>{Wall->GetId()});

		const int64 Roof = Editor.GetScene().CreateEntity("Roof")->GetId();
		REQUIRE(Roof == NextIdentifier);
		CHECK_FALSE(Editor.IsHidden(Roof));
		CHECK_FALSE(Editor.IsHidden(Component));
	}

	TEST_CASE("Hiding is no step of the history, and a scene that replaces the one being edited has nothing hidden")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		const int64 Wall = CreateEntity(Editor, "Wall");
		const std::vector<std::string> Steps = Editor.GetHistory().GetUndoStepNames();

		Editor.SetHiddenEntities({Wall});
		// A step that begins writes down first what has changed without a command since the last one: hiding changed
		// nothing that the history keeps, so no step is added for it, and none for a step in which nothing changed.
		Editor.BeginStep("Nothing");
		Editor.EndStep();
		CHECK(Editor.GetHistory().GetUndoStepNames() == Steps);
		REQUIRE(Editor.IsHidden(Wall));

		// The other scene's wall has the identifier of the one that was hidden.
		WScene* const Other = NewObject<WScene>();
		const int64 OtherWall = Other->CreateEntity("Wall")->GetId();
		REQUIRE(OtherWall == Wall);
		Editor.SetScene(*Other, {});
		CHECK(Editor.GetHiddenEntities().empty());
		CHECK_FALSE(Editor.IsHidden(OtherWall));
	}

	TEST_CASE("A new scene gives the identifiers of what was hidden to entities that are shown")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		const int64 Wall = CreateEntity(Editor, "Wall");
		const int64 Roof = CreateEntity(Editor, "Roof");
		const int64 Floor = CreateEntity(Editor, "Floor");
		Editor.SetHiddenEntities({Roof, Floor});
		// The floor is deleted and stays remembered, also when what is hidden is set again.
		REQUIRE(Editor.ExecuteCommand("Entity.Delete", ParseTestJson(std::format(R"({{"Entity": {}}})", Floor)))
					.HasSucceeded());
		Editor.SetHiddenEntities({Roof});

		// A new scene has no entities: neither identifier names anything in it when it becomes the scene.
		REQUIRE(Editor.ExecuteCommand("Scene.New", FJsonValue()).HasSucceeded());
		CHECK(Editor.GetHiddenEntities().empty());

		// It gives them out again, to entities that nobody hid.
		REQUIRE(CreateEntity(Editor, "Door") == Wall);
		const int64 Window = CreateEntity(Editor, "Window");
		const int64 Stair = CreateEntity(Editor, "Stair");
		REQUIRE(Window == Roof);
		REQUIRE(Stair == Floor);
		CHECK(Editor.GetHiddenEntities().empty());
		CHECK_FALSE(Editor.IsHidden(Window));
		CHECK_FALSE(Editor.IsHidden(Stair));
		CHECK_FALSE(Editor.IsLeftOutOfViewport(Window));
		CHECK_FALSE(Editor.IsLeftOutOfViewport(Stair));
	}

	TEST_CASE("The viewport leaves out what is hidden and all that is below it, and nothing while a game plays")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		WScene& Scene = Editor.GetScene();
		WEntity* const House = Scene.CreateEntity("House");
		WEntity* const Door = Scene.CreateEntity("Door", House);
		const int64 Handle = Scene.CreateEntity("Handle", Door)->GetId();
		const int64 Window = Scene.CreateEntity("Window", House)->GetId();
		const int64 Tree = Scene.CreateEntity("Tree")->GetId();
		const int64 NextIdentifier = Scene.GetNextId();
		CHECK_FALSE(Editor.IsLeftOutOfViewport(Door->GetId()));

		Editor.SetHiddenEntities({Door->GetId()});

		CHECK(Editor.IsLeftOutOfViewport(Door->GetId()));
		CHECK(Editor.IsLeftOutOfViewport(Handle));
		CHECK_FALSE(Editor.IsLeftOutOfViewport(House->GetId()));
		CHECK_FALSE(Editor.IsLeftOutOfViewport(Window));
		CHECK_FALSE(Editor.IsLeftOutOfViewport(Tree));
		CHECK_FALSE(Editor.IsLeftOutOfViewport(NextIdentifier));
		// Only the door is hidden itself.
		CHECK_FALSE(Editor.IsHidden(Handle));

		const int64 DoorId = Door->GetId();
		Editor.StartPlay();
		CHECK_FALSE(Editor.IsLeftOutOfViewport(DoorId));
		CHECK_FALSE(Editor.IsLeftOutOfViewport(Handle));
		Editor.StopPlay();
		CHECK(Editor.IsLeftOutOfViewport(Handle));
	}

	TEST_CASE("A hidden entity that is deleted is hidden no longer, and is hidden again when an undo brings it back")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		const int64 Wall = CreateEntity(Editor, "Wall");
		const int64 Roof = CreateEntity(Editor, "Roof");
		Editor.SetHiddenEntities({Wall, Roof});

		REQUIRE(Editor.ExecuteCommand("Entity.Delete", ParseTestJson(std::format(R"({{"Entity": {}}})", Wall)))
					.HasSucceeded());
		CHECK(Editor.GetHiddenEntities() == std::vector<int64>{Roof});
		CHECK_FALSE(Editor.IsHidden(Wall));
		// Its identifier is still remembered, but the viewport leaves out only what is there.
		CHECK_FALSE(Editor.IsLeftOutOfViewport(Wall));

		REQUIRE(Editor.Undo().has_value());
		CHECK(Editor.GetHiddenEntities() == std::vector<int64>{Wall, Roof});
		CHECK(Editor.IsHidden(Wall));
		CHECK(Editor.IsLeftOutOfViewport(Wall));
	}

	TEST_CASE(
		"What is hidden or shown while a hidden entity is deleted leaves it hidden for the undo that brings it back")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		const int64 Wall = CreateEntity(Editor, "Wall");
		const int64 Roof = CreateEntity(Editor, "Roof");
		const int64 Floor = CreateEntity(Editor, "Floor");
		Editor.SetHiddenEntities({Roof, Wall});
		REQUIRE(Editor.ExecuteCommand("Entity.Delete", ParseTestJson(std::format(R"({{"Entity": {}}})", Wall)))
					.HasSucceeded());
		std::vector<int64> ExpectedAfterUndo;
		SUBCASE("Another entity is hidden as well")
		{
			Editor.SetHiddenEntities({Roof, Floor});
			CHECK(Editor.GetHiddenEntities() == std::vector<int64>{Roof, Floor});
			// The wall counts before those that were hidden while it was gone.
			ExpectedAfterUndo = {Wall, Roof, Floor};
		}
		SUBCASE("Everything is shown")
		{
			Editor.SetHiddenEntities({});
			CHECK(Editor.GetHiddenEntities().empty());
			ExpectedAfterUndo = {Wall};
		}
		SUBCASE("The same entities are hidden again")
		{
			Editor.SetHiddenEntities({Roof});
			ExpectedAfterUndo = {Wall, Roof};
		}
		CHECK_FALSE(Editor.IsHidden(Wall));

		REQUIRE(Editor.Undo().has_value());

		CHECK(Editor.GetHiddenEntities() == ExpectedAfterUndo);
		CHECK(Editor.IsHidden(Wall));
		// Once it is back, it is shown like any other.
		Editor.SetHiddenEntities({});
		CHECK(Editor.GetHiddenEntities().empty());
	}

	TEST_CASE("An entity that an undo takes back to before it was made is shown when a redo brings it back")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		const int64 Wall = CreateEntity(Editor, "Wall");
		const int64 Roof = CreateEntity(Editor, "Roof");
		Editor.SetHiddenEntities({Wall, Roof});

		// The scene goes back to before the roof was made, and gives its identifier out again.
		REQUIRE(Editor.Undo().has_value());
		CHECK(Editor.GetHiddenEntities() == std::vector<int64>{Wall});
		REQUIRE(Editor.Redo().has_value());
		CHECK_FALSE(Editor.IsHidden(Roof));
		CHECK(Editor.GetHiddenEntities() == std::vector<int64>{Wall});

		// The same is true where another entity takes the identifier in its place.
		REQUIRE(Editor.Undo().has_value());
		const int64 Chimney = CreateEntity(Editor, "Chimney");
		REQUIRE(Chimney == Roof);
		CHECK_FALSE(Editor.IsHidden(Chimney));
	}

	TEST_CASE("While a game plays nothing is hidden, and what was hidden is hidden again when it stops")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		const int64 Wall = CreateEntity(Editor, "Wall");
		Editor.SetHiddenEntities({Wall});

		Editor.StartPlay();
		CHECK(Editor.GetHiddenEntities().empty());
		CHECK_FALSE(Editor.IsHidden(Wall));
		// The game's copy has the wall, and the game destroys it: the scene being edited still has it.
		WEntity* const Copy = Editor.GetScene().FindEntityById(Wall);
		REQUIRE(Copy != nullptr);
		Copy->Destroy();

		Editor.StopPlay();
		CHECK(Editor.GetHiddenEntities() == std::vector<int64>{Wall});
		CHECK(Editor.IsHidden(Wall));
	}

	TEST_CASE("Hiding while a game plays is a fatal error")
	{
		const FScopedEditorTest EditorTest;
		const FScopedLogCapture Capture;
		FEditor Editor;
		const int64 Wall = CreateEntity(Editor, "Wall");
		Editor.StartPlay();

		CHECK_THROWS_AS(Editor.SetHiddenEntities({Wall}), FFatalErrorException);
		Editor.StopPlay();
	}
}
