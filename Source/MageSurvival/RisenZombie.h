#pragma once
#include "CoreMinimal.h"
#include "CourtCharacter.h"
#include "RisenZombie.generated.h"

class AMoonMage;
class USphereComponent;

UCLASS()
class MAGESURVIVAL_API ARisenZombie : public ACourtCharacter
{
    GENERATED_BODY()

public:
    ARisenZombie();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual MageRules::Pose GetPose() const override { return Brain.State; }
    float GetHP() const { return Brain.HP; }
    bool IsAlive() const { return Brain.Alive(); }
    void ReceiveOrb(bool bDirect, float DistanceCm);
    bool ClawActive() const;
    float SwingProgress() const;

private:
    UFUNCTION()
    void OnContact(UPrimitiveComponent* Sender, AActor* Other, UPrimitiveComponent* Part,
        int32 Index, bool bSweep, const FHitResult& Sweep);

    void SetClaw(bool bEnabled);
    void CheckContact(AMoonMage* Hero);
    bool ClearPath(const FVector& End) const;
    void Approach(const AMoonMage& Hero);
    UPROPERTY(VisibleAnywhere)
    TObjectPtr<USphereComponent> Claw;

    MageRules::Enemy Brain;
};
