#include "MoonGameMode.h"
#include "MoonHUD.h"
#include "MoonMage.h"
#include "RisenZombie.h"
#include "RitualArena.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "Kismet/GameplayStatics.h"

AMoonGameMode::AMoonGameMode()
{
    PrimaryActorTick.bCanEverTick = true;
    DefaultPawnClass = AMoonMage::StaticClass();
    HUDClass = AMoonHUD::StaticClass();
}

void AMoonGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
    Super::InitGame(MapName, Options, ErrorMessage);
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    Arena = GetWorld()->SpawnActor<ARitualArena>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
    Start = GetWorld()->SpawnActor<APlayerStart>(FVector(0,0,94), FRotator(-3,-2.9,0), Params);
    if (!Start || !Arena) ErrorMessage = TEXT("Could not construct Moon Court");
}

AActor* AMoonGameMode::ChoosePlayerStart_Implementation(AController* Player)
{
    if (IsValid(Start)) return Start;
    return Super::ChoosePlayerStart_Implementation(Player);
}

bool AMoonGameMode::SpawnAt(int32 Index)
{
    if (!Arena || !Arena->GetSpawnPoints().IsValidIndex(Index)) return false;
    const FVector Origin = Arena->GetSpawnPoints()[Index] + FVector(0,0,104);
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::DontSpawnIfColliding;
    if (GetWorld()->SpawnActor<ARisenZombie>(Origin, (-Origin).GetSafeNormal2D().Rotation(), Params))
    {
        ++Living;
        return true;
    }
    return false;
}

void AMoonGameMode::StartPlay()
{
    Super::StartPlay();
    MaxLiving = FMath::Clamp(MaxLiving, 1, 22);
    WakeRadius = FMath::Max(0.f, WakeRadius);
    for (int32 Index = 0; Index < FMath::Min(MaxLiving, 10); ++Index) SpawnAt(Index);
}

void AMoonGameMode::RegisterKill()
{
    Living = FMath::Max(0, Living - 1);
    const AMoonMage* Hero = Cast<AMoonMage>(UGameplayStatics::GetPlayerPawn(this, 0));
    if (Hero && Hero->IsAlive()) ++Kills;
}

void AMoonGameMode::Reinforce()
{
    const APawn* Hero = UGameplayStatics::GetPlayerPawn(this, 0);
    if (!Arena || !Hero) return;
    const TArray<FVector>& Points = Arena->GetSpawnPoints();
    int32 Pick = INDEX_NONE;
    float Best = -1.f;
    for (int32 I = 0; I < Points.Num(); ++I)
    {
        const float Range = FVector::Dist2D(Hero->GetActorLocation(), Points[I]);
        const int Tier = MageRules::SpawnPriority(Range, WakeRadius);
        if (Tier < 0) continue;
        bool bFree = true;
        for (TActorIterator<ARisenZombie> It(GetWorld()); It; ++It)
        {
            if (It->IsAlive() && FVector::Dist2D(Points[I], It->GetActorLocation()) < 240.f)
            {
                bFree = false;
                break;
            }
        }
        if (!bFree) continue;
        const float Score = FMath::FRand() + 2.f * Tier;
        if (Score > Best)
        {
            Best = Score;
            Pick = I;
        }
    }
    if (Pick != INDEX_NONE) SpawnAt(Pick);
}

void AMoonGameMode::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    const AMoonMage* Hero = Cast<AMoonMage>(UGameplayStatics::GetPlayerPawn(this, 0));
    if (!Hero || !Hero->IsAlive()) return;
    Elapsed += DeltaSeconds;
    ToNextSpawn -= DeltaSeconds;
    if (ToNextSpawn <= 0.f && Living < MaxLiving)
    {
        Reinforce();
        ToNextSpawn = FMath::Max(1.5f, 4.5f - Elapsed * 0.036f);
    }
}
