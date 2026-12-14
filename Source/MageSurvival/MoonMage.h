#pragma once
#include "CoreMinimal.h"
#include "CourtCharacter.h"
#include "MoonMage.generated.h"

class UCameraComponent;
class USpringArmComponent;
class UPointLightComponent;

UCLASS()
class MAGESURVIVAL_API AMoonMage : public ACourtCharacter
{
    GENERATED_BODY()

public:
    AMoonMage();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void SetupPlayerInputComponent(UInputComponent* Input) override;
    virtual MageRules::Pose GetPose() const override;

    void BeginCast();
    void ReceiveClaw();
    bool IsAlive() const { return Health > 0.f; }
    float GetHP() const { return Health; }
    float HurtFlash() const { return Flash; }
    float SpellProgress() const;
    bool CanRestart() const { return !IsAlive() && TimeDead >= MageRules::HeroFall + 0.1f; }

private:
    void Forward(float Axis);
    void Strafe(float Axis);
    void LookHorizontal(float Axis);
    void LookVertical(float Axis);
    void Release();
    void RestartRound();
    UPROPERTY(VisibleAnywhere)
    TObjectPtr<USpringArmComponent> Boom;
    UPROPERTY(VisibleAnywhere)
    TObjectPtr<UCameraComponent> View;
    UPROPERTY(VisibleAnywhere)
    TObjectPtr<UPointLightComponent> Charge;

    MageRules::Cast Spell;
    float Health = 100.f;
    float TimeDead = 0.f;
    float Flash = 0.f;
    float SafeTime = 0.f;
};
