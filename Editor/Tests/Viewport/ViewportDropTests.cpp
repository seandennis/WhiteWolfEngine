#include "Viewport/ViewportDrop.h"

#include "Assets/AssetManager.h"
#include "Assets/ContentKind.h"
#include "Commands/CommandResult.h"
#include "Commands/TestAssetCommands.h"
#include "Editor.h"
#include "Json/JsonValue.h"
#include "Math/Vector.h"
#include "Object/ObjectGlobals.h"
#include "Reflection/PropertyValueTraits.h"
#include "Rendering/CameraComponent.h"
#include "Rendering/EnvironmentMap.h"
#include "Rendering/SkyLightComponent.h"
#include "Rendering/StaticMeshComponent.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "TestEditorObjects.h"
#include "Viewport/TestViewportCamera.h"
#include "Viewport/ViewportCamera.h"
#include "Viewport/ViewportDropAction.h"

#include <doctest/doctest.h>

#include <cmath>
#include <format>
#include <initializer_list>
#include <limits>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <utility>

namespace
{
	/** The picture that the drops of these tests are on, and its middle. */
	const FVector2f PictureSize(200.0f, 100.0f);
	const FVector2f Middle(100.0f, 50.0f);

	/** Puts the engine's cube of a metre into the scene, with its middle at a place, and returns its entity. */
	WEntity& AddCube(FEditor& Editor, const char* Name, const FVector& Location)
	{
		FJsonValue Arguments = FJsonValue::MakeObject();
		Arguments.SetMember("Asset", "Engine/Shapes#Cube");
		Arguments.SetMember("Location", TPropertyValueTraits<FVector>::ToJson(Location));
		const FCommandResult Result = Editor.ExecuteCommand("Asset.Place", Arguments);
		INFO("Error: ", Result.GetError());
		REQUIRE(Result.HasSucceeded());
		WEntity* const Entity = Editor.GetScene().FindEntityById(Result.GetValue().FindMember("Id")->GetInteger());
		REQUIRE(Entity != nullptr);
		Entity->SetName(Name);
		return *Entity;
	}

	/** Returns the static mesh component of an entity. */
	WStaticMeshComponent& GetMesh(WEntity& Entity)
	{
		WStaticMeshComponent* const Component = Entity.FindComponent<WStaticMeshComponent>();
		REQUIRE(Component != nullptr);
		return *Component;
	}

	/** Adds an entity with a sky light, which is visible and as bright as it is by default unless the test says. */
	WSkyLightComponent& AddSkyLight(FEditor& Editor, const char* Name)
	{
		WEntity* const Entity = Editor.GetScene().CreateEntity(Name);
		REQUIRE(Entity != nullptr);
		WSkyLightComponent* const Light = Entity->AddComponent<WSkyLightComponent>();
		REQUIRE(Light != nullptr);
		return *Light;
	}

	/** Loads an environment of the project, which the test holds until it ends. */
	WEnvironmentMap* LoadEnvironment(std::string_view AssetPath)
	{
		std::string Error;
		WEnvironmentMap* const Environment = FAssetManager::Load<WEnvironmentMap>(AssetPath, Error);
		INFO("Error: ", Error);
		REQUIRE(Environment != nullptr);
		return Environment;
	}

	/** What a drop says while the game's camera shows the picture. */
	constexpr const char* GameCameraRefusal = "The game's camera has the viewport: nothing is put down while it does.";

	/**
	 * Adds an entity with a camera of a game ten metres along Z from the origin, in the scene that the editor shows:
	 * during a game, the game's copy, in which it begins play at the start of the next frame.
	 */
	void AddGameCamera(FEditor& Editor)
	{
		WEntity* const Eye = Editor.GetScene().CreateEntity("Eye");
		REQUIRE(Eye != nullptr);
		Eye->SetWorldLocation(FVector(0.0, 0.0, 10.0));
		REQUIRE(Eye->AddComponent<WCameraComponent>() != nullptr);
	}

	void CheckNear(const FVector3f& Actual, const FVector3f& Expected)
	{
		CHECK(Actual.x == doctest::Approx(Expected.x));
		CHECK(Actual.y == doctest::Approx(Expected.y));
		CHECK(Actual.z == doctest::Approx(Expected.z));
	}
}

TEST_SUITE("FViewportDrop")
{
	TEST_CASE("A shape let go of where a mesh is seen goes onto that point of the mesh, facing as the mesh faces there")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		LookFromFront(Editor);
		AddCube(Editor, "Box", FVector(0.0));

		const FViewportDrop Drop =
			FViewportDrop::Find(Editor, EContentKind::Mesh, "Engine/Shapes#Sphere", Middle, PictureSize);

		CHECK(Drop.Action == EViewportDropAction::Place);
		CHECK(Drop.Path == "Engine/Shapes#Sphere");
		CHECK(Drop.EntityName == "Sphere");
		// The side of the box that faces the camera is half a metre in front of its middle.
		CHECK(Drop.Location == FVector(0.0, 0.0, 0.5));
		REQUIRE(Drop.Normal.has_value());
		CheckNear(*Drop.Normal, FVector3f(0.0f, 0.0f, 1.0f));
		CHECK(Drop.Sentence == "Place Sphere on \"Box\"");
	}

	TEST_CASE("Of two meshes behind one another the nearer is taken, and one that is not visible is gone through")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		LookFromFront(Editor);
		WEntity& Near = AddCube(Editor, "Near", FVector(0.0));
		AddCube(Editor, "Far", FVector(0.0, 0.0, -5.0));

		CHECK(FViewportDrop::Find(Editor, EContentKind::Mesh, "Engine/Shapes#Cube", Middle, PictureSize).Location ==
			FVector(0.0, 0.0, 0.5));
		GetMesh(Near).bVisible = false;
		const FViewportDrop Drop =
			FViewportDrop::Find(Editor, EContentKind::Mesh, "Engine/Shapes#Cube", Middle, PictureSize);
		CHECK(Drop.Location == FVector(0.0, 0.0, -4.5));
		CHECK(Drop.Sentence == "Place Cube on \"Far\"");
	}

	TEST_CASE(
		"Where no mesh is seen and the ray comes down onto the ground within reach, the drop goes onto the ground")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		LookDownAtOrigin(Editor);

		const FViewportDrop Drop =
			FViewportDrop::Find(Editor, EContentKind::Mesh, "Engine/Shapes#Cube", Middle, PictureSize);

		CHECK(Drop.Action == EViewportDropAction::Place);
		CHECK(Drop.Location == FVector(0.0, 0.0, 0.0));
		REQUIRE(Drop.Normal.has_value());
		CHECK(*Drop.Normal == FVector3f(0.0f, 1.0f, 0.0f));
		CHECK(Drop.Sentence == "Place Cube on the ground");
	}

	TEST_CASE("A drop goes through what the viewport hides, onto what is behind it, but not while a game plays")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		LookFromFront(Editor);
		const int64 Near = AddCube(Editor, "Near", FVector(0.0)).GetId();
		AddCube(Editor, "Far", FVector(0.0, 0.0, -5.0));
		Editor.SetHiddenEntities({Near});

		const FViewportDrop Drop =
			FViewportDrop::Find(Editor, EContentKind::Mesh, "Engine/Shapes#Cube", Middle, PictureSize);

		CHECK(Drop.Location == FVector(0.0, 0.0, -4.5));
		CHECK(Drop.Sentence == "Place Cube on \"Far\"");
		Editor.StartPlay();
		CHECK(FViewportDrop::Find(Editor, EContentKind::Mesh, "Engine/Shapes#Cube", Middle, PictureSize).Location ==
			FVector(0.0, 0.0, 0.5));
		Editor.StopPlay();
	}

	TEST_CASE("A mesh is taken however far it is, also where the ray goes through the ground before it meets the mesh")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		SUBCASE("Below the ground")
		{
			// The middle ray goes through the ground at the origin and meets the top of the box two metres lower.
			LookDownAtOrigin(Editor);
			AddCube(Editor, "Pit", FVector(0.0, -2.5, -2.0));

			const FViewportDrop Drop =
				FViewportDrop::Find(Editor, EContentKind::Mesh, "Engine/Shapes#Cube", Middle, PictureSize);

			CHECK(Drop.Location == FVector(0.0, -2.0, -2.0));
			REQUIRE(Drop.Normal.has_value());
			CheckNear(*Drop.Normal, FVector3f(0.0f, 1.0f, 0.0f));
			CHECK(Drop.Sentence == "Place Cube on \"Pit\"");
		}
		SUBCASE("Farther away than the ground is taken")
		{
			// The ground is taken ten focus distances away, ten metres here; the box is met twenty metres out.
			LookFromFront(Editor);
			FViewportCamera Camera = Editor.GetViewportCamera();
			Camera.FocusDistance = 1.0;
			Editor.SetViewportCamera(Camera);
			AddCube(Editor, "Far", FVector(0.0, 0.0, -10.5));

			const FViewportDrop Drop =
				FViewportDrop::Find(Editor, EContentKind::Mesh, "Engine/Shapes#Cube", Middle, PictureSize);

			CHECK(Drop.Location == FVector(0.0, 0.0, -10.0));
			CHECK(Drop.Sentence == "Place Cube on \"Far\"");
		}
	}

	TEST_CASE("Ground farther away than its reach in focus distances is not taken, and the drop goes into the air")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		// A metre above the ground, looking down by a degree: the ground in the middle is some 57 metres away.
		FViewportCamera Camera = Editor.GetViewportCamera();
		Camera.Location = FVector(0.0, 1.0, 0.0);
		Camera.Yaw = 0.0f;
		Camera.Pitch = -1.0f;
		SUBCASE("Within reach")
		{
			Camera.FocusDistance = 6.0;
			Editor.SetViewportCamera(Camera);
			const FViewportDrop Drop =
				FViewportDrop::Find(Editor, EContentKind::Mesh, "Engine/Shapes#Cube", Middle, PictureSize);
			CHECK(Drop.Normal.has_value());
			CHECK(Drop.Location.y == 0.0);
		}
		SUBCASE("Beyond reach")
		{
			Camera.FocusDistance = 5.0;
			Editor.SetViewportCamera(Camera);
			const FViewportDrop Drop =
				FViewportDrop::Find(Editor, EContentKind::Mesh, "Engine/Shapes#Cube", Middle, PictureSize);
			CHECK_FALSE(Drop.Normal.has_value());
			CHECK(Drop.Location == FViewportDrop::RoundToCentimetre(Camera.GetFocusPoint()));
			CHECK(Drop.Sentence == "Place Cube in front of the camera");
		}
	}

	TEST_CASE("From below the ground, a drop never goes onto the ground's underside")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		FViewportCamera Camera = Editor.GetViewportCamera();
		Camera.Location = FVector(0.0, -5.0, 5.0);
		Camera.Yaw = 0.0f;
		SUBCASE("Looking up at it")
		{
			Camera.Pitch = 45.0f;
		}
		SUBCASE("Looking down, away from it")
		{
			Camera.Pitch = -45.0f;
		}
		Camera.FocusDistance = 5.0;
		Editor.SetViewportCamera(Camera);

		const FViewportDrop Drop =
			FViewportDrop::Find(Editor, EContentKind::Mesh, "Engine/Shapes#Cube", Middle, PictureSize);

		CHECK_FALSE(Drop.Normal.has_value());
		CHECK(Drop.Location == FViewportDrop::RoundToCentimetre(Camera.GetFocusPoint()));
	}

	TEST_CASE(
		"Above the horizon the drop goes into the air at the depth of the focus point, in the middle at the point")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		FViewportCamera Camera = Editor.GetViewportCamera();
		Camera.Location = FVector(0.0, 2.0, 10.0);
		Camera.Yaw = 30.0f;
		Camera.Pitch = 10.0f;
		Camera.FocusDistance = 10.0;
		Editor.SetViewportCamera(Camera);

		const FViewportDrop Drop =
			FViewportDrop::Find(Editor, EContentKind::Mesh, "Engine/Shapes#Cube", Middle, PictureSize);

		CHECK(Drop.Action == EViewportDropAction::Place);
		CHECK_FALSE(Drop.Normal.has_value());
		CHECK(Drop.Location == FViewportDrop::RoundToCentimetre(Camera.GetFocusPoint()));
	}

	TEST_CASE("At the edge of the picture, a drop into the air is as far along the view as the focus point")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		LookFromFront(Editor);

		// Twice as wide as high, with sixty degrees from top to bottom: the right edge is at 2 tan 30 degrees across.
		const FViewportDrop Drop = FViewportDrop::Find(
			Editor, EContentKind::Mesh, "Engine/Shapes#Cube", FVector2f(200.0f, 50.0f), PictureSize);

		CHECK(Drop.Location == FVector(11.55, 0.0, 0.0));
	}

	TEST_CASE("A camera whose focus point is nearer than its near plane still finds a place in the air")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		LookFromFront(Editor);
		FViewportCamera Camera = Editor.GetViewportCamera();
		Camera.FocusDistance = FViewportCamera::MinFocusDistance;
		Editor.SetViewportCamera(Camera);

		const FViewportDrop Drop =
			FViewportDrop::Find(Editor, EContentKind::Mesh, "Engine/Shapes#Cube", Middle, PictureSize);

		CHECK(Drop.Location == FVector(0.0, 0.0, 9.95));
	}

	TEST_CASE("A place is rounded to the centimetre, with no minus sign on zero, exactly however far it is")
	{
		CHECK(FViewportDrop::RoundToCentimetre(FVector(1.234, 2.0049, -7.996)) == FVector(1.23, 2.0, -8.0));
		const FVector Zero = FViewportDrop::RoundToCentimetre(FVector(-0.004, 0.0, -0.0));
		CHECK(Zero == FVector(0.0));
		CHECK_FALSE(std::signbit(Zero.x));
		CHECK_FALSE(std::signbit(Zero.z));
		// A million kilometres out, a double still counts in steps of well below a millimetre.
		CHECK(FViewportDrop::RoundToCentimetre(FVector(1.0e9 + 0.123, 0.0, -1.0e9 - 0.456)) ==
			FVector(1.0e9 + 0.12, 0.0, -1.0e9 - 0.46));
	}

	TEST_CASE("A model, a mesh of a model and a shape are named as Asset.Place names what it places")
	{
		FAssetCommandTest Test;
		LookFromFront(Test.Editor);

		CHECK(
			FViewportDrop::Find(Test.Editor, EContentKind::Model, "Models/Crate.glb", Middle, PictureSize).EntityName ==
			"Crate");
		CHECK(FViewportDrop::Find(
				  Test.Editor, EContentKind::Mesh, "Models/Crate.glb#Meshes/0/Primitives/0", Middle, PictureSize)
				  .EntityName == "Crate");
		CHECK(FViewportDrop::Find(Test.Editor, EContentKind::Mesh, "Engine/Shapes#Plane", Middle, PictureSize)
				  .EntityName == "Plane");
	}

	TEST_CASE("A material goes to the mesh component that is seen first at the point, and names its entity")
	{
		FAssetCommandTest Test;
		LookFromFront(Test.Editor);
		WEntity& Box = AddCube(Test.Editor, "Box", FVector(0.0));
		AddCube(Test.Editor, "Behind", FVector(0.0, 0.0, -5.0));

		const FViewportDrop Drop =
			FViewportDrop::Find(Test.Editor, EContentKind::Material, "Red.wwmaterial", Middle, PictureSize);

		CHECK(Drop.Action == EViewportDropAction::SetMaterial);
		CHECK(Drop.ComponentId == GetMesh(Box).GetId());
		CHECK(Drop.EntityName == "Box");
		CHECK(Drop.Sentence == "Give \"Box\" this material");
	}

	TEST_CASE("A material where no mesh is seen, or on a mesh that has it already, goes nowhere and says why")
	{
		FAssetCommandTest Test;
		LookFromFront(Test.Editor);
		std::string ExpectedSentence;
		SUBCASE("Where no mesh is seen")
		{
			ExpectedSentence = "A material is given to a mesh: let go of it where one is seen.";
		}
		SUBCASE("On a mesh that has it")
		{
			REQUIRE(Test.Execute("Asset.CreateMaterial", R"({"Path": "Red.wwmaterial"})").HasSucceeded());
			WEntity& Box = AddCube(Test.Editor, "Box", FVector(0.0));
			REQUIRE(Test.Execute("Object.SetProperty",
							std::format(R"({{"Object": {}, "Property": "Material", "Value": "Red.wwmaterial"}})",
								GetMesh(Box).GetId()))
						.HasSucceeded());
			ExpectedSentence = "\"Box\" has this material already.";
		}

		const FViewportDrop Drop =
			FViewportDrop::Find(Test.Editor, EContentKind::Material, "Red.wwmaterial", Middle, PictureSize);

		CHECK(Drop.Action == EViewportDropAction::None);
		CHECK(Drop.Sentence == ExpectedSentence);
	}

	TEST_CASE("An environment goes to the sky light that lights the scene, else to the first that could")
	{
		FAssetCommandTest Test;
		REQUIRE(Test.Import(Test.WriteEnvironment("Evening.hdr")).HasSucceeded());
		REQUIRE(Test.Import(Test.WriteEnvironment("Night.hdr")).HasSucceeded());
		LookFromFront(Test.Editor);
		const WSkyLightComponent* Expected = nullptr;
		SUBCASE("A sky light without an environment")
		{
			Expected = &AddSkyLight(Test.Editor, "Sky");
		}
		SUBCASE("One that cannot light it before one that lights it")
		{
			AddSkyLight(Test.Editor, "Dark").Intensity = 0.0f;
			AddSkyLight(Test.Editor, "Empty");
			WSkyLightComponent& Lighting = AddSkyLight(Test.Editor, "Lighting");
			Lighting.Environment = LoadEnvironment("Night.hdr");
			Expected = &Lighting;
		}
		SUBCASE("One that is not visible before one that could light it")
		{
			AddSkyLight(Test.Editor, "Hidden").bVisible = false;
			Expected = &AddSkyLight(Test.Editor, "Shown");
		}
		SUBCASE("One that gives no light before one that could light it")
		{
			AddSkyLight(Test.Editor, "Dark").Intensity = 0.0f;
			Expected = &AddSkyLight(Test.Editor, "Bright");
		}
		// Each of these has an environment and does not light the scene, as the renderer does not light it with them.
		SUBCASE("One with an environment that is not visible before one that lights it")
		{
			WSkyLightComponent& Hidden = AddSkyLight(Test.Editor, "Hidden");
			Hidden.bVisible = false;
			Hidden.Environment = LoadEnvironment("Night.hdr");
			WSkyLightComponent& Lighting = AddSkyLight(Test.Editor, "Lighting");
			Lighting.Environment = LoadEnvironment("Night.hdr");
			Expected = &Lighting;
		}
		SUBCASE("One with an environment that gives no light before one that lights it")
		{
			WSkyLightComponent& Dark = AddSkyLight(Test.Editor, "Dark");
			Dark.Intensity = 0.0f;
			Dark.Environment = LoadEnvironment("Night.hdr");
			WSkyLightComponent& Lighting = AddSkyLight(Test.Editor, "Lighting");
			Lighting.Environment = LoadEnvironment("Night.hdr");
			Expected = &Lighting;
		}
		SUBCASE("One with an environment and a light of no number before one that lights it")
		{
			WSkyLightComponent& Blinding = AddSkyLight(Test.Editor, "Blinding");
			Blinding.Intensity = std::numeric_limits<float>::infinity();
			Blinding.Environment = LoadEnvironment("Night.hdr");
			WSkyLightComponent& Lighting = AddSkyLight(Test.Editor, "Lighting");
			Lighting.Environment = LoadEnvironment("Night.hdr");
			Expected = &Lighting;
		}
		SUBCASE("One with an environment that has no picture before one that lights it")
		{
			WSkyLightComponent& Blank = AddSkyLight(Test.Editor, "Blank");
			Blank.Environment = NewObject<WEnvironmentMap>();
			WSkyLightComponent& Lighting = AddSkyLight(Test.Editor, "Lighting");
			Lighting.Environment = LoadEnvironment("Night.hdr");
			Expected = &Lighting;
		}

		const FViewportDrop Drop =
			FViewportDrop::Find(Test.Editor, EContentKind::Environment, "Evening.hdr", Middle, PictureSize);

		CHECK(Drop.Action == EViewportDropAction::SetEnvironment);
		REQUIRE(Expected != nullptr);
		CHECK(Drop.ComponentId == Expected->GetId());
		CHECK(Drop.Sentence ==
			std::format("Light the scene with it, through the sky light of \"{}\"", Expected->GetOwner()->GetName()));
	}

	TEST_CASE(
		"An environment where no sky light could light the scene is placed as a new Sky Light where it is let go of")
	{
		FAssetCommandTest Test;
		REQUIRE(Test.Import(Test.WriteEnvironment("Evening.hdr")).HasSucceeded());
		LookFromFront(Test.Editor);
		SUBCASE("No sky light")
		{
		}
		SUBCASE("Only one that is not visible")
		{
			AddSkyLight(Test.Editor, "Hidden").bVisible = false;
		}
		SUBCASE("Only one that gives no light")
		{
			AddSkyLight(Test.Editor, "Dark").Intensity = 0.0f;
		}

		// At the right edge of the picture, in the air at the depth of the focus point.
		const FViewportDrop Drop = FViewportDrop::Find(
			Test.Editor, EContentKind::Environment, "Evening.hdr", FVector2f(200.0f, 50.0f), PictureSize);

		CHECK(Drop.Action == EViewportDropAction::Place);
		CHECK(Drop.EntityName == "Sky Light");
		CHECK(Drop.Location == FVector(11.55, 0.0, 0.0));
		CHECK_FALSE(Drop.Normal.has_value());
		CHECK(Drop.Sentence == "Place a Sky Light that lights the scene with it");
	}

	TEST_CASE("An environment that the sky light lights the scene with already goes nowhere and says so")
	{
		FAssetCommandTest Test;
		REQUIRE(Test.Import(Test.WriteEnvironment("Evening.hdr")).HasSucceeded());
		LookFromFront(Test.Editor);
		AddSkyLight(Test.Editor, "Sky").Environment = LoadEnvironment("Evening.hdr");

		const FViewportDrop Drop =
			FViewportDrop::Find(Test.Editor, EContentKind::Environment, "Evening.hdr", Middle, PictureSize);

		CHECK(Drop.Action == EViewportDropAction::None);
		CHECK(Drop.Sentence == "\"Sky\" lights the scene with this environment already.");
	}

	TEST_CASE("An environment passes over the sky lights that the viewport hides, as the viewport's picture does")
	{
		FAssetCommandTest Test;
		REQUIRE(Test.Import(Test.WriteEnvironment("Evening.hdr")).HasSucceeded());
		REQUIRE(Test.Import(Test.WriteEnvironment("Night.hdr")).HasSucceeded());
		LookFromFront(Test.Editor);
		// The rig is made first, so that a sky light put on it is still the first of the scene.
		WEntity* const Rig = Test.Editor.GetScene().CreateEntity("Rig");
		REQUIRE(Rig != nullptr);
		WSkyLightComponent& Day = AddSkyLight(Test.Editor, "Day");
		Day.Environment = LoadEnvironment("Evening.hdr");
		WSkyLightComponent& Night = AddSkyLight(Test.Editor, "Night");
		Night.Environment = LoadEnvironment("Night.hdr");
		const auto FindSentence = [&Test](const char* Path)
		{
			return FViewportDrop::Find(Test.Editor, EContentKind::Environment, Path, Middle, PictureSize).Sentence;
		};
		const std::string ToDay = "Light the scene with it, through the sky light of \"Day\"";
		REQUIRE(FindSentence("Night.hdr") == ToDay);
		SUBCASE("Hidden itself")
		{
			Test.Editor.SetHiddenEntities({Day.GetOwner()->GetId()});
		}
		SUBCASE("Below a hidden entity")
		{
			REQUIRE(Day.GetOwner()->SetParent(Rig));
			REQUIRE(FindSentence("Night.hdr") == ToDay);
			Test.Editor.SetHiddenEntities({Rig->GetId()});
		}

		// The picture is lit by the night, which is given the environment that the day has: the day, which the
		// viewport leaves out, has it already, and that refuses nothing.
		const FViewportDrop Drop =
			FViewportDrop::Find(Test.Editor, EContentKind::Environment, "Evening.hdr", Middle, PictureSize);

		CHECK(Drop.Action == EViewportDropAction::SetEnvironment);
		CHECK(Drop.ComponentId == Night.GetId());
		CHECK(Drop.Sentence == "Light the scene with it, through the sky light of \"Night\"");

		// A game shows everything, and its copy is lit by the day again.
		Test.Editor.StartPlay();
		CHECK(FindSentence("Night.hdr") == ToDay);
		Test.Editor.StopPlay();
	}

	TEST_CASE("Where the viewport hides the sky light that lights the scene, another's own environment is refused")
	{
		FAssetCommandTest Test;
		REQUIRE(Test.Import(Test.WriteEnvironment("Evening.hdr")).HasSucceeded());
		REQUIRE(Test.Import(Test.WriteEnvironment("Night.hdr")).HasSucceeded());
		LookFromFront(Test.Editor);
		WSkyLightComponent& Day = AddSkyLight(Test.Editor, "Day");
		Day.Environment = LoadEnvironment("Evening.hdr");
		AddSkyLight(Test.Editor, "Night").Environment = LoadEnvironment("Night.hdr");
		Test.Editor.SetHiddenEntities({Day.GetOwner()->GetId()});

		const FViewportDrop Drop =
			FViewportDrop::Find(Test.Editor, EContentKind::Environment, "Night.hdr", Middle, PictureSize);

		CHECK(Drop.Action == EViewportDropAction::None);
		CHECK(Drop.Sentence == "\"Night\" lights the scene with this environment already.");
	}

	TEST_CASE("Where the viewport hides the only sky light, an environment is placed as a new Sky Light")
	{
		FAssetCommandTest Test;
		REQUIRE(Test.Import(Test.WriteEnvironment("Evening.hdr")).HasSucceeded());
		REQUIRE(Test.Import(Test.WriteEnvironment("Night.hdr")).HasSucceeded());
		LookFromFront(Test.Editor);
		WSkyLightComponent& Sky = AddSkyLight(Test.Editor, "Sky");
		Sky.Environment = LoadEnvironment("Night.hdr");
		Test.Editor.SetHiddenEntities({Sky.GetOwner()->GetId()});
		const char* Path = nullptr;
		SUBCASE("Another environment than the hidden sky light has")
		{
			Path = "Evening.hdr";
		}
		SUBCASE("The environment that the hidden sky light has")
		{
			Path = "Night.hdr";
		}

		const FViewportDrop Drop =
			FViewportDrop::Find(Test.Editor, EContentKind::Environment, Path, Middle, PictureSize);

		CHECK(Drop.Action == EViewportDropAction::Place);
		CHECK(Drop.EntityName == "Sky Light");
		CHECK(Drop.Sentence == "Place a Sky Light that lights the scene with it");
	}

	TEST_CASE("A picture, a sound and a scene go nowhere and say why, a scene also where its path is no asset path")
	{
		FAssetCommandTest Test;
		LookFromFront(Test.Editor);
		AddCube(Test.Editor, "Box", FVector(0.0));

		const FViewportDrop Picture =
			FViewportDrop::Find(Test.Editor, EContentKind::Picture, "Wood.png", Middle, PictureSize);
		CHECK(Picture.Action == EViewportDropAction::None);
		CHECK(Picture.Sentence == "A picture is not placed by itself: a material shows it, as one of its textures.");

		const FViewportDrop Sound =
			FViewportDrop::Find(Test.Editor, EContentKind::Sound, "Click.wav", Middle, PictureSize);
		CHECK(Sound.Action == EViewportDropAction::None);
		CHECK(Sound.Sentence == "A sound is not placed by itself: it is heard, and there is nothing of it to see.");

		for (const std::string Scene : {"Levels/Arena.wwscene", "Levels/Arena#One#Two.wwscene"})
		{
			const FViewportDrop Drop =
				FViewportDrop::Find(Test.Editor, EContentKind::Scene, Scene, Middle, PictureSize);
			CHECK(Drop.Action == EViewportDropAction::None);
			CHECK(Drop.Sentence == "A scene is not placed in another: a double click on its tile opens it.");
		}
	}

	TEST_CASE("A prefab is placed where a shape would be, named after its file, without loading it")
	{
		FAssetCommandTest Test;
		// The file is in the project, so that working the drop out could load it, and must not. The import loaded it to
		// check it, and nothing holds it after.
		REQUIRE(Test.Import(Test.WriteText("Crate.wwprefab", CratePrefabText), "Prefabs").HasSucceeded());
		CollectGarbage();
		REQUIRE(FAssetManager::FindLoadedPackage("Prefabs/Crate.wwprefab") == nullptr);
		LookFromFront(Test.Editor);
		AddCube(Test.Editor, "Box", FVector(0.0));

		const FViewportDrop Drop =
			FViewportDrop::Find(Test.Editor, EContentKind::Prefab, "Prefabs/Crate.wwprefab", Middle, PictureSize);
		const FViewportDrop Cube =
			FViewportDrop::Find(Test.Editor, EContentKind::Mesh, "Engine/Shapes#Cube", Middle, PictureSize);

		CHECK(Drop.Action == EViewportDropAction::Place);
		CHECK(Drop.Path == "Prefabs/Crate.wwprefab");
		CHECK(Drop.EntityName == "Crate");
		CHECK(Drop.Location == Cube.Location);
		CHECK(Drop.Normal == Cube.Normal);
		CHECK(Drop.Sentence == "Place Crate on \"Box\"");
		CHECK(FAssetManager::FindLoadedPackage("Prefabs/Crate.wwprefab") == nullptr);
	}

	TEST_CASE("Without a project, only what the engine has built in is placed")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		LookFromFront(Editor);

		CHECK(FViewportDrop::Find(Editor, EContentKind::Mesh, "Engine/Shapes#Cube", Middle, PictureSize).Action ==
			EViewportDropAction::Place);
		const FViewportDrop Model = FViewportDrop::Find(Editor, EContentKind::Model, "Crate.glb", Middle, PictureSize);
		CHECK(Model.Action == EViewportDropAction::None);
		CHECK(Model.Sentence == "No project is open, and without one only what the engine has built in is placed.");
	}

	TEST_CASE("A path that is no asset path goes nowhere and says why")
	{
		FAssetCommandTest Test;

		const FViewportDrop Drop =
			FViewportDrop::Find(Test.Editor, EContentKind::Model, "../Crate.glb", Middle, PictureSize);

		CHECK(Drop.Action == EViewportDropAction::None);
		CHECK(Drop.Sentence == "\"../Crate.glb\" is not the path of an asset: it must not have the part \"..\".");
	}

	TEST_CASE("During a game, the drop is worked out in the game's copy")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		LookFromFront(Editor);
		Editor.StartPlay();
		REQUIRE(Editor.IsPlaying());
		AddCube(Editor, "Played", FVector(0.0));

		const FViewportDrop Drop =
			FViewportDrop::Find(Editor, EContentKind::Mesh, "Engine/Shapes#Cube", Middle, PictureSize);

		CHECK(Drop.Sentence == "Place Cube on \"Played\"");
		Editor.StopPlay();
		CHECK(FViewportDrop::Find(Editor, EContentKind::Mesh, "Engine/Shapes#Cube", Middle, PictureSize).Sentence ==
			"Place Cube in front of the camera");
	}

	TEST_CASE("While the game's camera shows the picture, no tile is put down, and the drop says why")
	{
		FAssetCommandTest Test;
		LookFromFront(Test.Editor);
		AddCube(Test.Editor, "Box", FVector(0.0));
		AddGameCamera(Test.Editor);
		Test.Editor.StartPlay();
		REQUIRE(Test.Editor.IsGameCameraShown());

		const std::initializer_list<std::pair<EContentKind, const char*>> Tiles = {
			{EContentKind::Mesh, "Engine/Shapes#Cube"},
			{EContentKind::Model, "Crate.glb"},
			{EContentKind::Material, "Red.wwmaterial"},
			{EContentKind::Environment, "Evening.hdr"},
			{EContentKind::Picture, "Wood.png"},
			{EContentKind::Sound, "Click.wav"},
			{EContentKind::Scene, "Levels/Arena.wwscene"},
			{EContentKind::Model, "../Crate.glb"},
		};
		for (const auto& [Kind, Path] : Tiles)
		{
			INFO("Path: ", Path);
			const FViewportDrop Drop = FViewportDrop::Find(Test.Editor, Kind, Path, Middle, PictureSize);
			CHECK(Drop.Action == EViewportDropAction::None);
			CHECK(Drop.Path == Path);
			CHECK(Drop.Sentence == GameCameraRefusal);
		}
		Test.Editor.StopPlay();
	}

	TEST_CASE("While the game's camera shows the picture, the drop says so also where no project is open")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		LookFromFront(Editor);
		AddGameCamera(Editor);
		Editor.StartPlay();
		REQUIRE(Editor.IsGameCameraShown());

		const FViewportDrop Drop = FViewportDrop::Find(Editor, EContentKind::Model, "Crate.glb", Middle, PictureSize);

		CHECK(Drop.Action == EViewportDropAction::None);
		CHECK(Drop.Sentence == GameCameraRefusal);
		Editor.StopPlay();
	}

	TEST_CASE("A game without a camera, or whose camera has not begun play, has a shape placed as outside a game")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		LookFromFront(Editor);
		AddCube(Editor, "Box", FVector(0.0));
		Editor.StartPlay();
		REQUIRE_FALSE(Editor.IsGameCameraShown());
		const auto FindCube = [&Editor]
		{
			return FViewportDrop::Find(Editor, EContentKind::Mesh, "Engine/Shapes#Cube", Middle, PictureSize);
		};
		CHECK(FindCube().Action == EViewportDropAction::Place);
		CHECK(FindCube().Sentence == "Place Cube on \"Box\"");

		// A camera attached during the game begins at the start of the next frame, and has the picture from then on.
		AddGameCamera(Editor);
		REQUIRE_FALSE(Editor.IsGameCameraShown());
		CHECK(FindCube().Action == EViewportDropAction::Place);
		CHECK(FindCube().Sentence == "Place Cube on \"Box\"");
		Editor.StepPlay(1);
		REQUIRE(Editor.IsGameCameraShown());
		CHECK(FindCube().Action == EViewportDropAction::None);
		CHECK(FindCube().Sentence == GameCameraRefusal);
		Editor.StopPlay();
	}

	TEST_CASE("Working out a drop loads nothing")
	{
		FAssetCommandTest Test;
		REQUIRE(Test.Import(Test.WriteSquare("Square.gltf")).HasSucceeded());
		REQUIRE(Test.Execute("Asset.CreateMaterial", R"({"Path": "Red.wwmaterial"})").HasSucceeded());
		REQUIRE(Test.Import(Test.WriteEnvironment("Evening.hdr")).HasSucceeded());
		REQUIRE(Test.Import(Test.WriteSound("Click.wav", 1, 48000, {1, 2})).HasSucceeded());
		CollectGarbage();
		LookFromFront(Test.Editor);
		AddCube(Test.Editor, "Box", FVector(0.0));

		FViewportDrop::Find(Test.Editor, EContentKind::Model, "Square.gltf", Middle, PictureSize);
		FViewportDrop::Find(Test.Editor, EContentKind::Mesh, "Square.gltf#Meshes/0/Primitives/0", Middle, PictureSize);
		FViewportDrop::Find(Test.Editor, EContentKind::Material, "Red.wwmaterial", Middle, PictureSize);
		FViewportDrop::Find(Test.Editor, EContentKind::Environment, "Evening.hdr", Middle, PictureSize);
		FViewportDrop::Find(Test.Editor, EContentKind::Sound, "Click.wav", Middle, PictureSize);

		CHECK(FAssetManager::FindLoadedPackage("Square.gltf") == nullptr);
		CHECK(FAssetManager::FindLoadedPackage("Red.wwmaterial") == nullptr);
		CHECK(FAssetManager::FindLoadedPackage("Evening.hdr") == nullptr);
		CHECK(FAssetManager::FindLoadedPackage("Click.wav") == nullptr);
	}
}
