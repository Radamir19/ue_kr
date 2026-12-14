#include "MageAnimInstance.h"
#include "CourtCharacter.h"

void UMageAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
    Super::NativeUpdateAnimation(DeltaSeconds);
    using MageRules::Pose;
    const ACourtCharacter* Character = Cast<ACourtCharacter>(TryGetPawnOwner());
    const Pose Current = Character ? Character->GetPose() : Pose::Idle;
    bForward = Current == Pose::Forward;
    bBack = Current == Pose::Back;
    bLeft = Current == Pose::Left;
    bRight = Current == Pose::Right;
    bRun = Current == Pose::Run;
    bAttack = Current == Pose::Attack;
    bDead = Current == Pose::Dead;
    bStunned = Current == Pose::Stunned;
}
