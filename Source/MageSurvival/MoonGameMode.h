#pragma once
#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "MoonGameMode.generated.h"

class ARitualArena;
class ARisenZombie;
class APlayerStart;

UCLASS(Config=Game)
class MAGESURVIVAL_API AMoonGameMode : public AGameModeBase
{
    GENERATED_BODY()

public:
    AMoonGameMode();
    virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
    virtual AActor* ChoosePlayerStart_Implementation(AController* Player) override;
    virtual void StartPlay() override;
    virtual void Tick(float DeltaSeconds) override;

    UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Survival", meta=(ClampMin="0", Units="cm"))
    float WakeRadius = 1550.f;

    UPROPERTY(Config, EditAnywhere, Category="Survival", meta=(ClampMin="1", ClampMax="22"))
    int32 MaxLiving = 14;

    int32 GetKills() const { return Kills; }
    float SurvivalTime() const { return Elapsed; }
    ARitualArena* GetArena() const { return Arena; }
    void RegisterKill();

private:
    bool SpawnAt(int32 Index);
    void Reinforce();
    UPROPERTY(Transient)
    TObjectPtr<ARitualArena> Arena;
    UPROPERTY(Transient)
    TObjectPtr<APlayerStart> Start;

    int32 Kills = 0;
    int32 Living = 0;
    float Elapsed = 0.f;
    float ToNextSpawn = 6.f;
};
