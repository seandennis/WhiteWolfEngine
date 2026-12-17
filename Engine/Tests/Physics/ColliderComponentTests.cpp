#include "Physics/ColliderComponent.h"

#include "Assets/AssetManager.h"
#include "Object/Class.h"
#include "Object/ObjectGlobals.h"
#include "Physics/BoxColliderComponent.h"
#include "Physics/CapsuleColliderComponent.h"
#include "Physics/MeshColliderComponent.h"
#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsShapeKind.h"
#include "Physics/SphereColliderComponent.h"
#include "Reflection/Property.h"
#include "Reflection/PropertyFlags.h"
#include "Rendering/StaticMesh.h"
#include "Rendering/StaticMeshVertex.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "Scene/TestSceneObjects.h"

#include <doctest/doctest.h>

#include <cstddef>
#include <initializer_list>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace
{
	/** Returns the shape that a collider makes at a scale, and fails the test with its problem if it makes none. */
	FPhysicsShape MakeShapeOf(const WColliderComponent& Collider, const FVector3f& Scale)
	{
		std::string Problem;
		const std::optional<FPhysicsShape> Shape = Collider.MakeShape(Scale, Problem);
		REQUIRE_MESSAGE(Shape.has_value(), Problem);
		CHECK(Problem.empty());
		return *Shape;
	}

	/** Returns a new mesh of one triangle, with its corners at (1, 0, 0), (0, 2, 0) and (0, 0, 3). */
	WStaticMesh* MakeTriangleMesh()
	{
		WStaticMesh* const Mesh = NewObject<WStaticMesh>();
		const FVector3f Normal = FVector3f(6.0f, 3.0f, 2.0f) / 7.0f;
		std::string Error;
		REQUIRE_MESSAGE(Mesh->SetGeometry({FStaticMeshVertex(FVector3f(1.0f, 0.0f, 0.0f), Normal),
											  FStaticMeshVertex(FVector3f(0.0f, 2.0f, 0.0f), Normal),
											  FStaticMeshVertex(FVector3f(0.0f, 0.0f, 3.0f), Normal)},
							{0, 1, 2},
							Error),
			Error);
		return Mesh;
	}

	/** Returns a new mesh with corners at these places and triangles of these indices, all facing +Z. */
	WStaticMesh* MakeMesh(std::initializer_list<FVector3f> Corners, std::vector<uint32> Indices)
	{
		WStaticMesh* const Mesh = NewObject<WStaticMesh>();
		std::vector<FStaticMeshVertex> Vertices;
		for (const FVector3f& Corner : Corners)
		{
			Vertices.emplace_back(Corner, FVector3f(0.0f, 0.0f, 1.0f));
		}
		std::string Error;
		REQUIRE_MESSAGE(Mesh->SetGeometry(std::move(Vertices), std::move(Indices), Error), Error);
		return Mesh;
	}
}

TEST_SUITE("WColliderComponent")
{
	TEST_CASE("A collider is of one of four kinds: the class of all of them is abstract")
	{
		CHECK(WColliderComponent::StaticClass()->IsAbstract());
		for (const WClass* const Class : {WBoxColliderComponent::StaticClass(),
				 WSphereColliderComponent::StaticClass(),
				 WCapsuleColliderComponent::StaticClass(),
				 WMeshColliderComponent::StaticClass()})
		{
			CAPTURE(Class->GetName());
			CHECK(Class->IsChildOf(WColliderComponent::StaticClass()));
			CHECK_FALSE(Class->IsAbstract());
		}
	}

	TEST_CASE("A new collider of each kind holds lightly, does not bounce, is no trigger and is half a metre in size")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WEntity* const Entity = Scene->CreateEntity("Crate");

		const WBoxColliderComponent* const Box = Entity->AddComponent<WBoxColliderComponent>();
		const WSphereColliderComponent* const Sphere = Entity->AddComponent<WSphereColliderComponent>();
		const WCapsuleColliderComponent* const Capsule = Entity->AddComponent<WCapsuleColliderComponent>();
		const WMeshColliderComponent* const Mesh = Entity->AddComponent<WMeshColliderComponent>();

		REQUIRE(Box != nullptr);
		REQUIRE(Sphere != nullptr);
		REQUIRE(Capsule != nullptr);
		REQUIRE(Mesh != nullptr);
		for (const WColliderComponent* const Collider :
			std::vector<const WColliderComponent*>{Box, Sphere, Capsule, Mesh})
		{
			CAPTURE(Collider->GetClass()->GetName());
			CHECK(Collider->Friction == 0.5f);
			CHECK(Collider->Restitution == 0.0f);
			CHECK_FALSE(Collider->bIsTrigger);
			CHECK(Collider->Offset == FVector3f(0.0f));
		}
		CHECK(Box->HalfExtents == FVector3f(0.5f));
		CHECK(Sphere->Radius == 0.5f);
		CHECK(Capsule->Radius == 0.5f);
		CHECK(Capsule->Height == 1.0f);
		CHECK(Mesh->Mesh.Get() == nullptr);
	}

	TEST_CASE("Every kind of collider is saved and loaded with its scene, a mesh collider's mesh by its asset path")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WEntity* const Entity = Scene->CreateEntity("Crate");
		WBoxColliderComponent* const Box = Entity->AddComponent<WBoxColliderComponent>();
		Box->Friction = 0.25f;
		Box->Restitution = 0.75f;
		Box->bIsTrigger = true;
		Box->Offset = FVector3f(1.0f, -2.0f, 3.0f);
		Box->HalfExtents = FVector3f(0.25f, 1.5f, 4.0f);
		WSphereColliderComponent* const Sphere = Entity->AddComponent<WSphereColliderComponent>();
		Sphere->Radius = 2.5f;
		WCapsuleColliderComponent* const Capsule = Entity->AddComponent<WCapsuleColliderComponent>();
		Capsule->Radius = 0.3f;
		Capsule->Height = 1.8f;
		WMeshColliderComponent* const Mesh = Entity->AddComponent<WMeshColliderComponent>();
		std::string Error;
		Mesh->Mesh = FAssetManager::Load<WStaticMesh>(FAssetManager::CubeShape, Error);
		REQUIRE_MESSAGE(Mesh->Mesh.Get() != nullptr, Error);

		WScene* const Loaded = FSceneSerializer::LoadFromText(FSceneSerializer::SaveToText(*Scene.Get()), Error);

		INFO("Error: ", Error);
		REQUIRE(Loaded != nullptr);
		REQUIRE(Loaded->GetRootEntities().size() == 1);
		const WEntity* const LoadedEntity = Loaded->GetRootEntities().front();
		const WBoxColliderComponent* const LoadedBox = LoadedEntity->FindComponent<WBoxColliderComponent>();
		REQUIRE(LoadedBox != nullptr);
		CHECK(LoadedBox->Friction == 0.25f);
		CHECK(LoadedBox->Restitution == 0.75f);
		CHECK(LoadedBox->bIsTrigger);
		CHECK(LoadedBox->Offset == FVector3f(1.0f, -2.0f, 3.0f));
		CHECK(LoadedBox->HalfExtents == FVector3f(0.25f, 1.5f, 4.0f));
		const WSphereColliderComponent* const LoadedSphere = LoadedEntity->FindComponent<WSphereColliderComponent>();
		REQUIRE(LoadedSphere != nullptr);
		CHECK(LoadedSphere->Radius == 2.5f);
		const WCapsuleColliderComponent* const LoadedCapsule = LoadedEntity->FindComponent<WCapsuleColliderComponent>();
		REQUIRE(LoadedCapsule != nullptr);
		CHECK(LoadedCapsule->Radius == 0.3f);
		CHECK(LoadedCapsule->Height == 1.8f);
		const WMeshColliderComponent* const LoadedMesh = LoadedEntity->FindComponent<WMeshColliderComponent>();
		REQUIRE(LoadedMesh != nullptr);
		CHECK(LoadedMesh->Mesh.Get() == Mesh->Mesh.Get());
	}

	TEST_CASE("The values of colliders are physics that scripts read and do not write")
	{
		const std::vector<std::vector<std::string>> OwnNames = {{"Friction", "Restitution", "bIsTrigger", "Offset"},
			{"HalfExtents"},
			{"Radius"},
			{"Radius", "Height"},
			{"Mesh"}};
		const std::vector<const WClass*> Classes = {WColliderComponent::StaticClass(),
			WBoxColliderComponent::StaticClass(),
			WSphereColliderComponent::StaticClass(),
			WCapsuleColliderComponent::StaticClass(),
			WMeshColliderComponent::StaticClass()};

		for (std::size_t Index = 0; Index < Classes.size(); ++Index)
		{
			CAPTURE(Classes[Index]->GetName());
			const std::vector<std::unique_ptr<FProperty>>& Properties = Classes[Index]->GetOwnProperties();
			REQUIRE(Properties.size() == OwnNames[Index].size());
			for (std::size_t PropertyIndex = 0; PropertyIndex < Properties.size(); ++PropertyIndex)
			{
				const FProperty& Property = *Properties[PropertyIndex];
				CAPTURE(Property.GetName());
				CHECK(Property.GetName() == OwnNames[Index][PropertyIndex]);
				CHECK(Property.GetCategory() == "Physics");
				CHECK(Property.HasAnyFlags(EPropertyFlags::BlueprintReadOnly));
				CHECK_FALSE(Property.HasAnyFlags(EPropertyFlags::BlueprintReadWrite | EPropertyFlags::Transient));
			}
		}
	}

	TEST_CASE("A collider's shape has its friction, restitution and trigger, and its offset stretched by the scale")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WSphereColliderComponent* const Sphere = Scene->CreateEntity("Ball")->AddComponent<WSphereColliderComponent>();
		Sphere->Friction = 0.25f;
		Sphere->Restitution = 1.0f;
		Sphere->bIsTrigger = true;
		Sphere->Offset = FVector3f(1.0f, 2.0f, -3.0f);

		// A scale below zero mirrors the offset, so that the shape is where the mirrored mesh is drawn.
		const FPhysicsShape Shape = MakeShapeOf(*Sphere, FVector3f(-2.0f, 0.5f, 1.0f));

		CHECK(Shape.Kind == EPhysicsShapeKind::Sphere);
		CHECK(Shape.Friction == 0.25f);
		CHECK(Shape.Restitution == 1.0f);
		CHECK(Shape.bIsTrigger);
		CHECK(Shape.Offset == FVector3f(-2.0f, 1.0f, -3.0f));
	}

	TEST_CASE("A collider's friction below zero is taken as zero, and its restitution as the nearer of 0 and 1")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WBoxColliderComponent* const Box = Scene->CreateEntity("Floor")->AddComponent<WBoxColliderComponent>();
		float ExpectedFriction = 0.0f;
		float ExpectedRestitution = 0.0f;
		SUBCASE("Friction below zero")
		{
			Box->Friction = -0.5f;
			Box->Restitution = 0.75f;
			ExpectedRestitution = 0.75f;
		}
		SUBCASE("Restitution above 1, and friction far above 1, which a surface can have")
		{
			Box->Friction = 3.0f;
			Box->Restitution = 1.5f;
			ExpectedFriction = 3.0f;
			ExpectedRestitution = 1.0f;
		}
		SUBCASE("Restitution below zero")
		{
			Box->Friction = 0.0f;
			Box->Restitution = -0.25f;
		}

		const FPhysicsShape Shape = MakeShapeOf(*Box, FVector3f(1.0f));

		CHECK(Shape.Friction == ExpectedFriction);
		CHECK(Shape.Restitution == ExpectedRestitution);
		CHECK(Shape.HalfExtents == FVector3f(0.5f));
	}

	TEST_CASE("A box is stretched along each axis by the size of the scale along that axis")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WBoxColliderComponent* const Box = Scene->CreateEntity("Crate")->AddComponent<WBoxColliderComponent>();
		Box->HalfExtents = FVector3f(0.5f, 1.0f, 2.0f);

		const FPhysicsShape Shape = MakeShapeOf(*Box, FVector3f(2.0f, -3.0f, 0.5f));

		CHECK(Shape.Kind == EPhysicsShapeKind::Box);
		CHECK(Shape.HalfExtents == FVector3f(1.0f, 3.0f, 1.0f));
		CHECK(Shape.Friction == 0.5f);
		CHECK(Shape.Restitution == 0.0f);
		CHECK_FALSE(Shape.bIsTrigger);
		CHECK(Shape.Offset == FVector3f(0.0f));
	}

	TEST_CASE("A ball stays round, as large as the largest size of the scale makes it")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		const WSphereColliderComponent* const Sphere =
			Scene->CreateEntity("Ball")->AddComponent<WSphereColliderComponent>();

		const FPhysicsShape Shape = MakeShapeOf(*Sphere, FVector3f(1.0f, -4.0f, 2.0f));

		CHECK(Shape.Kind == EPhysicsShapeKind::Sphere);
		CHECK(Shape.Radius == 2.0f);
	}

	TEST_CASE("A capsule's radius goes by the larger size of the scale along X and Z, and its height by Y")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		const WCapsuleColliderComponent* const Capsule =
			Scene->CreateEntity("Figure")->AddComponent<WCapsuleColliderComponent>();

		const FPhysicsShape Shape = MakeShapeOf(*Capsule, FVector3f(2.0f, 5.0f, -3.0f));

		CHECK(Shape.Kind == EPhysicsShapeKind::Capsule);
		CHECK(Shape.Radius == 1.5f);
		CHECK(Shape.Height == 5.0f);
	}

	TEST_CASE("A mesh is stretched and mirrored by the scale, and a mirror image turns the corners of its triangles")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WMeshColliderComponent* const Collider = Scene->CreateEntity("Ground")->AddComponent<WMeshColliderComponent>();
		Collider->Mesh = MakeTriangleMesh();
		FVector3f Scale(1.0f);
		std::vector<uint32> Indices;
		SUBCASE("Stretched")
		{
			Scale = FVector3f(2.0f, 3.0f, 0.5f);
			Indices = {0, 1, 2};
		}
		SUBCASE("Mirrored along one axis")
		{
			Scale = FVector3f(-2.0f, 3.0f, 0.5f);
			Indices = {0, 2, 1};
		}
		SUBCASE("Turned half around by two axes below zero, which is no mirror")
		{
			Scale = FVector3f(-2.0f, -3.0f, 0.5f);
			Indices = {0, 1, 2};
		}
		SUBCASE("Mirrored by all three axes below zero")
		{
			Scale = FVector3f(-2.0f, -3.0f, -0.5f);
			Indices = {0, 2, 1};
		}

		const FPhysicsShape Shape = MakeShapeOf(*Collider, Scale);

		CHECK(Shape.Kind == EPhysicsShapeKind::Mesh);
		const std::vector<FVector3f> Vertices = {FVector3f(Scale.x, 0.0f, 0.0f),
			FVector3f(0.0f, 2.0f * Scale.y, 0.0f),
			FVector3f(0.0f, 0.0f, 3.0f * Scale.z)};
		CHECK(Shape.Vertices == Vertices);
		CHECK(Shape.Indices == Indices);
	}

	TEST_CASE("A mesh leaves out its triangles that have no area, which name a corner twice or lie in one line")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WMeshColliderComponent* const Collider = Scene->CreateEntity("Ground")->AddComponent<WMeshColliderComponent>();
		// The second triangle names a corner twice, the third has its corners along X, and the fifth has two corners of
		// different indices in one place. The last is a sliver nearly six kilometres long of half a square metre, which
		// single precision would round to none: 4097 * 4097 - 4096 * 4098 is 1.
		Collider->Mesh = MakeMesh({FVector3f(0.0f, 0.0f, 0.0f),
									  FVector3f(1.0f, 0.0f, 0.0f),
									  FVector3f(0.0f, 1.0f, 0.0f),
									  FVector3f(2.0f, 0.0f, 0.0f),
									  FVector3f(0.0f, 0.0f, 1.0f),
									  FVector3f(0.0f, 1.0f, 0.0f),
									  FVector3f(4097.0f, 4096.0f, 0.0f),
									  FVector3f(4098.0f, 4097.0f, 0.0f)},
			{0, 1, 2, 1, 1, 2, 0, 1, 3, 0, 2, 4, 0, 2, 5, 0, 6, 7});
		FVector3f Scale(1.0f);
		std::vector<uint32> Indices;
		SUBCASE("As it is")
		{
			Indices = {0, 1, 2, 0, 2, 4, 0, 6, 7};
		}
		SUBCASE("Mirrored")
		{
			Scale = FVector3f(1.0f, 1.0f, -1.0f);
			Indices = {0, 2, 1, 0, 4, 2, 0, 7, 6};
		}

		const FPhysicsShape Shape = MakeShapeOf(*Collider, Scale);

		CHECK(Shape.Indices == Indices);
		CHECK(Shape.Vertices.size() == 8);
	}

	TEST_CASE("A collider makes no shape where a value or the scale is not what it has to be, and says why")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WEntity* const Entity = Scene->CreateEntity("Crate");
		WBoxColliderComponent* const Box = Entity->AddComponent<WBoxColliderComponent>();
		WSphereColliderComponent* const Sphere = Entity->AddComponent<WSphereColliderComponent>();
		WCapsuleColliderComponent* const Capsule = Entity->AddComponent<WCapsuleColliderComponent>();
		WMeshColliderComponent* const Mesh = Entity->AddComponent<WMeshColliderComponent>();
		const float Infinity = std::numeric_limits<float>::infinity();
		const float NotANumber = std::numeric_limits<float>::quiet_NaN();
		const WColliderComponent* Collider = Box;
		FVector3f Scale(1.0f);
		std::string ExpectedProblem;

		SUBCASE("A scale that is not finite")
		{
			Scale = FVector3f(Infinity, 1.0f, 1.0f);
			ExpectedProblem = "the scale of its entity, (inf, 1, 1), is not finite";
		}
		SUBCASE("A scale that is not a number")
		{
			Collider = Sphere;
			Scale = FVector3f(1.0f, NotANumber, 1.0f);
			ExpectedProblem = "the scale of its entity, (1, nan, 1), is not finite";
		}
		SUBCASE("Friction that is not finite")
		{
			Box->Friction = Infinity;
			ExpectedProblem = "its friction is inf, and has to be finite";
		}
		SUBCASE("Friction that is not a number")
		{
			Box->Friction = NotANumber;
			ExpectedProblem = "its friction is nan, and has to be finite";
		}
		SUBCASE("Restitution that is not finite")
		{
			Box->Restitution = -Infinity;
			ExpectedProblem = "its restitution is -inf, and has to be finite";
		}
		SUBCASE("Restitution that is not a number")
		{
			Box->Restitution = NotANumber;
			ExpectedProblem = "its restitution is nan, and has to be finite";
		}
		SUBCASE("An offset that the scale makes too large to hold")
		{
			Box->Offset = FVector3f(1e30f, 0.0f, 0.0f);
			Scale = FVector3f(1e30f, 1.0f, 1.0f);
			ExpectedProblem = "its offset at the scale of its entity is (inf, 0, 0), and has to be finite";
		}
		SUBCASE("A box that the scale flattens")
		{
			Scale = FVector3f(1.0f, 0.0f, 1.0f);
			ExpectedProblem = "its half extents at the scale of its entity are (0.5, 0, 0.5), and each has to be "
							  "finite and above zero";
		}
		SUBCASE("A box with a half extent below zero")
		{
			Box->HalfExtents = FVector3f(-1.0f, 0.5f, 0.5f);
			ExpectedProblem = "its half extents at the scale of its entity are (-1, 0.5, 0.5), and each has to be "
							  "finite and above zero";
		}
		SUBCASE("A ball without a radius")
		{
			Collider = Sphere;
			Sphere->Radius = 0.0f;
			ExpectedProblem = "its radius at the scale of its entity is 0, and has to be finite and above zero";
		}
		SUBCASE("A ball that the scale makes too large to hold")
		{
			Collider = Sphere;
			Sphere->Radius = 1e30f;
			Scale = FVector3f(1.0f, 1e30f, 1.0f);
			ExpectedProblem = "its radius at the scale of its entity is inf, and has to be finite and above zero";
		}
		SUBCASE("A capsule whose radius the scale takes away")
		{
			Collider = Capsule;
			Scale = FVector3f(0.0f, 1.0f, 0.0f);
			ExpectedProblem = "its radius at the scale of its entity is 0, and has to be finite and above zero";
		}
		SUBCASE("A capsule whose height the scale takes away")
		{
			Collider = Capsule;
			Scale = FVector3f(1.0f, 0.0f, 1.0f);
			ExpectedProblem = "its height at the scale of its entity is 0, and has to be finite and above zero";
		}
		SUBCASE("A capsule with a height below zero")
		{
			Collider = Capsule;
			Capsule->Height = -1.0f;
			ExpectedProblem = "its height at the scale of its entity is -1, and has to be finite and above zero";
		}
		SUBCASE("A mesh collider without a mesh")
		{
			Collider = Mesh;
			ExpectedProblem = "it has no mesh with triangles";
		}
		SUBCASE("A mesh collider whose mesh has no geometry")
		{
			Collider = Mesh;
			Mesh->Mesh = NewObject<WStaticMesh>();
			ExpectedProblem = "it has no mesh with triangles";
		}
		SUBCASE("A mesh that the scale flattens")
		{
			Collider = Mesh;
			Mesh->Mesh = MakeTriangleMesh();
			Scale = FVector3f(1.0f, 1.0f, 0.0f);
			ExpectedProblem = "the scale of its entity, (1, 1, 0), is zero along an axis, which flattens its mesh";
		}
		SUBCASE("A mesh that the scale makes too large to hold")
		{
			Collider = Mesh;
			Mesh->Mesh = MakeTriangleMesh();
			Scale = FVector3f(1.0f, 1.0f, 2e38f);
			ExpectedProblem = "its mesh at the scale of its entity, (1, 1, 2e+38), has a corner that is not finite";
		}
		SUBCASE("A mesh whose triangles have no area")
		{
			Collider = Mesh;
			Mesh->Mesh = MakeMesh(
				{FVector3f(0.0f), FVector3f(1.0f, 1.0f, 1.0f), FVector3f(2.0f, 2.0f, 2.0f)}, {0, 1, 2, 2, 0, 2});
			ExpectedProblem =
				"no triangle of its mesh has an area: each names a corner twice or has its corners in one "
				"line";
		}

		std::string Problem;
		CHECK_FALSE(Collider->MakeShape(Scale, Problem).has_value());
		CHECK(Problem == ExpectedProblem);
	}
}
