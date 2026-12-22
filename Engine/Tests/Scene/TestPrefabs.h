#pragma once

#include "CoreMinimal.h"

#include "Object/ObjectMacros.h"
#include "Object/ObjectPtr.h"
#include "Scene/Component.h"
#include "Scene/Prefab.h"

/** A component that refers to a prefab, for the tests of prefabs as assets: a prefab whose entity names it. */
WCLASS()
class WTestPrefabComponent : public WComponent
{
	WW_DECLARE_CLASS(WTestPrefabComponent, WComponent)

public:
	WPROPERTY()
	TObjectPtr<WPrefab> Prefab;
};
