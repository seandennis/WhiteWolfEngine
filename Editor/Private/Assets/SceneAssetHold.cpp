#include "Assets/SceneAssetHold.h"

#include "Assets/Asset.h"
#include "Object/Class.h"
#include "Object/Object.h"
#include "Object/ObjectGlobals.h"
#include "Object/ObjectPtr.h"
#include "Reflection/ObjectReferenceVisitor.h"
#include "Reflection/Property.h"
#include "Scene/Component.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"

namespace
{
	/** Puts the package of each asset that it is shown a reference to into the root set, unless it is there. */
	class FPackageRooter final : public IObjectReferenceVisitor
	{
	public:
		explicit FPackageRooter(std::vector<TWeakObjectPtr<WAssetPackage>>& InPackages)
			: Packages(InPackages)
		{
		}

		void VisitObjectReference(FObjectPtr& Reference) override
		{
			const WAsset* const Asset = Cast<WAsset>(Reference.Get());
			WAssetPackage* const Package = Asset != nullptr ? Asset->GetPackage() : nullptr;
			if (Package != nullptr && !Package->IsRooted())
			{
				Package->AddToRoot();
				Packages.push_back(Package);
			}
		}

	private:
		std::vector<TWeakObjectPtr<WAssetPackage>>& Packages;
	};

	/** Shows a visitor every strong reference of an object, as the collector finds them. */
	void VisitReferences(WObject& Object, IObjectReferenceVisitor& Visitor)
	{
		for (const FProperty* const Property : Object.GetClass()->GetReferenceProperties())
		{
			Property->VisitObjectReferences(Property->GetValuePtr(&Object), Visitor);
		}
	}
}

FSceneAssetHold::FSceneAssetHold(WScene& Scene)
{
	// A package keeps its assets, and these what they refer to in other files. All of them are of classes of the engine
	// and refer to assets alone, a prefab too, which is a document: so nothing of the scripts is kept with them.
	FPackageRooter Rooter(Packages);
	VisitReferences(Scene, Rooter);
	for (WEntity* const Entity : Scene.GetAllEntities())
	{
		VisitReferences(*Entity, Rooter);
		for (const TObjectPtr<WComponent>& Component : Entity->GetComponents())
		{
			VisitReferences(*Component, Rooter);
		}
	}
}

FSceneAssetHold::~FSceneAssetHold()
{
	for (const TWeakObjectPtr<WAssetPackage>& Held : Packages)
	{
		if (WAssetPackage* const Package = Held.Get())
		{
			Package->RemoveFromRoot();
		}
	}
}
