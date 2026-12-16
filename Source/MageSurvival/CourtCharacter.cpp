#include "CourtCharacter.h"
#include "ReferenceSkeleton.h"
#include "MageAnimInstance.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "UObject/UObjectGlobals.h"

DEFINE_LOG_CATEGORY_STATIC(LogMoonRig, Log, All);

ACourtCharacter::ACourtCharacter()
{
    PrimaryActorTick.bCanEverTick = true;
    GetMesh()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    GetMesh()->SetGenerateOverlapEvents(false);
    GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
    GetMesh()->bEnableUpdateRateOptimizations = false;
    GetCharacterMovement()->MaxStepHeight = 18.f;
    GetCharacterMovement()->bOrientRotationToMovement = false;
    GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
    GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
}

void ACourtCharacter::SetUpRig(bool bHero)
{
    // In -game BeginPlay can run before the asset registry finishes discovery.
    // The imported objects have fixed paths. Load the mesh before its AnimBP.
    const TCHAR* Model = bHero ? TEXT("Hero") : TEXT("Zombie");
    const TCHAR* MeshPath = bHero ? TEXT("/Game/Mage/Hero/Hero.Hero")
                                  : TEXT("/Game/Mage/Zombie/Zombie.Zombie");
    const TCHAR* AnimPath = bHero ? TEXT("/Game/Mage/ABP_Hero.ABP_Hero_C")
                                  : TEXT("/Game/Mage/ABP_Zombie.ABP_Zombie_C");
    USkeletalMesh* Asset = LoadObject<USkeletalMesh>(nullptr, MeshPath);
    if (!Asset)
    {
        UE_LOG(LogMoonRig, Error, TEXT("%s could not load skeletal mesh %s"), Model, MeshPath);
        return;
    }

    // Work in reference-pose component space. Importers differ in how they
    // preserve FBX axes and namespaces. The two supplied rigs differ 10x in size.
    const FReferenceSkeleton& Ref = Asset->GetRefSkeleton();
    auto Bone = [&](const TCHAR* Suffix) -> int32
    {
        for (int32 Index = 0; Index < Ref.GetNum(); ++Index)
        {
            if (Ref.GetBoneName(Index).ToString().EndsWith(Suffix)) return Index;
        }
        return INDEX_NONE;
    };
    const int32 L = Bone(TEXT("LeftShoulder")), R = Bone(TEXT("RightShoulder"));
    const int32 Hand = Bone(TEXT("RightHand")), Heel = Bone(TEXT("LeftToeBase")), Head = Bone(TEXT("Head"));
    if (L < 0 || R < 0 || Hand < 0 || Heel < 0 || Head < 0)
    {
        UE_LOG(LogMoonRig, Error, TEXT("%s is missing required bones in %s"), Model, MeshPath);
        return;
    }
    auto Point = [&](int32 Index)
    {
        FTransform Transform = Ref.GetRefBonePose()[Index];
        for (int32 Parent = Ref.GetParentIndex(Index); Parent >= 0; Parent = Ref.GetParentIndex(Parent))
        {
            Transform *= Ref.GetRefBonePose()[Parent];
        }
        return Transform.GetLocation();
    };
    const FVector Feet = Point(Heel);
    const double Height = Point(Head).Z - Feet.Z;
    if (Height < 1.e-3)
    {
        UE_LOG(LogMoonRig, Error, TEXT("%s has invalid standing height %.3f in %s"), Model, Height, MeshPath);
        return;
    }
    HandBone = Ref.GetBoneName(Hand);
    const double Scale = (bHero ? 148.0 : 189.0) / Height;
    const double Yaw = 90.0 - (Point(R) - Point(L)).Rotation().Yaw;
    GetMesh()->SetSkeletalMeshAsset(Asset);
    GetMesh()->SetRelativeScale3D(FVector(Scale));
    GetMesh()->SetRelativeLocationAndRotation(
        FVector(0, 0, -GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight() - Feet.Z * Scale),
        FRotator(0, Yaw, 0));

    UClass* Anim = LoadClass<UMageAnimInstance>(nullptr, AnimPath);
    if (!Anim)
    {
        UE_LOG(LogMoonRig, Error, TEXT("%s could not load animation class %s"), Model, AnimPath);
        return;
    }
    GetMesh()->SetAnimInstanceClass(Anim);
    if (!HasRig())
    {
        UE_LOG(LogMoonRig, Error, TEXT("%s failed to initialize %s on %s"), Model, AnimPath, MeshPath);
        return;
    }
    UE_LOG(LogMoonRig, Display, TEXT("Ready %s mesh=%s animation=%s"), Model, MeshPath, AnimPath);
}

FVector ACourtCharacter::RightPalm() const
{
    return GetMesh()->GetSocketLocation(HandBone);
}

bool ACourtCharacter::HasRig() const
{
    return !HandBone.IsNone() && GetMesh()->GetSkeletalMeshAsset() &&
        Cast<UMageAnimInstance>(GetMesh()->GetAnimInstance()) != nullptr;
}

void ACourtCharacter::Halt()
{
    ConsumeMovementInputVector();
    GetCharacterMovement()->StopMovementImmediately();
}
