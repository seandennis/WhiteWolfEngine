#include "Viewport/ViewportDrop.h"

#include "Assets/AssetManager.h"
#include "Assets/AssetPath.h"
#include "Commands/AssetPlacement.h"
#include "Editor.h"
#include "Math/Ray.h"
#include "Math/Vector.h"
#include "Object/ObjectGlobals.h"
#include "Project/Project.h"
#include "Rendering/EnvironmentMap.h"
#include "Rendering/Material.h"
#include "Rendering/SceneRayCast.h"
#include "Rendering/SceneRayHit.h"
#include "Rendering/SkyLightComponent.h"
#include "Rendering/StaticMeshComponent.h"
#include "Scene/Component.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Viewport/ViewportCamera.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>

#include <cmath>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace
{
	/** The parts of a metre that a place is rounded to. */
	constexpr double PlacesPerMetre = 100.0;

	/** Returns a drop that does nothing, for a reason. */
	FViewportDrop MakeRefusal(const std::string& Path, std::string Sentence)
	{
		FViewportDrop Drop;
		Drop.Path = Path;
		Drop.Sentence = std::move(Sentence);
		return Drop;
	}

	/** Returns the name of the entity that a component belongs to. */
	std::string GetEntityName(const WComponent& Component)
	{
		const WEntity* const Entity = Component.GetOwner();
		return Entity != nullptr ? Entity->GetName() : std::string();
	}

	/** Where something is put down: a point, and which way the surface faces there where it is on one. */
	struct FDropPoint
	{
		FVector Location = FVector(0.0);
		std::optional<FVector3f> Normal;

		/** The static mesh component that it is on, null on the ground and in the air. */
		const WStaticMeshComponent* Component = nullptr;
	};

	/**
	 * Returns where the ray through a pixel of the viewport's picture puts something down: on the first mesh that it
	 * meets, else on the ground within reach, else in the air at the depth of the focus point.
	 */
	FDropPoint FindDropPoint(const FEditor& Editor, const FRay& Ray)
	{
		FDropPoint Point;
		// Past what the viewport leaves out: the user sees what is behind it.
		if (const std::optional<FSceneRayHit> Hit =
				FSceneRayCast::FindFirstHit(Editor.GetScene(), Ray, Editor.GetHiddenEntities()))
		{
			Point.Location = Ray.GetPoint(Hit->Distance);
			Point.Normal = Hit->Normal;
			Point.Component = Hit->Component;
			return Point;
		}

		// The ground only from above: a ray that goes down and meets the plane begins above it.
		const FViewportCamera& Camera = Editor.GetViewportCamera();
		const FVector3f Up(0.0f, 1.0f, 0.0f);
		if (Ray.Direction.y < 0.0f)
		{
			const std::optional<double> Distance = Ray.IntersectPlane(FVector(0.0), Up);
			if (Distance.has_value() && *Distance <= FViewportDrop::GroundReach * Camera.FocusDistance)
			{
				Point.Location = Ray.GetPoint(*Distance);
				Point.Normal = Up;
				return Point;
			}
		}

		// In the air, on the plane through the focus point that faces the camera. The ray goes forward from the
		// camera for every point of the picture, so the division is by a number above zero.
		const double Ahead = static_cast<double>(glm::dot(Ray.Direction, Camera.GetForward()));
		Point.Location = Camera.Location + FVector(Ray.Direction) * (Camera.FocusDistance / Ahead);
		return Point;
	}

	/** Returns true if a sky light lights the picture of its scene, as the renderer takes the first that does. */
	bool LightsScene(const WSkyLightComponent& Light)
	{
		const WEnvironmentMap* const Environment = Light.Environment.Get();
		return Light.bVisible && std::isfinite(Light.Intensity) && Light.Intensity > 0.0f && IsValid(Environment) &&
			Environment->HasImage();
	}

	/** Returns true if a sky light would light the scene once it had an environment. */
	bool CouldLightScene(const WSkyLightComponent& Light)
	{
		return Light.bVisible && std::isfinite(Light.Intensity) && Light.Intensity > 0.0f;
	}

	/**
	 * Returns the sky light that an environment is given to: the one that lights the viewport's picture of the scene,
	 * or else the first that could, or null where none could. The sky lights that the viewport leaves out are passed
	 * over, as its picture passes over them: the picture would not show what one of them was given.
	 */
	const WSkyLightComponent* FindSkyLightToGive(const FEditor& Editor)
	{
		std::vector<const WSkyLightComponent*> Lights;
		for (const WSkyLightComponent* const Light : Editor.GetScene().GetComponents<WSkyLightComponent>())
		{
			// A component that a scene lists is on one of its entities.
			if (!Editor.IsLeftOutOfViewport(Light->GetOwner()->GetId()))
			{
				Lights.push_back(Light);
			}
		}
		for (const WSkyLightComponent* const Light : Lights)
		{
			if (LightsScene(*Light))
			{
				return Light;
			}
		}
		for (const WSkyLightComponent* const Light : Lights)
		{
			if (CouldLightScene(*Light))
			{
				return Light;
			}
		}
		return nullptr;
	}

	/** Returns how a drop that places something says where it goes. */
	std::string DescribePlacing(const std::string& Name, const FDropPoint& Point)
	{
		if (Point.Component != nullptr)
		{
			return std::format("Place {} on \"{}\"", Name, GetEntityName(*Point.Component));
		}
		if (Point.Normal.has_value())
		{
			return std::format("Place {} on the ground", Name);
		}
		return std::format("Place {} in front of the camera", Name);
	}
}

FViewportDrop FViewportDrop::Find(const FEditor& Editor,
	EContentKind Kind,
	const std::string& InPath,
	const FVector2f& Pixel,
	const FVector2f& PictureSize)
{
	// Nothing is put down where the game's camera shows the picture, whatever the tile: the place would be one of what
	// the game sees, and the drop a change of the game that the user cannot aim.
	if (Editor.IsGameCameraShown())
	{
		return MakeRefusal(InPath, "The game's camera has the viewport: nothing is put down while it does.");
	}
	// A scene's file need not be an asset path, and is no asset.
	if (Kind == EContentKind::Scene)
	{
		return MakeRefusal(InPath, "A scene is not placed in another: a double click on its tile opens it.");
	}
	std::string Error;
	const std::optional<FAssetPath> AssetPath = FAssetPath::Parse(InPath, Error);
	if (!AssetPath.has_value())
	{
		return MakeRefusal(InPath, Error + ".");
	}
	if (Editor.GetProject() == nullptr && !FAssetManager::IsBuiltInFile(AssetPath->File))
	{
		return MakeRefusal(InPath, "No project is open, and without one only what the engine has built in is placed.");
	}
	if (Kind == EContentKind::Picture)
	{
		return MakeRefusal(InPath, "A picture is not placed by itself: a material shows it, as one of its textures.");
	}
	if (Kind == EContentKind::Sound)
	{
		return MakeRefusal(InPath, "A sound is not placed by itself: it is heard, and there is nothing of it to see.");
	}

	const FRay Ray = Editor.GetViewportCamera().GetPixelRay(Pixel, PictureSize);
	const FDropPoint Point = FindDropPoint(Editor, Ray);
	FViewportDrop Drop;
	Drop.Path = InPath;

	if (Kind == EContentKind::Material)
	{
		if (Point.Component == nullptr)
		{
			return MakeRefusal(InPath, "A material is given to a mesh: let go of it where one is seen.");
		}
		Drop.EntityName = GetEntityName(*Point.Component);
		const WMaterial* const Material = Point.Component->Material.Get();
		if (IsValid(Material) && Material->GetAssetPath() == InPath)
		{
			return MakeRefusal(InPath, std::format("\"{}\" has this material already.", Drop.EntityName));
		}
		Drop.Action = EViewportDropAction::SetMaterial;
		Drop.ComponentId = Point.Component->GetId();
		Drop.Sentence = std::format("Give \"{}\" this material", Drop.EntityName);
		return Drop;
	}

	if (Kind == EContentKind::Environment)
	{
		if (const WSkyLightComponent* const Light = FindSkyLightToGive(Editor))
		{
			Drop.EntityName = GetEntityName(*Light);
			const WEnvironmentMap* const Environment = Light->Environment.Get();
			if (IsValid(Environment) && Environment->GetAssetPath() == InPath)
			{
				return MakeRefusal(
					InPath, std::format("\"{}\" lights the scene with this environment already.", Drop.EntityName));
			}
			Drop.Action = EViewportDropAction::SetEnvironment;
			Drop.ComponentId = Light->GetId();
			Drop.Sentence = std::format("Light the scene with it, through the sky light of \"{}\"", Drop.EntityName);
			return Drop;
		}
		// A sky light shows nothing, and so rests on nothing: it goes where the point is.
		Drop.Action = EViewportDropAction::Place;
		Drop.EntityName = FAssetPlacement::GetEntityName(*AssetPath, Kind);
		Drop.Location = RoundToCentimetre(Point.Location);
		Drop.Sentence = "Place a Sky Light that lights the scene with it";
		return Drop;
	}

	// A model, a mesh of a model, a shape of the engine's or a prefab, which is named after its file as the step of the
	// drop is, and whose root keeps the name that the prefab saved.
	Drop.Action = EViewportDropAction::Place;
	Drop.EntityName = FAssetPlacement::GetEntityName(*AssetPath, Kind);
	Drop.Location = RoundToCentimetre(Point.Location);
	Drop.Normal = Point.Normal;
	Drop.Sentence = DescribePlacing(Drop.EntityName, Point);
	return Drop;
}

FVector FViewportDrop::RoundToCentimetre(const FVector& InLocation)
{
	// Rounding something just below zero leaves a zero with a minus sign, which adding zero takes away.
	return glm::round(InLocation * PlacesPerMetre) / PlacesPerMetre + FVector(0.0);
}
