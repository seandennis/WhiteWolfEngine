#pragma once

#include "CoreMinimal.h"

class FCommandRegistry;

/**
 * The commands that act on the assets of the project and on its folders: Asset.Import, Asset.List,
 * Asset.ListFolders, Asset.Describe, Asset.GetProperties, Asset.CreateMaterial, Asset.CreatePrefab,
 * Asset.CreateFolder, Asset.SetProperty, Asset.Save, Asset.Place and Asset.Capture.
 */
class FAssetCommands
{
public:
	/** Adds the commands to a registry. */
	static void Register(FCommandRegistry& Registry);
};
