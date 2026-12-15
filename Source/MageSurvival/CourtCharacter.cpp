#include "CourtCharacter.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "AssetRegistry/AssetData.h"
#include "ReferenceSkeleton.h"
#include "MageAnimInstance.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Modules/ModuleManager.h"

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

namespace
{
    USkeletalMesh* FindMesh(const FString& Folder)
    {
        IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
        TArray<FAssetData> Items;
        Registry.GetAssetsByPath(FName(*Folder), Items, true);
#if WITH_EDITOR
        if (Items.IsEmpty())
        {
            Registry.ScanPathsSynchronous({Folder}, true);
            Registry.GetAssetsByPath(FName(*Folder), Items, true);
        }
#endif
        for (const FAssetData& Item : Items)
        {
            if (Item.AssetClassPath == USkeletalMesh::StaticClass()->GetClassPathName())
            {
                return Cast<USkeletalMesh>(Item.GetAsset());
            }
        }
        return nullptr;
    }
}

void ACourtCharacter::SetUpRig(bool bHero)
{
    const FString Model = bHero ? TEXT("Hero") : TEXT("Zombie");
    const FString Path = FString::Printf(TEXT("/Game/Mage/ABP_%s.ABP_%s_C"), *Model, *Model);
    UClass* Anim = LoadClass<UMageAnimInstance>(nullptr, *Path);
    USkeletalMesh* Asset = FindMesh(TEXT("/Game/Mage/") + Model);
    if (!Anim || !Asset)
    {
        UE_LOG(LogTemp, Error, TEXT("Missing %s mesh or Animation Blueprint. Run Launch.command first."), *Model);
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
        UE_LOG(LogTemp, Error, TEXT("Mixamo bones missing in %s"), *Model);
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
        UE_LOG(LogTemp, Error, TEXT("Invalid standing height in %s"), *Model);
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
    GetMesh()->SetAnimInstanceClass(Anim);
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
