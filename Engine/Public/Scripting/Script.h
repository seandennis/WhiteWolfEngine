#pragma once

#include "CoreMinimal.h"

#include "Object/ObjectMacros.h"
#include "Scene/Component.h"

/**
 * What all scripts have in common (D-134): a script is a component of a class that derives from this one, written in
 * C++, which acts in a game through the events of every component, BeginPlay, Tick, EndPlay, the collision and trigger
 * callbacks and OnWorldOriginShifted, and through the reflected functions of the scene, its entities and their
 * components. Its WPROPERTY() members are saved with the scene and shown in the editor as those of any component, so
 * that `WPROPERTY() EKey JumpKey = EKey::Space;` is a key that a person chooses.
 *
 * A script ticks in every frame of a game: this class sets bCanEverTick, and a subclass that has nothing to do in every
 * frame turns it off in its constructor. WScript itself does nothing, and the editor does not offer it: only a class
 * that derives from it is added to an entity.
 *
 * What a script may not do, because the engine could not see it or would have it run where nothing expects it: start a
 * thread, as everything of the engine runs on the main thread; keep an engine object in a static, which the garbage
 * collector does not see and which would outlive the scene; or hand the engine a pointer into its own code other than
 * through objects, as a function pointer or a callback kept by something of the engine, since a script's library may
 * be loaded again while the engine runs. A script keeps an object from one frame to the next only in a reflected
 * TObjectPtr or TWeakObjectPtr property, or by its identifier, never in a raw pointer of its own: the raw pointers that
 * the scripting API takes and gives are for the call.
 */
WCLASS()
class ENGINE_API WScript : public WComponent
{
	WW_DECLARE_CLASS(WScript, WComponent)

public:
	/** Makes a script that ticks in every frame of a game. */
	WScript();
};
