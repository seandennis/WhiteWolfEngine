#pragma once

#include "CoreMinimal.h"

#include "Math/LinearColor.h"
#include "Rendering/SceneRenderStatistics.h"
#include "Rendering/SceneViewMode.h"

#include <memory>
#include <string>
#include <vector>

class FRenderDevice;
class FRenderTarget;
class WScene;
struct FCameraView;

/**
 * Draws scenes: every visible WStaticMeshComponent of a scene, as seen from a camera, onto a render target.
 *
 * Surfaces are lit by the scene's WDirectionalLightComponent and WPointLightComponent lights with a physically
 * based model (the metallic-roughness model of glTF 2.0). Lighting is calculated in high dynamic range: light can
 * be any amount brighter than white, and the camera's exposure and a tone mapper then fit the result to what a
 * display can show.
 *
 * The picture does not depend on where in the world the scene is: everything is drawn relative to the camera, so a
 * scene ten billion kilometres from the origin looks exactly as it does at the origin. Depth has no far plane, so
 * something a metre away and something a light-year away are drawn together in the right order.
 *
 * A scene renderer keeps a copy of each mesh it has drawn on the graphics card, for as long as the mesh exists.
 * Like everything created from a render device it keeps the graphics card alive. It is used on the main thread.
 */
class FSceneRenderer
{
private:
	struct FImplementation;

public:
	/**
	 * Creates a scene renderer for a render device.
	 *
	 * @param OutError Receives the reason on failure.
	 * @return The renderer, or null if the graphics card could not create what the renderer needs.
	 */
	ENGINE_API static std::unique_ptr<FSceneRenderer> Create(FRenderDevice& Device, std::string& OutError);

	/** Used by Create. Other code cannot call it, because it cannot name the implementation type. */
	explicit FSceneRenderer(std::unique_ptr<FImplementation> InImplementation);

	ENGINE_API ~FSceneRenderer();

	FSceneRenderer(const FSceneRenderer&) = delete;
	FSceneRenderer& operator=(const FSceneRenderer&) = delete;

	/** The most directional lights and point lights that light one picture. Lights beyond these are ignored. */
	static constexpr int32 MaxDirectionalLights = 4;
	static constexpr int32 MaxPointLights = 32;

	/**
	 * The colour of the picture wherever no mesh is drawn, in linear space. In the lit view mode it is light like
	 * any other: the camera's exposure and tone mapping apply to it.
	 */
	FLinearColor BackgroundColor = FLinearColor(0.0f, 0.0f, 0.0f, 1.0f);

	/** How surfaces are shaded. */
	ESceneViewMode ViewMode = ESceneViewMode::Lit;

	/** The smallest and largest width and height a shadow map can have, in pixels. */
	static constexpr int32 MinShadowMapSize = 64;
	static constexpr int32 MaxShadowMapSize = 8192;

	/**
	 * How far from the camera the shadows of directional lights reach, in metres. Shadows fade out towards this
	 * distance. A shorter distance gives sharper shadows, because the same shadow maps cover less. Zero or less
	 * switches shadows off.
	 */
	float ShadowDistance = 100.0f;

	/**
	 * The width and height of each shadow map, in pixels; values outside MinShadowMapSize to MaxShadowMapSize are
	 * taken as the nearest of the two. Larger maps give sharper shadows and need four times the memory for twice
	 * the size: each directional light that casts shadows has four maps.
	 */
	int32 ShadowMapSize = 2048;

	/**
	 * The distance, in metres, within which surfaces dim the sky light that reaches each other: the reach of
	 * ambient occlusion. Half a metre darkens the creases and contact lines of things the size of furniture. Zero
	 * or less switches ambient occlusion off.
	 */
	float AmbientOcclusionRadius = 0.5f;

	/** How strongly ambient occlusion dims the sky light. One is the natural amount; zero or less switches it off. */
	float AmbientOcclusionIntensity = 1.0f;

	/**
	 * The identifiers of the entities that the picture leaves out, with everything below them: their meshes are not
	 * drawn, cast no shadows and are outlined nowhere, and their lights light nothing. An editor hides things like
	 * this that are in the way. An identifier that no entity of the scene has is ignored.
	 */
	std::vector<int64> HiddenEntities;

	/** The widest that the line around outlined entities can be, in pixels. */
	static constexpr float MaxOutlineWidth = 4.0f;

	/**
	 * The identifiers of the entities that get a line around them in the picture: around everything that they and
	 * the entities below them show, as one shape, also where something nearer hides it. An editor marks what is
	 * selected like this. An identifier that no entity of the scene has is ignored, and so is an entity that shows
	 * nothing.
	 */
	std::vector<int64> OutlinedEntities;

	/**
	 * The colour of that line, in linear space. The line is drawn over the finished picture: it is the same in
	 * every view mode and whatever the camera's exposure. The alpha is how much of the picture below the line it
	 * covers.
	 */
	FLinearColor OutlineColor = FLinearColor(1.0f, 0.5f, 0.0f, 1.0f);

	/**
	 * How wide the line is, in pixels of the picture, up to MaxOutlineWidth; its outer edge is soft over one pixel
	 * more. Zero or less draws no line.
	 */
	float OutlineWidth = 2.0f;

	/**
	 * Draws a scene onto a render target, replacing what the target showed.
	 *
	 * A mesh component is drawn if it is visible, its mesh has geometry, it and its entity have not been destroyed
	 * and neither its entity nor one above it is hidden (HiddenEntities); without a material it is drawn as a white,
	 * matte surface. A light shines if it is visible, not destroyed and not hidden so. When a scene has more lights of
	 * a kind than the renderer supports, the first ones found are used and a warning is logged.
	 *
	 * @param View Where the picture is taken from. An invalid view (see FCameraView::IsValid) is refused.
	 * @param OutError Receives the reason on failure.
	 * @return True if the scene was drawn. On failure the target is unchanged.
	 */
	ENGINE_API bool Render(const WScene& Scene, const FCameraView& View, FRenderTarget& Target, std::string& OutError);

	/** Returns what the last call of Render did. All zero before the first call. */
	ENGINE_API const FSceneRenderStatistics& GetStatistics() const;

private:
	std::unique_ptr<FImplementation> Implementation;
};
