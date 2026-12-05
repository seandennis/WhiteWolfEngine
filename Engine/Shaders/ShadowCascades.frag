#version 460

// Shows which shadow map of the first directional light that casts shadows reaches a surface, as a colour for each
// cascade, and how much of that light falls on the surface. It is drawn straight onto the surface of a render
// target: the colours are what is shown, with no exposure or tone mapping.

#include "SceneData.glsl"
#include "Shadows.glsl"

layout(location = 0) in vec3 InRelativePosition;
layout(location = 1) in vec3 InNormal;

layout(location = 0) out vec4 OutColor;

// The colours of the cascades, nearest the camera first, and of a surface that no shadow map reaches.
const vec3 CascadeColors[ShadowCascadeCount] =
	vec3[](vec3(1.0, 0.0, 0.0), vec3(0.0, 1.0, 0.0), vec3(0.0, 0.0, 1.0), vec3(1.0, 1.0, 0.0));
const vec3 UnreachedColor = vec3(1.0);

// How bright a surface that none of the light falls on is shown, as a part of one that faces the light in the open.
// What is between the two is what lets the shapes of things be seen in the colour of a cascade.
const float ShadowedBrightness = 0.5;

void main()
{
	// The first light that has shadow maps, if any has: the renderer draws those of one light for such a picture.
	int LightIndex = -1;
	for (int Index = 0; Index < View.LightCounts.x && LightIndex < 0; ++Index)
	{
		if (View.DirectionalLights[Index].DirectionToLight.w >= 0.0)
		{
			LightIndex = Index;
		}
	}

	// A picture without shadow maps has no shadow distance either.
	float Distance = dot(InRelativePosition, View.CameraForward.xyz);
	if (LightIndex < 0 || Distance >= View.CameraForward.w)
	{
		OutColor = vec4(UnreachedColor, 1.0);
		return;
	}

	// How much of the light falls on the surface: less the more the surface is turned from the light, and none in
	// the shadow of something else. A surface that faces away from the light is in its own shadow, which a shadow
	// map is too coarse to say.
	float Facing = dot(normalize(InNormal), View.DirectionalLights[LightIndex].DirectionToLight.xyz);
	float Light = Facing > 0.0 ? Facing * GetShadowVisibility(LightIndex, InRelativePosition) : 0.0;
	vec3 Color = CascadeColors[FindShadowCascade(Distance)];
	OutColor = vec4(Color * mix(ShadowedBrightness, 1.0, Light), 1.0);
}
