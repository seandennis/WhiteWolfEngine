#pragma once

#include "CoreMinimal.h"

#include "Assets/AssetPackage.h"
#include "Object/WeakObjectPtr.h"

#include <vector>

class WScene;

/**
 * Keeps the files of the assets that a scene refers to loaded for as long as it exists, also where the scene goes and
 * garbage is collected meanwhile, so that the scene that takes its place finds the very same assets and reads no file
 * for them (D-097, D-139).
 */
class FSceneAssetHold
{
public:
	/** Finds the assets that the properties of the scene, its entities and its components refer to. */
	explicit FSceneAssetHold(WScene& Scene);

	~FSceneAssetHold();

	FSceneAssetHold(const FSceneAssetHold&) = delete;
	FSceneAssetHold& operator=(const FSceneAssetHold&) = delete;

private:
	/** The packages that this has put into the root set, and none that were there already, as others keep those. */
	std::vector<TWeakObjectPtr<WAssetPackage>> Packages;
};
