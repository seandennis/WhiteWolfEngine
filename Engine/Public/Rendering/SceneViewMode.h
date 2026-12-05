#pragma once

#include "CoreMinimal.h"

/** How FSceneRenderer shades what it draws. */
enum class ESceneViewMode : uint8
{
	/** Surfaces are lit by the lights of the scene, and the result is fitted to the display. The normal picture. */
	Lit,

	/**
	 * Every surface shows the base colour of its material exactly, as if evenly lit, with no lights, exposure or
	 * tone mapping involved. For inspecting a scene, and for tests that check where things are drawn.
	 */
	Unlit,

	/**
	 * Shows the ambient occlusion by itself, as shades of grey: white where a surface is in the open, darker where
	 * it is hidden from its surroundings in a crease, a corner or under something. For inspecting that effect.
	 */
	AmbientOcclusion,

	/**
	 * Every mesh is drawn as the edges of its triangles, in the base colour of its material, with nothing filled in:
	 * what is behind a mesh is seen through it, and so are the triangles that face away. No lights, exposure or tone
	 * mapping are involved. For inspecting what meshes are made of.
	 */
	Wireframe,

	/**
	 * Shows which of its shadow maps the first directional light that casts shadows reaches each surface with, one
	 * for each slice of the view (FShadowCascades): red for the nearest, then green, blue and yellow, and white where
	 * no shadow map reaches, beyond the shadow distance, with no such light or with nothing that casts a shadow. A
	 * surface that faces the light in the open has the colour whole, one in the light's shadow or facing away from the
	 * light half its brightness, and one that the light falls on at a slant something between, so that the shapes of
	 * things can be seen. For inspecting where shadows change from one map to the next.
	 */
	ShadowCascades,
};
