#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RitualArena.generated.h"

class UStaticMesh;

/** The courtyard is created by the game mode before it spawns any pawns. */
UCLASS()
class MAGESURVIVAL_API ARitualArena : public AActor
{
    GENERATED_BODY()

public:
    ARitualArena();

    /** World positions on the ground. Add capsule half-height when spawning. */
    const TArray<FVector>& GetSpawnPoints() const { return SpawnPoints; }

    /** World-space steering goal around static cover, at the caller's height. */
    FVector NextWaypoint(const FVector& Start, const FVector& Target) const;

protected:
    virtual void PostInitializeComponents() override;

private:
    void BuildScenery();

    UPROPERTY()
    TObjectPtr<UStaticMesh> BlockMesh;

    UPROPERTY()
    TObjectPtr<UStaticMesh> GlobeMesh;

    TArray<FVector> SpawnPoints;
};
