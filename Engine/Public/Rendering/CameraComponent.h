#pragma once

#include "CoreMinimal.h"

#include "Object/ObjectMacros.h"
#include "Rendering/CameraView.h"
#include "Rendering/CameraViewReplacements.h"
#include "Scene/Component.h"

/**
 * The eyes of a game (D-133): a game is seen from the place of this component's entity, facing as the entity faces,
 * along its -Z axis with +Y up and +X to its right. The entity's scale changes nothing.
 *
 * A game has one camera: the first in the order of the scene that has begun play (WScene::FindGameCamera), in every
 * frame, so that a game changes its point of view by moving that camera's entity. Another that has begun play is not
 * looked through, and the scene warns of it once in a game. A value of the camera that a picture cannot be drawn
 * with is replaced in its view (MakeView), and the scene warns of each once in a game.
 */
WCLASS()
class ENGINE_API WCameraComponent : public WComponent
{
	WW_DECLARE_CLASS(WCameraComponent, WComponent)

public:
	/**
	 * The angle between the top and bottom edges of the picture, in degrees. One that is not between
	 * FCameraView::MinFieldOfView and MaxFieldOfView is 60 in the view.
	 */
	WPROPERTY(BlueprintReadWrite, Category = "Camera")
	float VerticalFieldOfView = 60.0f;

	/**
	 * The distance from the camera, in metres, closer than which nothing is drawn. One that is not finite and above
	 * zero is 0.1 in the view.
	 */
	WPROPERTY(BlueprintReadWrite, Category = "Camera")
	float NearPlane = 0.1f;

	/**
	 * How bright the picture is: the light of the scene is multiplied by this (FCameraView::Exposure). One that is not
	 * finite and above zero is 1 in the view.
	 */
	WPROPERTY(BlueprintReadWrite, Category = "Camera")
	float Exposure = 1.0f;

	/**
	 * Returns the point of view of the camera, which is always one that a picture can be drawn from
	 * (FCameraView::IsValid). Its location is the place of the entity in the world, in the scene's own coordinates,
	 * which is what the renderer draws in, and its rotation the entity's rotation in the world made of unit length.
	 * Each value that FindReplacedValues names is replaced: a place that is not finite by (0, 0, 0), a rotation that is
	 * not finite or has no length by none, and the field of view, the near plane and the exposure by the values that a
	 * new FCameraView has. A component that belongs to no entity is seen from (0, 0, 0) without a rotation. Logs
	 * nothing: the scene warns of what is replaced in the view of a game's camera.
	 */
	FCameraView MakeView() const;

	/** Returns the values of the camera that MakeView replaces, as they are now, or None. Logs nothing. */
	ECameraViewReplacements FindReplacedValues() const;
};
