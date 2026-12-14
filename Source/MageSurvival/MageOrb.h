#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MageOrb.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UPointLightComponent;
class UProjectileMovementComponent;
class USphereComponent;
class UStaticMeshComponent;

/** One flying collider. After impact only the short-lived light and embers remain. */
UCLASS()
class MAGESURVIVAL_API AMageOrb : public AActor
{
    GENERATED_BODY()

public:
    AMageOrb();
    static constexpr float Radius = 14.f;
    static constexpr float Speed = 1850.f;

    // Also accepts an immediate hit on the path from the caster's chest to their palm.
    UFUNCTION()
    void Impact(const FHitResult& Hit);

    virtual void Tick(float DeltaSeconds) override;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    void ApplyBlast(const FVector& Origin, AActor* Direct);
    void AnimateFlame();
    void IgnoreCaster(bool bIgnore);

    UPROPERTY(VisibleAnywhere)
    TObjectPtr<USphereComponent> Collider;

    UPROPERTY(VisibleAnywhere)
    TObjectPtr<UProjectileMovementComponent> Flight;

    UPROPERTY(VisibleAnywhere)
    TObjectPtr<UStaticMeshComponent> Core;

    UPROPERTY(VisibleAnywhere)
    TObjectPtr<UInstancedStaticMeshComponent> Embers;

    UPROPERTY(VisibleAnywhere)
    TObjectPtr<UPointLightComponent> Light;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> CoreMaterial;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> EmberMaterial;

    FVector LaunchPoint = FVector::ZeroVector;
    TArray<FTransform> Instances;
    TArray<FVector> SparkPaths;
    float Age = 0.f;
    bool bExploded = false;
};
