#pragma once

#include "CoreMinimal.h"

#include "Audio/AudioListenerComponent.h"
#include "Audio/AudioSourceComponent.h"
#include "Audio/Sound.h"
#include "Math/Color.h"
#include "Math/LinearColor.h"
#include "Object/ObjectGlobals.h"
#include "Physics/BodyMotion.h"
#include "Physics/BoxColliderComponent.h"
#include "Physics/CapsuleColliderComponent.h"
#include "Physics/MeshColliderComponent.h"
#include "Physics/RigidBodyComponent.h"
#include "Physics/SphereColliderComponent.h"
#include "Rendering/CameraView.h"
#include "Rendering/DirectionalLightComponent.h"
#include "Rendering/EnvironmentMap.h"
#include "Rendering/HdrImage.h"
#include "Rendering/Image.h"
#include "Rendering/Material.h"
#include "Rendering/MeshShapes.h"
#include "Rendering/PointLightComponent.h"
#include "Rendering/SkyLightComponent.h"
#include "Rendering/StaticMesh.h"
#include "Rendering/StaticMeshComponent.h"
#include "Rendering/TestSceneRendering.h"
#include "Rendering/Texture.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The renderer's test scene: a small set that uses everything the renderer can do, drawn in tests and compared
// with a reference image. A floor with a checkerboard texture carries three spheres (red plastic, gold, rough
// blue), a box with a coloured texture, a box with a grooved normal texture and a small glowing sphere with a
// lamp above it. A low sun shines from the right and lays the shadow of each thing across the floor beside it. A
// sky lights the whole from all around: it fills the shadows, is mirrored in the gold sphere, shows behind the
// scene, and is dimmed by ambient occlusion where the things stand on the floor.
//
// It holds the physics components too, which draw nothing (D-122): the floor is a static rigid body with a mesh
// collider of its plane, the painted box a kinematic one with a box collider, and the red plastic sphere and the
// grooved box are dynamic ones with a sphere and a capsule collider. A game that the tests play in it is given the
// tests' recording physics, which leaves every body where it was put, so that the picture stays the same.
//
// It holds the audio components too, which draw nothing either (D-129): the glowing sphere hums a tone that loops,
// and the scene is heard from where the camera sees it, by an audio listener on an entity of its own.
//
// Everything is placed relative to an origin, at offsets that are multiples of an eighth of a metre. Double
// precision represents those exactly even ten billion kilometres from the world origin, so the scene is the same
// scene wherever it is built.

/** The size of the pictures taken of the test scene. */
inline constexpr int32 RendererTestSceneWidth = 320;
inline constexpr int32 RendererTestSceneHeight = 180;

/** A texture of the given picture, which a test expects to be valid. */
inline WTexture* MakeTestSceneTexture(const FImage& Image, ETextureColorSpace ColorSpace)
{
	WTexture* const Texture = NewObject<WTexture>();
	std::string Error;
	REQUIRE(Texture->SetImage(Image, ColorSpace, Error));
	return Texture;
}

/** A checkerboard of light and dark grey squares, eight squares a side. */
inline FImage MakeTestSceneCheckerboard()
{
	constexpr int32 Size = 64;
	constexpr int32 SquareSize = 8;
	FImage Image(Size, Size);
	for (int32 Y = 0; Y < Size; ++Y)
	{
		for (int32 X = 0; X < Size; ++X)
		{
			const bool bIsLight = (X / SquareSize + Y / SquareSize) % 2 == 0;
			Image.SetPixel(X, Y, bIsLight ? FColor(200, 200, 200) : FColor(90, 90, 90));
		}
	}
	return Image;
}

/** A picture whose four quarters are red, green, blue and white. */
inline FImage MakeTestSceneQuarters()
{
	constexpr int32 Size = 32;
	FImage Image(Size, Size);
	for (int32 Y = 0; Y < Size; ++Y)
	{
		for (int32 X = 0; X < Size; ++X)
		{
			const bool bIsLeft = X < Size / 2;
			Image.SetPixel(X, Y, Y < Size / 2 ? (bIsLeft ? Red : Green) : (bIsLeft ? Blue : White));
		}
	}
	return Image;
}

/** A normal texture of vertical grooves: stripes that lean left and right in turn. */
inline FImage MakeTestSceneGrooves()
{
	constexpr int32 Size = 32;
	constexpr int32 StripeWidth = 4;
	FImage Image(Size, Size);
	for (int32 Y = 0; Y < Size; ++Y)
	{
		for (int32 X = 0; X < Size; ++X)
		{
			const bool bLeansRight = (X / StripeWidth) % 2 == 0;
			Image.SetPixel(X, Y, bLeansRight ? FColor(204, 128, 230) : FColor(51, 128, 230));
		}
	}
	return Image;
}

/**
 * The surroundings of the test scene: a sky that is deep blue overhead and pale at the horizon, above a ground of
 * warm grey. The colours change smoothly with height and not at all with direction, so the picture has no sharp
 * edge for two graphics cards to draw differently. The sky is bright enough to light what the sun does not reach,
 * and dim enough for the sun's shadows to stay clearly darker than the floor around them.
 */
inline FHdrImage MakeTestSceneSky()
{
	constexpr int32 Width = 64;
	constexpr int32 Height = 32;
	const FVector3f Zenith(0.08f, 0.18f, 0.44f);
	const FVector3f Horizon(0.44f, 0.50f, 0.56f);
	const FVector3f Ground(0.13f, 0.11f, 0.10f);

	FHdrImage Image(Width, Height);
	for (int32 Y = 0; Y < Height; ++Y)
	{
		// The rows run from straight up, at the top, to straight down. How far up a row looks, from 1 to -1:
		const float Elevation =
			std::numbers::pi_v<float> * (0.5f - (static_cast<float>(Y) + 0.5f) / static_cast<float>(Height));
		const float Up = std::sin(Elevation);

		// The sky pales towards the horizon, and the ground takes over within a short way below it.
		const FVector3f Color = Up >= 0.0f ? glm::mix(Horizon, Zenith, std::sqrt(Up))
										   : glm::mix(Horizon, Ground, std::min(1.0f, -4.0f * Up));
		for (int32 X = 0; X < Width; ++X)
		{
			Image.SetPixel(X, Y, FLinearColor(Color.x, Color.y, Color.z));
		}
	}
	return Image;
}

/** A tone of a thousand hertz at a quarter of full scale: ten of its waves, a hundredth of a second that loops evenly.
 */
inline WSound* MakeTestSceneTone()
{
	constexpr int32 SampleRate = 48000;
	constexpr int32 WaveLength = SampleRate / 1000;
	std::vector<float> Samples;
	for (int32 Frame = 0; Frame < 10 * WaveLength; ++Frame)
	{
		const float Phase = static_cast<float>(Frame % WaveLength) / static_cast<float>(WaveLength);
		Samples.push_back(0.25f * std::sin(2.0f * std::numbers::pi_v<float> * Phase));
	}
	WSound* const Sound = NewObject<WSound>();
	std::string Error;
	REQUIRE(Sound->SetSamples(1, SampleRate, std::move(Samples), Error));
	return Sound;
}

/** Adds an entity that shows a mesh with a new material, and returns the material for the caller to fill in. */
inline WMaterial* AddTestSceneObject(
	WScene& Scene, const std::string& Name, const FTransform& Transform, WStaticMesh* Mesh, WEntity* Parent = nullptr)
{
	REQUIRE(Mesh != nullptr);
	WEntity* const Entity = Scene.CreateEntity(Name, Parent);
	REQUIRE(Entity != nullptr);
	Entity->SetRelativeTransform(Transform);

	WStaticMeshComponent* const Component = Entity->AddComponent<WStaticMeshComponent>();
	REQUIRE(Component != nullptr);
	Component->Mesh = Mesh;
	Component->Material = NewObject<WMaterial>();
	return Component->Material.Get();
}

/** Gives the entity of a name a rigid body of a motion and a collider of a kind, and returns the collider. */
template <typename ColliderType>
ColliderType* AddTestSceneBody(WScene& Scene, std::string_view EntityName, EBodyMotion Motion)
{
	WEntity* const Entity = Scene.FindEntityByName(EntityName);
	REQUIRE(Entity != nullptr);
	WRigidBodyComponent* const RigidBody = Entity->AddComponent<WRigidBodyComponent>();
	REQUIRE(RigidBody != nullptr);
	RigidBody->Motion = Motion;
	ColliderType* const Collider = Entity->AddComponent<ColliderType>();
	REQUIRE(Collider != nullptr);
	return Collider;
}

/**
 * Builds the renderer's test scene.
 *
 * @param Origin Where in the world the middle of the scene's floor is.
 */
inline void BuildRendererTestScene(WScene& Scene, const FVector& Origin)
{
	const FQuat NoRotation(1.0f, 0.0f, 0.0f, 0.0f);

	WStaticMesh* const FloorPlane = FMeshShapes::CreatePlane(8.0f, 8.0f);
	WMaterial* const Floor = AddTestSceneObject(Scene, "Floor", MakeTransform(Origin), FloorPlane);
	Floor->BaseColorTexture = MakeTestSceneTexture(MakeTestSceneCheckerboard(), ETextureColorSpace::Srgb);
	Floor->Roughness = 0.9f;

	// The spheres share one mesh and hang below one parent, half a metre above the floor.
	WEntity* const Spheres = Scene.CreateEntity("Spheres");
	REQUIRE(Spheres != nullptr);
	Spheres->SetRelativeTransform(MakeTransform(Origin + FVector(0.0, 0.5, 0.0)));
	WStaticMesh* const Sphere = FMeshShapes::CreateSphere(0.5f, 48);

	WMaterial* const Plastic =
		AddTestSceneObject(Scene, "RedPlastic", MakeTransform(FVector(-1.5, 0.0, -1.0)), Sphere, Spheres);
	Plastic->BaseColor = FLinearColor(0.8f, 0.05f, 0.05f);
	Plastic->Roughness = 0.35f;

	WMaterial* const Gold = AddTestSceneObject(Scene, "Gold", MakeTransform(FVector(0.0, 0.0, -1.5)), Sphere, Spheres);
	Gold->BaseColor = FLinearColor(1.0f, 0.77f, 0.34f);
	Gold->Metallic = 1.0f;
	Gold->Roughness = 0.3f;

	WMaterial* const Chalk =
		AddTestSceneObject(Scene, "BlueChalk", MakeTransform(FVector(1.5, 0.0, -1.0)), Sphere, Spheres);
	Chalk->BaseColor = FLinearColor(0.1f, 0.2f, 0.8f);
	Chalk->Roughness = 0.9f;

	WMaterial* const Painted = AddTestSceneObject(Scene,
		"PaintedBox",
		MakeTransform(Origin + FVector(-1.0, 0.375, 0.5), Turn(30.0f, AxisY)),
		FMeshShapes::CreateBox(FVector3f(0.75f)));
	Painted->BaseColorTexture = MakeTestSceneTexture(MakeTestSceneQuarters(), ETextureColorSpace::Srgb);
	Painted->Roughness = 0.6f;

	WMaterial* const Grooved = AddTestSceneObject(Scene,
		"GroovedBox",
		MakeTransform(Origin + FVector(2.0, 0.5, 0.75), Turn(-25.0f, AxisY), FVector3f(1.0f, 1.0f, 0.5f)),
		FMeshShapes::CreateBox(FVector3f(1.0f)));
	Grooved->BaseColor = FLinearColor(0.6f, 0.6f, 0.55f);
	Grooved->NormalTexture = MakeTestSceneTexture(MakeTestSceneGrooves(), ETextureColorSpace::Linear);
	Grooved->Roughness = 0.5f;

	WMaterial* const Glowing = AddTestSceneObject(
		Scene, "Bulb", MakeTransform(Origin + FVector(0.75, 0.125, 0.75), NoRotation, FVector3f(0.25f)), Sphere);
	Glowing->BaseColor = FLinearColor(0.0f, 0.0f, 0.0f);
	Glowing->EmissiveColor = FLinearColor(4.0f, 2.0f, 0.5f);

	// The colliders fit what the meshes show: the floor's plane, a ball as large as the sphere, a box as large as the
	// painted box, and a capsule a metre high that stands in the grooved box.
	AddTestSceneBody<WMeshColliderComponent>(Scene, "Floor", EBodyMotion::Static)->Mesh = FloorPlane;
	AddTestSceneBody<WSphereColliderComponent>(Scene, "RedPlastic", EBodyMotion::Dynamic)->Radius = 0.5f;
	AddTestSceneBody<WBoxColliderComponent>(Scene, "PaintedBox", EBodyMotion::Kinematic)->HalfExtents =
		FVector3f(0.375f);
	WCapsuleColliderComponent* const Capsule =
		AddTestSceneBody<WCapsuleColliderComponent>(Scene, "GroovedBox", EBodyMotion::Dynamic);
	Capsule->Radius = 0.25f;
	Capsule->Height = 0.5f;

	WEntity* const Lamp = Scene.CreateEntity("Lamp");
	REQUIRE(Lamp != nullptr);
	Lamp->SetRelativeTransform(MakeTransform(Origin + FVector(0.75, 0.75, 0.75)));
	WPointLightComponent* const LampLight = Lamp->AddComponent<WPointLightComponent>();
	REQUIRE(LampLight != nullptr);
	LampLight->Color = FLinearColor(1.0f, 0.6f, 0.3f);
	LampLight->Intensity = 1.5f;
	LampLight->Range = 6.0f;

	// The sun stands low on the right and a little in front, so that the shadows fall to the left across the floor,
	// where the camera sees them, and the fronts of the things are still in its light.
	WEntity* const Sun = Scene.CreateEntity("Sun");
	REQUIRE(Sun != nullptr);
	Sun->SetRelativeTransform(MakeTransform(Origin, Turn(70.0f, AxisY) * Turn(-35.0f, AxisX)));
	WDirectionalLightComponent* const SunLight = Sun->AddComponent<WDirectionalLightComponent>();
	REQUIRE(SunLight != nullptr);
	SunLight->Color = FLinearColor(1.0f, 0.95f, 0.9f);
	SunLight->Intensity = 3.0f;

	WEntity* const Sky = Scene.CreateEntity("Sky");
	REQUIRE(Sky != nullptr);
	WSkyLightComponent* const SkyLight = Sky->AddComponent<WSkyLightComponent>();
	REQUIRE(SkyLight != nullptr);
	WEnvironmentMap* const Environment = NewObject<WEnvironmentMap>();
	std::string Error;
	REQUIRE(Environment->SetImage(MakeTestSceneSky(), Error));
	SkyLight->Environment = Environment;

	// The glowing sphere hums, and the scene is heard from where the camera sees it (MakeRendererTestSceneView).
	WEntity* const Bulb = Scene.FindEntityByName("Bulb");
	REQUIRE(Bulb != nullptr);
	WAudioSourceComponent* const Hum = Bulb->AddComponent<WAudioSourceComponent>();
	REQUIRE(Hum != nullptr);
	Hum->Sound = MakeTestSceneTone();
	Hum->bLoop = true;
	WEntity* const Ears = Scene.CreateEntity("Ears");
	REQUIRE(Ears != nullptr);
	Ears->SetRelativeTransform(MakeTransform(Origin + FVector(0.0, 1.75, 4.5), Turn(-18.0f, AxisX)));
	REQUIRE(Ears->AddComponent<WAudioListenerComponent>() != nullptr);
}

/** Returns the view the pictures of the test scene are taken from: in front of it, looking slightly down. */
inline FCameraView MakeRendererTestSceneView(const FVector& Origin)
{
	FCameraView View;
	View.Location = Origin + FVector(0.0, 1.75, 4.5);
	View.Rotation = Turn(-18.0f, AxisX);
	View.VerticalFieldOfView = 50.0f;
	return View;
}
