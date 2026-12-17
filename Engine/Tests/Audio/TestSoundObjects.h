#pragma once

#include "CoreMinimal.h"

#include "Audio/Sound.h"
#include "Object/ObjectMacros.h"
#include "Object/ObjectPtr.h"
#include "Scene/Component.h"

/** A component that refers to a sound, for the tests of sounds in scenes. */
WCLASS()
class WTestSoundComponent : public WComponent
{
	WW_DECLARE_CLASS(WTestSoundComponent, WComponent)

public:
	WPROPERTY()
	TObjectPtr<WSound> Sound;
};
