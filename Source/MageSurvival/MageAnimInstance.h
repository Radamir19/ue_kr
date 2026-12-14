#pragma once
#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "MageAnimInstance.generated.h"

UCLASS(Transient, Blueprintable)
class MAGESURVIVAL_API UMageAnimInstance : public UAnimInstance
{
    GENERATED_BODY()

public:
    virtual void NativeUpdateAnimation(float DeltaSeconds) override;

    UPROPERTY(BlueprintReadOnly, Category="Pose")
    bool bForward = false;
    UPROPERTY(BlueprintReadOnly, Category="Pose")
    bool bBack = false;
    UPROPERTY(BlueprintReadOnly, Category="Pose")
    bool bLeft = false;
    UPROPERTY(BlueprintReadOnly, Category="Pose")
    bool bRight = false;
    UPROPERTY(BlueprintReadOnly, Category="Pose")
    bool bRun = false;
    UPROPERTY(BlueprintReadOnly, Category="Pose")
    bool bAttack = false;
    UPROPERTY(BlueprintReadOnly, Category="Pose")
    bool bDead = false;
    UPROPERTY(BlueprintReadOnly, Category="Pose")
    bool bStunned = false;
};
