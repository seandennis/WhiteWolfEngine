#pragma once

#include "CoreMinimal.h"

#include "Assets/Asset.h"
#include "Json/JsonValue.h"
#include "Object/ObjectMacros.h"
#include "Object/ObjectPtr.h"

#include <string>
#include <vector>

/**
 * A prefab: a tree of entities with one root, kept as a document that is put into scenes as often as it is wanted
 * (D-135). The document is that of FSceneSerializer::SavePrefabToJson, which says what it holds: a prefab has no place
 * in a world, and its identifiers are numbered from 1.
 *
 * A prefab holds the assets that its document names, so that putting it into a scene reads no file for them: every
 * string in the value of a saved property that can hold strong references to objects, of each entity and of each
 * component whose class is found, is the path of an asset, which is loaded when the prefab is given its document. A
 * weak reference to an asset is not held, and neither is what the data of a component whose class is not found names.
 * Nor is an asset that could not be loaded then. A spawn asks for each of these again (FSceneSerializer::SpawnPrefab).
 *
 * A prefab made with NewObject has no document until SetDocument gives it one.
 */
WCLASS()
class ENGINE_API WPrefab : public WAsset
{
	WW_DECLARE_CLASS(WPrefab, WAsset)

public:
	/**
	 * Gives the prefab a document, which is checked as a whole, and loads the assets that it names, in place of those
	 * of the document before.
	 *
	 * @param Json The document. One that is not a prefab's is refused: not a JSON object, another "Format", a
	 * "Version" that is not a positive whole number, older than the first version of prefabs or newer than this build
	 * reads, no entities, more than one entity without a "Parent", a "Parent" that no entity of the prefab is, an
	 * entity that is its own ancestor, an identifier used twice, an entity with a "WorldTransform", or a "WorldOrigin"
	 * of the document. The prefab then keeps the document and the assets that it had.
	 * @param OutError Receives the reason if the document is refused.
	 * @param OutWarnings If not null, receives one message for each problem that does not refuse the document, as a
	 * key that it does not know or an asset that cannot be loaded. The same messages are written to the log. A
	 * document that is refused may have given some before what refuses it was found.
	 * @return True if the prefab has the document now.
	 */
	bool SetDocument(const FJsonValue& Json, std::string& OutError, std::vector<std::string>* OutWarnings = nullptr);

	/** Returns true if the prefab has a document, which every prefab but one made with NewObject and given none has. */
	bool HasDocument() const;

	/** Returns the prefab's document, checked, or null where it has none. */
	const FJsonValue& GetDocument() const;

	/** Returns the assets that the document names and that could be loaded, each once, in the order of the document. */
	const std::vector<TObjectPtr<WAsset>>& GetDependencies() const;

private:
	FJsonValue Document;

	/** Kept alive with the prefab, so that what puts it into a scene finds them loaded. */
	WPROPERTY(Transient)
	std::vector<TObjectPtr<WAsset>> Dependencies;
};
