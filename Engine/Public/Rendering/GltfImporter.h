#pragma once

#include "CoreMinimal.h"

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

class WAsset;
class WEntity;
class WScene;

/**
 * Brings glTF 2.0 files, the standard exchange format for 3D scenes, into the engine. Both forms are read: .gltf,
 * a text file with its data beside it or inside it, and .glb, everything in one binary file.
 *
 * What is imported: the nodes of the file's scene as entities with their names and transforms, triangle meshes
 * with normals and the first set of texture coordinates, metallic-roughness materials with their base colour,
 * metallic-roughness, normal, emissive and occlusion textures (PNG and JPEG), and directional and point lights
 * (KHR_lights_punctual, with KHR_materials_emissive_strength for materials).
 *
 * The engine uses glTF's conventions for axes, units, materials and lights, so everything arrives unconverted.
 *
 * What is not imported, each with a warning that says so: cameras, animations, skins and morph targets, spot
 * lights, points and lines, transparency, double-sided and unlit materials, further sets of texture coordinates,
 * vertex colours and texture transforms. Tangents in the file are not used; the renderer works
 * them out. Normals that a mesh lacks are calculated, flat for each triangle, as glTF asks.
 */
class FGltfImporter
{
public:
	/**
	 * Imports a file into a scene.
	 *
	 * One entity named after the file is created, and the file's nodes become its descendants. Their components
	 * refer to the file's meshes and materials; what is used several times in the file is shared.
	 *
	 * If the file is in the content directory (FAssetManager), those meshes and materials are the assets of the
	 * file's package: they have asset paths, so the scene can be saved, and importing the file twice shares them.
	 * For a file anywhere else they are created for this import alone, and a saved scene cannot refer to them.
	 *
	 * @param Path The .gltf or .glb file. Files it refers to are looked for relative to its directory.
	 * @param Scene The scene the entities are created in.
	 * @param OutError Receives the reason on failure.
	 * @param OutWarnings If given, receives one line for everything in the file that was left out or could not be
	 * read. Warnings are also logged to LogRendering.
	 * @return The entity that stands for the file. Null if the file cannot be read, is not valid glTF 2.0, lacks a
	 * buffer it refers to or requires an extension the engine does not support; the scene is then unchanged.
	 */
	ENGINE_API static WEntity* Import(const std::filesystem::path& Path,
		WScene& Scene,
		std::string& OutError,
		std::vector<std::string>* OutWarnings = nullptr);

	/**
	 * Creates the meshes, materials and textures of a file, without a scene. This is how FAssetManager loads a
	 * glTF file; ask it for the assets instead of calling this.
	 *
	 * @param OutAssets Receives every asset with the key it has in the file's package: "Meshes/0/Primitives/0",
	 * "Materials/0", "Textures/0/Srgb" and so on, numbered as in the file. Nothing refers to the new objects yet.
	 * @param OutError Receives the reason on failure.
	 * @param OutWarnings If given, receives one line for every part of the file that was left out.
	 * @return False if the file cannot be imported, for the reasons Import gives.
	 */
	ENGINE_API static bool LoadAssets(const std::filesystem::path& Path,
		std::vector<std::pair<std::string, WAsset*>>& OutAssets,
		std::string& OutError,
		std::vector<std::string>* OutWarnings = nullptr);

	/** Returns true if a file with this name is a glTF file, going by the end of the name: .gltf or .glb, in any case.
	 */
	ENGINE_API static bool IsGltfFile(const std::filesystem::path& Path);

	/**
	 * Lists the files that a glTF file keeps its data in: the buffers and pictures it names instead of containing
	 * them. Whoever copies a glTF file has to copy these with it.
	 *
	 * @param OutFiles Receives each file once, as the glTF file names it: a path relative to the glTF file's
	 * directory, with forward slashes. Empty for a .glb file or a .gltf file that holds everything itself.
	 * @param OutError Receives the reason on failure.
	 * @return False if the file cannot be imported, for the reasons Import gives, which include a buffer that it names
	 * and that is not there, or whose name, once the escapes of its address such as %20 are read, is not UTF-8 or
	 * holds U+0000, as %00 writes it, at which the system would end the name. Also false for a picture whose name is
	 * so written, which Import only leaves out with a warning: no copy of it could be named.
	 */
	ENGINE_API static bool GetExternalFiles(
		const std::filesystem::path& Path, std::vector<std::string>& OutFiles, std::string& OutError);
};
