// See KochPatrolRoute.h.

#include "AI/KochPatrolRoute.h"
#include "Components/SceneComponent.h"

AKochPatrolRoute::AKochPatrolRoute()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

FVector AKochPatrolRoute::GetWorldPoint(int32 Index) const
{
	return Points.IsValidIndex(Index) ? GetActorTransform().TransformPosition(Points[Index]) : GetActorLocation();
}

int32 AKochPatrolRoute::NextIndex(int32 Index, int32& Direction) const
{
	const int32 Count = Points.Num();
	if (Count < 2)
	{
		return 0;
	}
	if (bLoop)
	{
		return (Index + 1) % Count;
	}
	Direction = (Direction >= 0) ? 1 : -1;
	if (Index + Direction < 0 || Index + Direction >= Count)
	{
		Direction = -Direction;
	}
	return FMath::Clamp(Index + Direction, 0, Count - 1);
}

float AKochPatrolRoute::PickWaitTime() const
{
	return FMath::Max(0.0f, WaitTime + FMath::FRandRange(-WaitTimeVariance, WaitTimeVariance));
}
