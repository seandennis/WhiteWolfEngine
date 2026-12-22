#include "Scene/Prefab.h"

#include "Assets/AssetManager.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"

#include <algorithm>
#include <format>
#include <utility>

bool WPrefab::SetDocument(const FJsonValue& Json, std::string& OutError, std::vector<std::string>* OutWarnings)
{
	std::vector<std::string> NamedPaths;
	if (!FSceneSerializer::ReadPrefabDocument(Json, NamedPaths, OutError, OutWarnings))
	{
		return false;
	}

	std::vector<TObjectPtr<WAsset>> Loaded;
	for (const std::string& NamedPath : NamedPaths)
	{
		std::string LoadError;
		WAsset* const Asset = FAssetManager::Load(NamedPath, LoadError);
		if (Asset == nullptr)
		{
			// As the loader of the document words what it reads, so that the warnings of one reading are alike.
			std::string Message =
				std::format("the prefab names the asset {}, which cannot be loaded: {}", NamedPath, LoadError);
			WW_LOG(LogScene, Warning, "Reading prefab: {}", Message);
			if (OutWarnings != nullptr)
			{
				OutWarnings->push_back(std::move(Message));
			}
			continue;
		}
		// An asset that two paths name is held once.
		const bool bIsHeld =
			std::ranges::any_of(Loaded, [Asset](const TObjectPtr<WAsset>& Held) { return Held.Get() == Asset; });
		if (!bIsHeld)
		{
			Loaded.emplace_back(Asset);
		}
	}

	Document = Json;
	Dependencies = std::move(Loaded);
	return true;
}

bool WPrefab::HasDocument() const
{
	return Document.IsObject();
}

const FJsonValue& WPrefab::GetDocument() const
{
	return Document;
}

const std::vector<TObjectPtr<WAsset>>& WPrefab::GetDependencies() const
{
	return Dependencies;
}
