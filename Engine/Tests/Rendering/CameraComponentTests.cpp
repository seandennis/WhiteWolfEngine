#include "Rendering/CameraComponent.h"

#include "Core/EnumClassFlags.h"
#include "Logging/LogMessage.h"
#include "Logging/LogVerbosity.h"
#include "Math/Quat.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Object/Class.h"
#include "Object/ObjectPtr.h"
#include "Object/WeakObjectPtr.h"
#include "Reflection/Function.h"
#include "Reflection/FunctionFlags.h"
#include "Reflection/Property.h"
#include "Reflection/PropertyFlags.h"
#include "Rendering/CameraView.h"
#include "Rendering/CameraViewReplacements.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/TestSceneObjects.h"
#include "TestSupport/ScopedLogCapture.h"

#include <doctest/doctest.h>

#include <glm/gtc/quaternion.hpp>
#include <glm/trigonometric.hpp>

#include <array>
#include <cmath>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

// The camera of a game (D-133): the view that a camera component makes, the camera that a game is seen through, and
// what the scene warns of its cameras, at the end of BeginPlay and of every frame, whoever asks.

namespace
{
	/** Returns the texts of the warnings to LogScene that a capture holds, oldest first. */
	std::vector<std::string> GetSceneWarnings(const FScopedLogCapture& Capture)
	{
		std::vector<std::string> Warnings;
		for (const FLogMessage& Message : Capture.GetMessages())
		{
			if (Message.Category == "LogScene" && Message.Verbosity == ELogVerbosity::Warning)
			{
				Warnings.push_back(Message.Text);
			}
		}
		return Warnings;
	}

	/** Makes an entity at the root of a scene with a camera component, and returns the camera. */
	WCameraComponent* AddCamera(WScene& Scene, const std::string& EntityName)
	{
		WEntity* const Entity = Scene.CreateEntity(EntityName);
		REQUIRE(Entity != nullptr);
		WCameraComponent* const Camera = Entity->AddComponent<WCameraComponent>();
		REQUIRE(Camera != nullptr);
		return Camera;
	}

	/** Gives an entity a rotation of its own, of any length, leaving its place and scale. */
	void SetRotation(WEntity& Entity, const FQuat& Rotation)
	{
		FTransform Transform = Entity.GetRelativeTransform();
		Transform.Rotation = Rotation;
		Entity.SetRelativeTransform(Transform);
	}

	/** One value of a camera that a view cannot be drawn with, and what the scene says of it. */
	struct FUnusableValue
	{
		std::string_view Name;
		ECameraViewReplacements Replaced;
		std::string_view Warning;
	};
}

TEST_SUITE("WCameraComponent")
{
	TEST_CASE("A camera is seen from its entity's place and rotation in the world, below a turned and scaled parent")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		FScopedLogCapture Capture;
		WEntity* const Parent = Scene->CreateEntity("Rig");
		REQUIRE(Parent != nullptr);
		FTransform ParentTransform;
		ParentTransform.Location = FVector(1.0e13, 5.0, -3.0e12);
		// A half turn about Y, whose quaternion is exact in single precision, so that the place below it is exact too.
		ParentTransform.Rotation = FQuat(0.0f, 0.0f, 1.0f, 0.0f);
		ParentTransform.Scale = FVector3f(2.0f);
		Parent->SetRelativeTransform(ParentTransform);
		WEntity* const Child = Scene->CreateEntity("Eye", Parent);
		REQUIRE(Child != nullptr);
		FTransform ChildTransform;
		ChildTransform.Location = FVector(1.0, 0.25, 0.0);
		ChildTransform.Rotation = glm::angleAxis(glm::radians(-30.0f), FVector3f(1.0f, 0.0f, 0.0f));
		Child->SetRelativeTransform(ChildTransform);
		WCameraComponent* const Camera = Child->AddComponent<WCameraComponent>();
		REQUIRE(Camera != nullptr);
		Camera->VerticalFieldOfView = 45.0f;
		Camera->NearPlane = 0.5f;
		Camera->Exposure = 0.25f;

		const FCameraView View = Camera->MakeView();
		const FTransform World = Child->GetWorldTransform();
		CHECK(View.Location == World.Location);
		// The parent turns the child's place half around Y and doubles it: its X becomes -X, two metres long, and a
		// whole number of metres from a whole number of metres is exact so far out.
		CHECK(View.Location.x == 1.0e13 - 2.0);
		CHECK(View.Location.y == 5.5);
		CHECK(View.Location.z == -3.0e12);
		const FQuat Expected = glm::normalize(ParentTransform.Rotation * ChildTransform.Rotation);
		CHECK(View.Rotation.w == doctest::Approx(Expected.w));
		CHECK(View.Rotation.x == doctest::Approx(Expected.x));
		CHECK(View.Rotation.y == doctest::Approx(Expected.y));
		CHECK(View.Rotation.z == doctest::Approx(Expected.z));
		CHECK(View.VerticalFieldOfView == 45.0f);
		CHECK(View.NearPlane == 0.5f);
		CHECK(View.Exposure == 0.25f);
		CHECK(View.IsValid());
		CHECK(Camera->FindReplacedValues() == ECameraViewReplacements::None);
		CHECK(Capture.GetMessages().empty());
	}

	TEST_CASE("A camera's rotation is made of unit length, whatever its length was")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WCameraComponent* const Camera = AddCamera(*Scene.Get(), "Camera");
		// A quarter turn about Y, a hundred times too long, and then a millionth of its length.
		SetRotation(*Camera->GetOwner(), FQuat(70.71068f, 0.0f, 70.71068f, 0.0f));
		FCameraView View = Camera->MakeView();
		CHECK(View.IsValid());
		CHECK(glm::length(View.Rotation) == doctest::Approx(1.0f));
		CHECK(View.Rotation.y == doctest::Approx(0.7071068f));

		SetRotation(*Camera->GetOwner(), FQuat(7.071068e-30f, 0.0f, 7.071068e-30f, 0.0f));
		View = Camera->MakeView();
		CHECK(View.IsValid());
		CHECK(View.Rotation.w == doctest::Approx(0.7071068f));
		CHECK(View.Rotation.y == doctest::Approx(0.7071068f));
		CHECK(Camera->FindReplacedValues() == ECameraViewReplacements::None);
	}

	TEST_CASE("A rotation of no length and one that is not finite are replaced by none, and the view is valid")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		FScopedLogCapture Capture;
		WCameraComponent* const Camera = AddCamera(*Scene.Get(), "Camera");
		const float NotANumber = std::numeric_limits<float>::quiet_NaN();
		const float Infinity = std::numeric_limits<float>::infinity();
		const std::array<FQuat, 3> Rotations{
			FQuat(0.0f, 0.0f, 0.0f, 0.0f), FQuat(1.0f, NotANumber, 0.0f, 0.0f), FQuat(0.5f, 0.0f, -Infinity, 0.0f)};
		for (const FQuat& Rotation : Rotations)
		{
			CAPTURE(Rotation.x);
			SetRotation(*Camera->GetOwner(), Rotation);
			CHECK(Camera->FindReplacedValues() == ECameraViewReplacements::Rotation);
			const FCameraView View = Camera->MakeView();
			CHECK(View.IsValid());
			CHECK(View.Rotation == FCameraView().Rotation);
			CHECK(View.Location == FVector(0.0));
		}
		CHECK(Capture.GetMessages().empty());
	}

	TEST_CASE("A camera that belongs to no entity is seen from the origin without a rotation, and keeps its own values")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		FScopedLogCapture Capture;
		WCameraComponent* const Camera = AddCamera(*Scene.Get(), "Camera");
		Camera->VerticalFieldOfView = 45.0f;
		Camera->NearPlane = 0.5f;
		Camera->Exposure = 0.25f;
		WEntity* const Entity = Camera->GetOwner();
		FTransform Transform;
		Transform.Location = FVector(30.0, -4.0, 12.5);
		Transform.Rotation = glm::angleAxis(glm::radians(40.0f), FVector3f(0.0f, 1.0f, 0.0f));
		Entity->SetRelativeTransform(Transform);
		REQUIRE(Entity->RemoveComponent(Camera));

		// Asked before anything collects, while the component is still allocated.
		CHECK(Camera->GetOwner() == nullptr);
		CHECK(Camera->FindReplacedValues() == (ECameraViewReplacements::Location | ECameraViewReplacements::Rotation));
		const FCameraView View = Camera->MakeView();
		CHECK(View.IsValid());
		CHECK(View.Location == FVector(0.0));
		CHECK(View.Rotation == FCameraView().Rotation);
		CHECK(View.VerticalFieldOfView == 45.0f);
		CHECK(View.NearPlane == 0.5f);
		CHECK(View.Exposure == 0.25f);
		CHECK(Capture.GetMessages().empty());
	}

	TEST_CASE("Each value that a picture cannot be drawn with is replaced, and warned of once in a game of many frames")
	{
		const float NotANumber = std::numeric_limits<float>::quiet_NaN();
		const float Infinity = std::numeric_limits<float>::infinity();
		const std::string_view LocationWarning =
			"Entity 'Camera', WCameraComponent 2: its place (nan, 0, 0) is not finite, "
			"so the game is seen from (0, 0, 0).";
		const std::string_view RotationWarning =
			"Entity 'Camera', WCameraComponent 2: its rotation [0, 0, 0, 0] is not finite or has no length, "
			"so the game is seen facing along -Z.";
		const std::string_view FieldOfViewWarning =
			"Entity 'Camera', WCameraComponent 2: its vertical field of view 180 is not between 1 and 179 degrees, "
			"so the game is seen with 60.";
		const std::string_view NearPlaneWarning =
			"Entity 'Camera', WCameraComponent 2: its near plane 0 is not finite and above zero, "
			"so the game is seen with 0.1.";
		const std::string_view ExposureWarning =
			"Entity 'Camera', WCameraComponent 2: its exposure inf is not finite and above zero, "
			"so the game is seen with 1.";
		const std::array<FUnusableValue, 5> Values{{
			{"Location", ECameraViewReplacements::Location, LocationWarning},
			{"Rotation", ECameraViewReplacements::Rotation, RotationWarning},
			{"VerticalFieldOfView", ECameraViewReplacements::VerticalFieldOfView, FieldOfViewWarning},
			{"NearPlane", ECameraViewReplacements::NearPlane, NearPlaneWarning},
			{"Exposure", ECameraViewReplacements::Exposure, ExposureWarning},
		}};
		for (const FUnusableValue& Value : Values)
		{
			CAPTURE(Value.Name);
			const FScopedSceneTest SceneTest;
			const FScopedTestScene Scene;
			WCameraComponent* const Camera = AddCamera(*Scene.Get(), "Camera");
			REQUIRE(Camera->GetId() == 2);
			WEntity* const Entity = Camera->GetOwner();
			switch (Value.Replaced)
			{
				case ECameraViewReplacements::Location:
				{
					FTransform Transform = Entity->GetRelativeTransform();
					Transform.Location.x = static_cast<double>(NotANumber);
					Entity->SetRelativeTransform(Transform);
					break;
				}
				case ECameraViewReplacements::Rotation:
					SetRotation(*Entity, FQuat(0.0f, 0.0f, 0.0f, 0.0f));
					break;
				case ECameraViewReplacements::VerticalFieldOfView:
					Camera->VerticalFieldOfView = 180.0f;
					break;
				case ECameraViewReplacements::NearPlane:
					Camera->NearPlane = 0.0f;
					break;
				case ECameraViewReplacements::Exposure:
					Camera->Exposure = Infinity;
					break;
				default:
					FAIL("no such value");
			}

			// Nothing asks for the camera or its view while the game plays.
			FScopedLogCapture Capture;
			Scene->BeginPlay();
			for (int32 Frame = 0; Frame < 30; ++Frame)
			{
				Scene->StepFrame();
			}
			const std::vector<std::string> Warnings = GetSceneWarnings(Capture);
			REQUIRE(Warnings.size() == 1);
			CHECK(Warnings[0] == Value.Warning);

			CHECK(Camera->FindReplacedValues() == Value.Replaced);
			const FCameraView View = Camera->MakeView();
			CHECK(View.IsValid());
			const FCameraView Defaults;
			CHECK(View.Location ==
				(Value.Replaced == ECameraViewReplacements::Location ? Defaults.Location : Entity->GetWorldLocation()));
			CHECK(View.VerticalFieldOfView == Defaults.VerticalFieldOfView);
			CHECK(View.NearPlane == Defaults.NearPlane);
			CHECK(View.Exposure == Defaults.Exposure);
			Scene->EndPlay();
		}
	}

	TEST_CASE(
		"A field of view of exactly 1 and 179 degrees is kept, and one a step of single precision past each is not")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WCameraComponent* const Camera = AddCamera(*Scene.Get(), "Camera");
		for (const float Kept : {FCameraView::MinFieldOfView, FCameraView::MaxFieldOfView})
		{
			Camera->VerticalFieldOfView = Kept;
			CHECK(Camera->FindReplacedValues() == ECameraViewReplacements::None);
			CHECK(Camera->MakeView().VerticalFieldOfView == Kept);
		}
		const float BelowMin = std::nextafter(FCameraView::MinFieldOfView, 0.0f);
		const float AboveMax = std::nextafter(FCameraView::MaxFieldOfView, 360.0f);
		for (const float Replaced : {BelowMin, AboveMax, std::numeric_limits<float>::quiet_NaN()})
		{
			CAPTURE(Replaced);
			Camera->VerticalFieldOfView = Replaced;
			CHECK(Camera->FindReplacedValues() == ECameraViewReplacements::VerticalFieldOfView);
			CHECK(Camera->MakeView().VerticalFieldOfView == 60.0f);
		}

		// The smallest near plane and exposure above zero are kept, and the view of them is valid; zero, below zero,
		// infinity and not a number are not kept.
		const float Smallest = std::numeric_limits<float>::denorm_min();
		Camera->VerticalFieldOfView = 60.0f;
		Camera->NearPlane = Smallest;
		Camera->Exposure = Smallest;
		CHECK(Camera->FindReplacedValues() == ECameraViewReplacements::None);
		CHECK(Camera->MakeView().IsValid());
		CHECK(Camera->MakeView().NearPlane == Smallest);
		CHECK(Camera->MakeView().Exposure == Smallest);
		for (const float Replaced :
			{0.0f, -1.0f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()})
		{
			CAPTURE(Replaced);
			Camera->NearPlane = Replaced;
			Camera->Exposure = Replaced;
			CHECK(Camera->FindReplacedValues() ==
				(ECameraViewReplacements::NearPlane | ECameraViewReplacements::Exposure));
			CHECK(Camera->MakeView().IsValid());
		}
	}

	TEST_CASE("MakeView and FindGameCamera log nothing, however often they are asked")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WCameraComponent* const Camera = AddCamera(*Scene.Get(), "Camera");
		AddCamera(*Scene.Get(), "Second");
		Camera->NearPlane = -1.0f;
		Scene->BeginPlay();

		FScopedLogCapture Capture;
		for (int32 Asked = 0; Asked < 10; ++Asked)
		{
			CHECK(Scene->FindGameCamera() == Camera);
			CHECK(Camera->MakeView().NearPlane == 0.1f);
			CHECK(Camera->FindReplacedValues() == ECameraViewReplacements::NearPlane);
		}
		CHECK(Capture.GetMessages().empty());
		Scene->EndPlay();
	}

	TEST_CASE("A scene played a second time warns again of what it warned of in the first game")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WCameraComponent* const Camera = AddCamera(*Scene.Get(), "Camera");
		AddCamera(*Scene.Get(), "Second");
		Camera->Exposure = 0.0f;

		for (int32 Game = 0; Game < 2; ++Game)
		{
			CAPTURE(Game);
			FScopedLogCapture Capture;
			Scene->BeginPlay();
			Scene->StepFrame();
			Scene->StepFrame();
			Scene->EndPlay();
			const std::vector<std::string> Warnings = GetSceneWarnings(Capture);
			REQUIRE(Warnings.size() == 2);
			CHECK(Warnings[0] ==
				"Entity 'Second', WCameraComponent 4: another camera comes before it in the scene, so "
				"the game is not seen through it.");
			CHECK(Warnings[1] ==
				"Entity 'Camera', WCameraComponent 2: its exposure 0 is not finite and above zero, so "
				"the game is seen with 1.");
		}
	}
}

TEST_SUITE("WScene game camera")
{
	TEST_CASE("Outside a game, and once the game has ended, a scene has no game camera")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WCameraComponent* const Camera = AddCamera(*Scene.Get(), "Camera");
		CHECK(Scene->FindGameCamera() == nullptr);
		Scene->BeginPlay();
		CHECK(Scene->FindGameCamera() == Camera);
		Scene->StepFrame();
		CHECK(Scene->FindGameCamera() == Camera);
		Scene->EndPlay();
		CHECK(Scene->FindGameCamera() == nullptr);

		// A game without a camera has none.
		Camera->Destroy();
		Scene->BeginPlay();
		CHECK(Scene->FindGameCamera() == nullptr);
		Scene->EndPlay();
	}

	TEST_CASE("The game camera is the first that has begun play, and a camera added in a tick is the game's from the "
			  "next frame")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		// An entity before the camera, which is given a camera of its own in the first frame.
		WEntity* const Early = Scene->CreateEntity("Early");
		REQUIRE(Early != nullptr);
		REQUIRE(Early->AddComponent<WTestPlayComponent>() != nullptr);
		WCameraComponent* const Later = AddCamera(*Scene.Get(), "Later");
		WCameraComponent* Added = nullptr;
		WCameraComponent* FoundInTick = nullptr;
		FTestComponentStats::Get().OnTick = [&Added, &FoundInTick](WTestComponent& Component)
		{
			if (Component.GetScene()->GetPlayedFrameCount() == 1)
			{
				Added = Component.GetOwner()->AddComponent<WCameraComponent>();
				FoundInTick = Component.GetScene()->FindGameCamera();
			}
		};

		FScopedLogCapture Capture;
		Scene->BeginPlay();
		CHECK(Scene->FindGameCamera() == Later);
		Scene->StepFrame();
		REQUIRE(Added != nullptr);
		// Added, and first in the order of the scene, but not begun until the next frame.
		CHECK(FoundInTick == Later);
		CHECK(Scene->FindGameCamera() == Later);
		CHECK(GetSceneWarnings(Capture).empty());

		Scene->StepFrame();
		CHECK(Scene->FindGameCamera() == Added);
		for (int32 Frame = 0; Frame < 10; ++Frame)
		{
			Scene->StepFrame();
		}
		const std::vector<std::string> Warnings = GetSceneWarnings(Capture);
		REQUIRE(Warnings.size() == 1);
		CHECK(Warnings[0] ==
			"Entity 'Later', WCameraComponent 4: another camera comes before it in the scene, so the "
			"game is not seen through it.");
		Scene->EndPlay();
	}

	TEST_CASE("A second camera that has begun play is warned of once in a game, at the end of BeginPlay")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WCameraComponent* const First = AddCamera(*Scene.Get(), "First");
		AddCamera(*Scene.Get(), "Second");
		AddCamera(*Scene.Get(), "Third");

		FScopedLogCapture Capture;
		Scene->BeginPlay();
		CHECK(Scene->FindGameCamera() == First);
		std::vector<std::string> Warnings = GetSceneWarnings(Capture);
		REQUIRE(Warnings.size() == 2);
		CHECK(Warnings[0] ==
			"Entity 'Second', WCameraComponent 4: another camera comes before it in the scene, so the "
			"game is not seen through it.");
		CHECK(Warnings[1] ==
			"Entity 'Third', WCameraComponent 6: another camera comes before it in the scene, so the "
			"game is not seen through it.");
		for (int32 Frame = 0; Frame < 10; ++Frame)
		{
			Scene->StepFrame();
		}
		CHECK(GetSceneWarnings(Capture).size() == 2);
		Scene->EndPlay();
	}

	TEST_CASE("The game camera that is destroyed gives way to the next at once, and the last to none")
	{
		const FScopedSceneTest SceneTest;
		const std::string SecondWarning = "Entity 'Second', WCameraComponent 6: another camera comes before it in the "
										  "scene, so the game is not seen through it.";
		{
			// Destroyed between frames.
			const FScopedTestScene Scene;
			WCameraComponent* const First = AddCamera(*Scene.Get(), "First");
			WCameraComponent* const Second = AddCamera(*Scene.Get(), "Second");
			REQUIRE(Scene->CreateEntity("Spacer") != nullptr);

			FScopedLogCapture Capture;
			Scene->BeginPlay();
			Scene->StepFrame();
			REQUIRE(Scene->FindGameCamera() == First);
			First->GetOwner()->Destroy();
			CHECK(Scene->FindGameCamera() == Second);
			Scene->StepFrame();
			CHECK(Scene->FindGameCamera() == Second);
			Second->GetOwner()->Destroy();
			CHECK(Scene->FindGameCamera() == nullptr);
			Scene->StepFrame();
			CHECK(Scene->FindGameCamera() == nullptr);
			Scene->EndPlay();
			CHECK(GetSceneWarnings(Capture) ==
				std::vector<std::string>{"Entity 'Second', WCameraComponent 4: another "
										 "camera comes before it in the scene, so the "
										 "game is not seen through it."});
		}
		{
			// Destroyed from a tick, by a component that ticks before both.
			const FScopedTestScene Scene;
			WEntity* const Early = Scene->CreateEntity("Early");
			REQUIRE(Early != nullptr);
			REQUIRE(Early->AddComponent<WTestPlayComponent>() != nullptr);
			WCameraComponent* const First = AddCamera(*Scene.Get(), "First");
			WCameraComponent* const Second = AddCamera(*Scene.Get(), "Second");
			const TWeakObjectPtr<WCameraComponent> WeakFirst(First);
			const TWeakObjectPtr<WCameraComponent> WeakSecond(Second);
			std::vector<WCameraComponent*> Found;
			FTestComponentStats::Get().OnTick = [&](WTestComponent& Component)
			{
				const int64 Frame = Component.GetScene()->GetPlayedFrameCount();
				WCameraComponent* const Doomed =
					Frame == 1 ? WeakFirst.Get() : (Frame == 3 ? WeakSecond.Get() : nullptr);
				if (Doomed != nullptr)
				{
					Doomed->GetOwner()->Destroy();
					Found.push_back(Component.GetScene()->FindGameCamera());
				}
			};

			FScopedLogCapture Capture;
			Scene->BeginPlay();
			Scene->StepFrame();
			CHECK(Scene->FindGameCamera() == Second);
			Scene->StepFrame();
			CHECK(Scene->FindGameCamera() == Second);
			Scene->StepFrame();
			CHECK(Scene->FindGameCamera() == nullptr);
			Scene->EndPlay();
			CHECK(Found == std::vector<WCameraComponent*>{Second, nullptr});
			CHECK(GetSceneWarnings(Capture) == std::vector<std::string>{SecondWarning});
		}
	}

	TEST_CASE("The scene's FindGameCamera is a pure function of the category Camera, which a script calls")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WCameraComponent* const Camera = AddCamera(*Scene.Get(), "Camera");
		const FFunction* const Function = WScene::StaticClass()->FindFunction("FindGameCamera");
		REQUIRE(Function != nullptr);
		CHECK(Function->GetCategory() == "Camera");
		CHECK(Function->HasAnyFlags(EFunctionFlags::BlueprintPure));
		CHECK(Function->HasAnyFlags(EFunctionFlags::Const));
		Scene->BeginPlay();
		TObjectPtr<WCameraComponent> Found;
		Function->Invoke(Scene.Get(), {}, &Found);
		CHECK(Found == Camera);
		Scene->EndPlay();

		// Its values are read and written by scripts.
		for (const std::string_view Name : {"VerticalFieldOfView", "NearPlane", "Exposure"})
		{
			CAPTURE(Name);
			const FProperty* const Property = WCameraComponent::StaticClass()->FindProperty(std::string(Name));
			REQUIRE(Property != nullptr);
			CHECK(Property->HasAnyFlags(EPropertyFlags::BlueprintReadWrite));
			CHECK(Property->GetCategory() == "Camera");
		}
	}
}
