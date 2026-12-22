#pragma once

#include "CoreMinimal.h"

/**
 * What a file of a project's content is, as the end of its name says, or what an asset inside a file of several is,
 * as its class says.
 */
enum class EContentKind : uint8
{
	/** A glTF file, .gltf or .glb: meshes, materials and textures, each under a key. */
	Model,

	/** A mesh of a model, or one that the engine has built in. No file is one. */
	Mesh,

	/** A PNG or JPEG file: one texture, or a texture of a model. */
	Picture,

	/** A Radiance HDR file: one environment. */
	Environment,

	/** A material file, .wwmaterial: one material, or a material of a model. */
	Material,

	/** A WAV or FLAC file, .wav or .flac: one sound. */
	Sound,

	/** A prefab file, .wwprefab: one prefab, a tree of entities that is placed into scenes. */
	Prefab,

	/** A scene file, .wwscene: no asset, but what Scene.Open opens. */
	Scene
};
