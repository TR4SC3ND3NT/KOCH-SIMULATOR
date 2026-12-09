// See KochKillFeedSubsystem.h.

#include "KochKillFeedSubsystem.h"
#include "Combat/KochHandItem.h"
#include "KochEnemyCharacter.h"
#include "ShooterProjectile.h"
#include "ShooterWeapon.h"
#include "Engine/DamageEvents.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "KochSimulator.h"
#include "Engine/Texture2D.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"

#define LOCTEXT_NAMESPACE "KochKillFeed"

const FName UKochKillFeedSubsystem::HeadshotBone = FName("head");

bool UKochKillFeedSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UKochKillFeedSubsystem::ReportDeath(AActor* Victim, const FDamageEvent& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
{
	bool bHeadshot = false;
	if (DamageEvent.IsOfType(FPointDamageEvent::ClassID))
	{
		bHeadshot = static_cast<const FPointDamageEvent&>(DamageEvent).HitInfo.BoneName == HeadshotBone;
	}
	ReportDeath(Victim, EventInstigator, DamageCauser, bHeadshot);
}

void UKochKillFeedSubsystem::ReportDeath(AActor* Victim, AController* EventInstigator, AActor* DamageCauser, bool bHeadshot)
{
	UWorld* World = Victim ? Victim->GetWorld() : nullptr;
	UKochKillFeedSubsystem* Subsystem = World ? World->GetSubsystem<UKochKillFeedSubsystem>() : nullptr;
	if (!Subsystem)
	{
		return;
	}

	const AActor* Killer = EventInstigator ? EventInstigator->GetPawn() : nullptr;
	if (!Killer && DamageCauser)
	{
		Killer = DamageCauser->GetInstigator();
	}

	FKochKillInfo Kill;
	Kill.VictimName = GetDisplayName(Victim);
	Kill.bVictimIsPlayer = IsPlayer(Victim);
	Kill.KillerName = (Killer && Killer != Victim) ? GetDisplayName(Killer) : FText::GetEmpty(); // CS shows suicides with no killer
	Kill.bKillerIsPlayer = IsPlayer(Killer);
	Kill.bHeadshot = bHeadshot;
	Kill.WeaponIcon = FindWeaponIcon(DamageCauser, Killer);

	if (const AKochEnemyCharacter* Enemy = Cast<AKochEnemyCharacter>(Killer);
		Kill.bHeadshot && Enemy && Enemy != Victim && Enemy->GetHeadshotKillSound())
	{
		UGameplayStatics::PlaySound2D(World, Enemy->GetHeadshotKillSound());
	}

	UE_LOG(LogKochSimulator, Log, TEXT("Kill: %s [%s]%s %s"), *Kill.KillerName.ToString(),
		Kill.WeaponIcon ? *Kill.WeaponIcon->GetName() : TEXT("-"), Kill.bHeadshot ? TEXT(" [headshot]") : TEXT(""), *Kill.VictimName.ToString());
	Subsystem->OnKill.Broadcast(Kill);
}

UTexture2D* UKochKillFeedSubsystem::FindWeaponIcon(const AActor* DamageCauser, const AActor* Killer)
{
	if (const AKochHandItem* Item = Cast<AKochHandItem>(DamageCauser))
	{
		return Item->GetKillFeedIcon();
	}

	const AShooterWeapon* SourceWeapon = Cast<AShooterWeapon>(DamageCauser); // hitscan: the weapon deals the damage
	if (const AShooterProjectile* Projectile = Cast<AShooterProjectile>(DamageCauser))
	{
		SourceWeapon = Projectile->GetSourceWeapon();
	}
	if (!SourceWeapon && Killer && DamageCauser == Killer)
	{
		// simulated bullets name the shooter as causer: the gun in hand is the visible weapon attached to him
		TArray<AActor*> Attached;
		Killer->GetAttachedActors(Attached);
		for (const AActor* Actor : Attached)
		{
			const AShooterWeapon* Weapon = Cast<AShooterWeapon>(Actor);
			if (Weapon && !Weapon->IsHidden())
			{
				SourceWeapon = Weapon;
				break;
			}
		}
	}
	return SourceWeapon ? SourceWeapon->GetKillFeedIcon() : nullptr;
}

FText UKochKillFeedSubsystem::GetDisplayName(const AActor* Actor)
{
	if (const AKochEnemyCharacter* Enemy = Cast<AKochEnemyCharacter>(Actor))
	{
		return Enemy->GetDisplayName();
	}
	if (const APawn* Pawn = Cast<APawn>(Actor))
	{
		if (const APlayerState* PlayerState = Pawn->GetPlayerState(); PlayerState && !PlayerState->GetPlayerName().IsEmpty())
		{
			return FText::FromString(PlayerState->GetPlayerName());
		}
	}
	return LOCTEXT("Unknown", "Enemy");
}

bool UKochKillFeedSubsystem::IsPlayer(const AActor* Actor)
{
	const APawn* Pawn = Cast<APawn>(Actor);
	return Pawn && Pawn->IsPlayerControlled();
}

#undef LOCTEXT_NAMESPACE
