#include "Scene/Component.h"

#include "Object/ObjectGlobals.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"

WEntity* WComponent::GetOwner() const
{
	return Owner;
}

WScene* WComponent::GetScene() const
{
	const WEntity* const OwnerEntity = Owner;
	return OwnerEntity != nullptr ? OwnerEntity->GetScene() : nullptr;
}

int64 WComponent::GetId() const
{
	return Id;
}

bool WComponent::HasBegunPlay() const
{
	return bHasBegunPlay;
}

void WComponent::DestroyComponent()
{
	if (IsValid(this))
	{
		Destroy();
	}
}

void WComponent::OnAttached()
{
}

void WComponent::OnDetached()
{
}

void WComponent::BeginPlay()
{
}

void WComponent::Tick([[maybe_unused]] double DeltaSeconds)
{
}

void WComponent::EndPlay([[maybe_unused]] EEndPlayReason Reason)
{
}

void WComponent::OnCollisionBegin(
	[[maybe_unused]] WEntity* Other, [[maybe_unused]] const FVector& Point, [[maybe_unused]] const FVector3f& Normal)
{
}

void WComponent::OnCollisionEnd([[maybe_unused]] WEntity* Other)
{
}

void WComponent::OnTriggerEnter([[maybe_unused]] WEntity* Other)
{
}

void WComponent::OnTriggerLeave([[maybe_unused]] WEntity* Other)
{
}

void WComponent::OnWorldOriginShifted([[maybe_unused]] const FVector& Shift)
{
}

void WComponent::OnDestroyed()
{
	Super::OnDestroyed();

	// A component that is destroyed on its own leaves its entity. When the entity is being destroyed it has
	// detached its components already, and there is no owner left here.
	WEntity* const OwnerEntity = Owner;
	if (OwnerEntity != nullptr)
	{
		OwnerEntity->HandleComponentDestroyed(*this);
	}
}
