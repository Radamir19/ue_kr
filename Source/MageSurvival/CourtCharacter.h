#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "MageRules.h"
#include "CourtCharacter.generated.h"

UCLASS(Abstract)
class MAGESURVIVAL_API ACourtCharacter : public ACharacter
{
    GENERATED_BODY()

public:
    ACourtCharacter();
    virtual MageRules::Pose GetPose() const { return MageRules::Pose::Idle; }
    bool HasRig() const;
    FVector RightPalm() const;
protected:
    void SetUpRig(bool bHero);
    void Halt();
    FName HandBone;
};
