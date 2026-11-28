#pragma once

#include "CoreMinimal.h"

/** What a file of a project's content is, as the end of its name says. */
enum class EContentKind : uint8
{
	/** A glTF file, .gltf or .glb: meshes, materials and textures, each under a key. */
	Model,

	/** A PNG or JPEG file: one texture. */
	Picture,

	/** A Radiance HDR file: one environment. */
	Environment,

	/** A material file, .wwmaterial: one material. */
	Material,

	/** A scene file, .wwscene: no asset, but what Scene.Open opens. */
	Scene
};
