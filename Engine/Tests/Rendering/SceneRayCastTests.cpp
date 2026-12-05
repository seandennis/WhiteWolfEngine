#include "Rendering/SceneRayCast.h"

#include "Math/Ray.h"
#include "Math/Transform.h"
#include "Rendering/MeshShapes.h"
#include "Rendering/SceneRayHit.h"
#include "Rendering/StaticMesh.h"
#include "Rendering/StaticMeshComponent.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/TestSceneObjects.h"

#include <doctest/doctest.h>

#include <initializer_list>
#include <optional>
#include <vector>

namespace
{
	/** Puts a cube of two metres into a scene, with its middle at a place, and returns the component that shows it. */
	WStaticMeshComponent* AddCube(WScene& Scene, const char* Name, const FVector& Location, WEntity* Parent = nullptr)
	{
		WEntity* const Entity = Scene.CreateEntity(Name, Parent);
		REQUIRE(Entity != nullptr);
		Entity->SetWorldLocation(Location);
		WStaticMeshComponent* const Component = Entity->AddComponent<WStaticMeshComponent>();
		REQUIRE(Component != nullptr);
		Component->Mesh = FMeshShapes::CreateBox(FVector3f(2.0f));
		return Component;
	}

	/** Returns the ray that begins at a point and goes along -Z, the way that a camera looks. */
	FRay MakeRayAhead(const FVector& Origin)
	{
		FRay Ray;
		Ray.Origin = Origin;
		Ray.Direction = FVector3f(0.0f, 0.0f, -1.0f);
		return Ray;
	}
}

TEST_SUITE("FSceneRayCast")
{
	TEST_CASE("A ray through a scene with nothing in it meets nothing")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;

		CHECK_FALSE(FSceneRayCast::FindFirstHit(*Scene.Get(), MakeRayAhead(FVector(0.0, 0.0, 10.0))).has_value());

		// Nor in a scene whose entities show nothing.
		Scene->CreateEntity("Empty");
		Scene->CreateEntity("Without A Mesh")->AddComponent<WStaticMeshComponent>();
		CHECK_FALSE(FSceneRayCast::FindFirstHit(*Scene.Get(), MakeRayAhead(FVector(0.0, 0.0, 10.0))).has_value());
	}

	TEST_CASE("A ray meets the mesh that is in its way, at its distance")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		const WStaticMeshComponent* const Crate = AddCube(*Scene.Get(), "Crate", FVector(5.0, 0.0, -20.0));
		AddCube(*Scene.Get(), "Elsewhere", FVector(-30.0, 0.0, -20.0));

		const std::optional<FSceneRayHit> Hit =
			FSceneRayCast::FindFirstHit(*Scene.Get(), MakeRayAhead(FVector(5.5, 0.5, 10.0)));

		REQUIRE(Hit.has_value());
		CHECK(Hit->Component == Crate);
		// The near side of the crate is a metre before its middle.
		CHECK(Hit->Distance == doctest::Approx(29.0));

		// Between the two, the ray meets neither.
		CHECK_FALSE(FSceneRayCast::FindFirstHit(*Scene.Get(), MakeRayAhead(FVector(-10.0, 0.0, 10.0))).has_value());
	}

	TEST_CASE("Of the meshes that a ray meets, the nearest is the one, whichever was made first")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		const WStaticMeshComponent* Nearest = nullptr;

		SUBCASE("The nearest was made last")
		{
			AddCube(*Scene.Get(), "Far", FVector(0.0, 0.0, -40.0));
			AddCube(*Scene.Get(), "Middle", FVector(0.0, 0.0, -20.0));
			Nearest = AddCube(*Scene.Get(), "Near", FVector(0.0, 0.0, -5.0));
		}
		SUBCASE("The nearest was made first")
		{
			Nearest = AddCube(*Scene.Get(), "Near", FVector(0.0, 0.0, -5.0));
			AddCube(*Scene.Get(), "Far", FVector(0.0, 0.0, -40.0));
			AddCube(*Scene.Get(), "Middle", FVector(0.0, 0.0, -20.0));
		}

		const std::optional<FSceneRayHit> Hit =
			FSceneRayCast::FindFirstHit(*Scene.Get(), MakeRayAhead(FVector(0.0, 0.0, 10.0)));

		REQUIRE(Hit.has_value());
		CHECK(Hit->Component == Nearest);
		CHECK(Hit->Distance == doctest::Approx(14.0));
	}

	TEST_CASE("A mesh behind where the ray begins is not in its way")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		AddCube(*Scene.Get(), "Behind", FVector(0.0, 0.0, 20.0));
		const WStaticMeshComponent* const Ahead = AddCube(*Scene.Get(), "Ahead", FVector(0.0, 0.0, -20.0));

		const std::optional<FSceneRayHit> Hit =
			FSceneRayCast::FindFirstHit(*Scene.Get(), MakeRayAhead(FVector(0.0, 0.0, 10.0)));

		REQUIRE(Hit.has_value());
		CHECK(Hit->Component == Ahead);
	}

	TEST_CASE("A ray goes through what is not visible, and meets what is behind it")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WStaticMeshComponent* const Hidden = AddCube(*Scene.Get(), "Hidden", FVector(0.0, 0.0, -5.0));
		const WStaticMeshComponent* const Shown = AddCube(*Scene.Get(), "Shown", FVector(0.0, 0.0, -20.0));
		Hidden->bVisible = false;

		const std::optional<FSceneRayHit> Hit =
			FSceneRayCast::FindFirstHit(*Scene.Get(), MakeRayAhead(FVector(0.0, 0.0, 10.0)));

		REQUIRE(Hit.has_value());
		CHECK(Hit->Component == Shown);
		CHECK(Hit->Distance == doctest::Approx(29.0));
	}

	TEST_CASE("A ray goes through hidden entities, with everything below them, and an unknown identifier hides nothing")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WEntity* const Cart = Scene->CreateEntity("Cart");
		REQUIRE(Cart != nullptr);
		const WStaticMeshComponent* const Near = AddCube(*Scene.Get(), "Near", FVector(0.0, 0.0, -5.0));
		const WStaticMeshComponent* const Load = AddCube(*Scene.Get(), "Load", FVector(0.0, 0.0, -20.0), Cart);
		const WStaticMeshComponent* const Far = AddCube(*Scene.Get(), "Far", FVector(0.0, 0.0, -40.0));
		const FRay Ray = MakeRayAhead(FVector(0.0, 0.0, 10.0));

		const std::vector<int64> NearHidden = {Near->GetOwner()->GetId()};
		const std::optional<FSceneRayHit> PastNear = FSceneRayCast::FindFirstHit(*Scene.Get(), Ray, NearHidden);
		REQUIRE(PastNear.has_value());
		CHECK(PastNear->Component == Load);

		// The cart shows nothing itself: hiding it hides its load.
		const std::vector<int64> NearAndCartHidden = {Near->GetOwner()->GetId(), Cart->GetId()};
		const std::optional<FSceneRayHit> PastCart = FSceneRayCast::FindFirstHit(*Scene.Get(), Ray, NearAndCartHidden);
		REQUIRE(PastCart.has_value());
		CHECK(PastCart->Component == Far);

		const std::vector<int64> NothingHidden = {123456789};
		const std::optional<FSceneRayHit> First = FSceneRayCast::FindFirstHit(*Scene.Get(), Ray, NothingHidden);
		REQUIRE(First.has_value());
		CHECK(First->Component == Near);
	}

	TEST_CASE(
		"A ray goes through an entity hidden below another and all below it, and meets what is above and beside it")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		// The door, the handle and the knob are each below the one before, and nearer to where the ray begins. The
		// porch and the window are on the house beside the door, the one made before the door and the other after it.
		const WStaticMeshComponent* const House = AddCube(*Scene.Get(), "House", FVector(0.0, 0.0, -40.0));
		const WStaticMeshComponent* const Porch =
			AddCube(*Scene.Get(), "Porch", FVector(0.0, 0.0, -35.0), House->GetOwner());
		const WStaticMeshComponent* const Door =
			AddCube(*Scene.Get(), "Door", FVector(0.0, 0.0, -20.0), House->GetOwner());
		const WStaticMeshComponent* const Handle =
			AddCube(*Scene.Get(), "Handle", FVector(0.0, 0.0, -5.0), Door->GetOwner());
		const WStaticMeshComponent* const Knob =
			AddCube(*Scene.Get(), "Knob", FVector(0.0, 0.0, 0.0), Handle->GetOwner());
		const WStaticMeshComponent* const Window =
			AddCube(*Scene.Get(), "Window", FVector(0.0, 0.0, -30.0), House->GetOwner());
		const FRay Ray = MakeRayAhead(FVector(0.0, 0.0, 10.0));
		const auto FindPast = [&Scene, &Ray](std::initializer_list<const WStaticMeshComponent*> Hidden)
		{
			std::vector<int64> HiddenEntities;
			for (const WStaticMeshComponent* const Component : Hidden)
			{
				HiddenEntities.push_back(Component->GetOwner()->GetId());
			}
			const std::optional<FSceneRayHit> Hit = FSceneRayCast::FindFirstHit(*Scene.Get(), Ray, HiddenEntities);
			REQUIRE(Hit.has_value());
			return *Hit;
		};
		REQUIRE(FindPast({}).Component == Knob);

		// What is hidden at the end of a branch leaves the rest of the branch.
		CHECK(FindPast({Knob}).Component == Handle);
		// The handle takes the knob below it along, and leaves the door that it is on.
		CHECK(FindPast({Handle}).Component == Door);
		// The door is no root, and the knob is two below it. What is beside the door on the house is still met: the
		// window, which comes after the door among what is on the house, and behind it the porch, which comes before.
		CHECK(FindPast({Door}).Component == Window);
		CHECK(FindPast({Door}).Distance == doctest::Approx(39.0));
		CHECK(FindPast({Door, Window}).Component == Porch);
		// And behind all that is on it, the house itself.
		CHECK(FindPast({Door, Window, Porch}).Component == House);
		CHECK(FindPast({Door, Window, Porch}).Distance == doctest::Approx(49.0));
	}

	TEST_CASE("The meshes of entities below others are met where their parents put them")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WEntity* const Cart = Scene->CreateEntity("Cart");
		REQUIRE(Cart != nullptr);
		const WStaticMeshComponent* const Load = AddCube(*Scene.Get(), "Load", FVector(0.0, 0.0, 0.0), Cart);

		// The cart goes somewhere, and takes its load with it.
		Cart->SetWorldLocation(FVector(100.0, 50.0, -20.0));

		CHECK_FALSE(FSceneRayCast::FindFirstHit(*Scene.Get(), MakeRayAhead(FVector(0.0, 0.0, 10.0))).has_value());
		const std::optional<FSceneRayHit> Hit =
			FSceneRayCast::FindFirstHit(*Scene.Get(), MakeRayAhead(FVector(100.0, 50.0, 10.0)));
		REQUIRE(Hit.has_value());
		CHECK(Hit->Component == Load);
		CHECK(Hit->Distance == doctest::Approx(29.0));
	}

	TEST_CASE("What a ray meets says which way the surface faces there: towards where the ray comes from")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		AddCube(*Scene.Get(), "Crate", FVector(0.0, 0.0, -20.0));

		// From in front, the side of the crate that faces +Z; from its right, the one that faces +X.
		const std::optional<FSceneRayHit> FromFront =
			FSceneRayCast::FindFirstHit(*Scene.Get(), MakeRayAhead(FVector(0.5, 0.5, 10.0)));
		FRay FromRight;
		FromRight.Origin = FVector(10.0, 0.5, -20.5);
		FromRight.Direction = FVector3f(-1.0f, 0.0f, 0.0f);
		const std::optional<FSceneRayHit> FromSide = FSceneRayCast::FindFirstHit(*Scene.Get(), FromRight);

		REQUIRE(FromFront.has_value());
		CHECK(FromFront->Normal == FVector3f(0.0f, 0.0f, 1.0f));
		REQUIRE(FromSide.has_value());
		CHECK(FromSide->Normal == FVector3f(1.0f, 0.0f, 0.0f));
	}

	TEST_CASE("An entity with several meshes is met at the nearest of them")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WEntity* const Entity = Scene->CreateEntity("Tower");
		REQUIRE(Entity != nullptr);
		WStaticMeshComponent* const Small = Entity->AddComponent<WStaticMeshComponent>();
		WStaticMeshComponent* const Large = Entity->AddComponent<WStaticMeshComponent>();
		Small->Mesh = FMeshShapes::CreateBox(FVector3f(2.0f));
		Large->Mesh = FMeshShapes::CreateBox(FVector3f(6.0f));

		const std::optional<FSceneRayHit> Hit =
			FSceneRayCast::FindFirstHit(*Scene.Get(), MakeRayAhead(FVector(0.0, 0.0, 10.0)));

		// The side of the large box hides the small one inside it.
		REQUIRE(Hit.has_value());
		CHECK(Hit->Component == Large);
		CHECK(Hit->Distance == doctest::Approx(7.0));
	}
}
