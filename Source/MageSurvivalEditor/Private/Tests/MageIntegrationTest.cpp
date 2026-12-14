#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "MageAnimInstance.h"
#include "MageOrb.h"
#include "MageRules.h"
#include "MoonGameMode.h"
#include "MoonMage.h"
#include "RisenZombie.h"
#include "RitualArena.h"
#include "Components/CapsuleComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Editor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "HAL/PlatformTime.h"
#include "InputCoreTypes.h"
#include "InputKeyEventArgs.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Tests/AutomationEditorCommon.h"

namespace MoonCourtTest
{
    void Click(APlayerController& Controller, bool bPressed)
    {
        Controller.InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::LeftMouseButton,
            bPressed ? IE_Pressed : IE_Released, bPressed ? 1.f : 0.f));
    }

    class FPlayCourt final : public IAutomationLatentCommand
    {
    public:
        explicit FPlayCourt(FAutomationTestBase& InTest) : Test(InTest) {}

        bool Update() override
        {
            using MageRules::Pose;
            if (Started == 0.) Started = FPlatformTime::Seconds();
            if (FPlatformTime::Seconds() - Started > 75.)
            {
                Test.AddError(FString::Printf(TEXT("MoonCourt PIE timed out in stage %d"), static_cast<int32>(Stage)));
                return true;
            }
            UWorld* World = GEditor ? GEditor->PlayWorld : nullptr;
            AMoonGameMode* Mode = World ? World->GetAuthGameMode<AMoonGameMode>() : nullptr;
            APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
            AMoonMage* Hero = PC ? Cast<AMoonMage>(PC->GetPawn()) : nullptr;
            if (!Mode || !Mode->GetArena() || !PC || !PC->PlayerInput || !Hero || !Hero->HasActorBegunPlay()) return false;
            const double Now = World->GetTimeSeconds();
            if (Stage == EStage::Setup)
            {
                // Pick the sentry on the central lane and an initially distant bystander.
                for (TActorIterator<ARisenZombie> It(World); It; ++It)
                {
                    const FVector P = It->GetActorLocation();
                    if (P.X > 500 && P.X < 1200 && FMath::Abs(P.Y) < 60) Target = *It;
                    else if (It->GetPose() == Pose::Idle && P.Size2D() > 1650) Bystander = *It;
                }
                if (!Target.IsValid() || !Bystander.IsValid()) return false;
                ARitualArena* Arena = Mode->GetArena();
                Test.TestTrue(TEXT("Arena includes spawn points and directional lighting"),
                    Arena->GetSpawnPoints().Num() >= 18 && Arena->FindComponentByClass<UDirectionalLightComponent>());
                if (!Test.TestTrue(TEXT("Both imported rigs and animation classes are live"),
                    Hero->HasRig() && Target->HasRig() && Bystander->HasRig())) return true;
                USkeletalMeshComponent* Mesh = Target->GetMesh();
                for (int32 Index = 0; Index < Mesh->GetNumBones(); ++Index)
                {
                    const FName Bone = Mesh->GetBoneName(Index);
                    if (Bone.ToString().EndsWith(TEXT("Head"))) Head = Bone;
                }
                if (!Test.TestFalse(TEXT("Zombie has a head joint"), Head.IsNone())) return true;
                Test.TestEqual(TEXT("No kills at spawn"), Mode->GetKills(), 0);
                InitialHealth = Hero->GetHP();
                PC->SetControlRotation(FRotator(-3., -2.9, 0.));
                Stage = EStage::Aim;
                StageStart = Now;
                return false;
            }

            ARisenZombie* Second = Bystander.Get();
            if (!Second || (!Target.IsValid() && !bFinishedFall))
            {
                Test.AddError(TEXT("A test zombie disappeared before finishing its animation"));
                return true;
            }
            auto* CasterAnim = Cast<UMageAnimInstance>(Hero->GetMesh()->GetAnimInstance());
            auto* SecondAnim = Cast<UMageAnimInstance>(Second->GetMesh()->GetAnimInstance());
            if (!CasterAnim || !SecondAnim)
            {
                Test.AddError(TEXT("Missing animation instance during PIE"));
                return true;
            }
            if (Stage == EStage::Aim)
            {
                if (Now - StageStart < 0.25 || Target->GetVelocity().X >= -30.) return false;
                Test.TestTrue(TEXT("Nearby zombie advances while distant one stays idle"),
                    Target->GetPose() == Pose::Forward && Second->GetPose() == Pose::Idle);
                // Only change this PIE instance. Put the idle bystander beside the
                // projectile path, outside its reduced perception range but inside the blast.
                Mode->WakeRadius = 100.f;
                Second->SetActorLocation(Target->GetActorLocation() + FVector(0,200,0),
                    false, nullptr, ETeleportType::TeleportPhysics);
                PalmAtRest = Hero->RightPalm();
                PC->SetControlRotation(FRotator(-3., -2.9, 0.));
                Click(*PC, true);
                Stage = EStage::Cast;
                StageStart = Now;
                return false;
            }
            if (Stage == EStage::Cast)
            {
                if (Hero->GetPose() == Pose::Attack && !bReleasedMouse)
                {
                    Click(*PC, false);
                    bReleasedMouse = true;
                }
                if (CasterAnim->bAttack && FVector::Dist(Hero->RightPalm(), PalmAtRest) > 40.)
                    bMovedHand = true;
                TActorIterator<AMageOrb> It(World);
                if (!It)
                {
                    const UPointLightComponent* Charge = Hero->FindComponentByClass<UPointLightComponent>();
                    if (Charge && Charge->Intensity > 0.f && CasterAnim->bAttack)
                        bCharged = true;
                    if (Now - StageStart > 3.)
                    {
                        Test.AddError(TEXT("Simulated left click did not launch a projectile"));
                        return true;
                    }
                    return false;
                }
                Orb = *It;
                ++It;
                Test.TestFalse(TEXT("Exactly one projectile"), static_cast<bool>(It));
                Test.TestTrue(TEXT("Animated cast charges before release"), bReleasedMouse && bCharged &&
                    Hero->SpellProgress() * MageRules::CastLength >= MageRules::ReleaseAt - 0.001f);
                const UStaticMeshComponent* Core = Orb->FindComponentByClass<UStaticMeshComponent>();
                const USphereComponent* Collider = Orb->FindComponentByClass<USphereComponent>();
                const UProjectileMovementComponent* Flight = Orb->FindComponentByClass<UProjectileMovementComponent>();
                Test.TestTrue(TEXT("Live projectile has collision and dynamic material"),
                    Orb->GetInstigator() == Hero && Collider && Collider->GetCollisionEnabled() != ECollisionEnabled::NoCollision &&
                    Flight && Flight->Velocity.X > 0. && Core && Cast<UMaterialInstanceDynamic>(Core->GetMaterial(0)));
                Stage = EStage::Flight;
                StageStart = Now;
                return false;
            }
            if (Stage == EStage::Flight)
            {
                if (CasterAnim->bAttack && FVector::Dist(Hero->RightPalm(), PalmAtRest) > 40.)
                    bMovedHand = true;
                if (Target->IsAlive())
                {
                    if (Now - StageStart < 2.) return false;
                    Test.AddError(TEXT("The orb missed the central zombie"));
                    return true;
                }
                Test.TestTrue(TEXT("SpellCast moves the actual hand joint"), bMovedHand);
                Test.TestTrue(TEXT("Direct impact is lethal and counted exactly once"),
                    Target->GetHP() == 0.f && Target->GetPose() == Pose::Dead && Mode->GetKills() == 1);
                const USphereComponent* Collider = Orb.IsValid() ? Orb->FindComponentByClass<USphereComponent>() : nullptr;
                Test.TestTrue(TEXT("Explosion has already disabled its collider"),
                    Collider && Collider->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
                Test.TestTrue(TEXT("Nearby enemy survives blast and stops"),
                    Second->GetPose() == Pose::Stunned && Second->GetHP() > 0.f &&
                    Second->GetHP() < 100.f && Second->GetVelocity().IsNearlyZero());
                FellAt = Target->GetActorLocation();
                Stage = EStage::Pursuit;
                StageStart = Now;
                return false;
            }
            if (Stage == EStage::Pursuit)
            {
                if (!bFinishedFall && Now - StageStart >= MageRules::ZombieFall + 0.1)
                {
                    const USkeletalMeshComponent* Mesh = Target->GetMesh();
                    const auto* Fallen = Cast<UMageAnimInstance>(Mesh->GetAnimInstance());
                    Test.TestTrue(TEXT("FallBack finishes lying down without capsule drift"),
                        Fallen && Fallen->bDead && Mesh->GetSocketLocation(Head).Z < 60. &&
                        Target->GetVelocity().IsNearlyZero() && Target->GetActorLocation().Equals(FellAt, 1.) &&
                        Target->GetCapsuleComponent()->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
                    Test.TestFalse(TEXT("Burst actor expired"), Orb.IsValid());
                    bFinishedFall = true;
                }
                if (SecondAnim->bRun && Second->GetVelocity().Size2D() > MageRules::WalkSpeed &&
                    FVector::Dist2D(Hero->GetActorLocation(), Second->GetActorLocation()) > Mode->WakeRadius)
                    bRushed = true;
                if (Second->GetPose() != Pose::Attack)
                {
                    if (Now - StageStart < 9.) return false;
                    Test.AddError(TEXT("Splash survivor never reached melee range"));
                    return true;
                }
                Test.TestTrue(TEXT("Splash survivor ran from outside its wake radius"), bRushed);
                Test.TestTrue(TEXT("Player undamaged before the attack and claw initially off"),
                    Hero->GetHP() == InitialHealth && !Second->ClawActive());
                Stage = EStage::Melee;
                return false;
            }

            if (Stage == EStage::Defeat)
            {
                if (Hero->IsAlive())
                {
                    if (Now - StageStart < 16.) return false;
                    Test.AddError(TEXT("Repeated melee attacks failed to defeat a stationary player"));
                    return true;
                }
                Test.TestFalse(TEXT("Restart stays locked until Death completes"), Hero->CanRestart());
                FellAt = Hero->GetActorLocation();
                StageStart = Now;
                Stage = EStage::LastPose;
                return false;
            }
            if (Stage == EStage::LastPose)
            {
                if (Now - StageStart < MageRules::HeroFall + 0.3) return false;
                const USkeletalMeshComponent* Mesh = Hero->GetMesh();
                FName HeadJoint;
                for (int32 Index = 0; Index < Mesh->GetNumBones(); ++Index)
                {
                    const FName Bone = Mesh->GetBoneName(Index);
                    if (Bone.ToString().EndsWith(TEXT("Head"))) HeadJoint = Bone;
                }
                Test.TestTrue(TEXT("Hero finishes Death lying still before allowing restart"),
                    Hero->CanRestart() && CasterAnim->bDead && !HeadJoint.IsNone() &&
                    Mesh->GetSocketLocation(HeadJoint).Z < 60. && Hero->GetVelocity().IsNearlyZero() &&
                    Hero->GetActorLocation().Equals(FellAt, 1.) && !Second->ClawActive());
                return true;
            }
            const float Elapsed = Second->SwingProgress() * MageRules::SwingLength;
            if (Hero->GetHP() != InitialHealth && !bHit)
            {
                Test.TestTrue(TEXT("Claw contact is inside HitRight's damage window"),
                    SecondAnim->bAttack && Elapsed >= MageRules::ClawOn - 0.001f &&
                    Elapsed < MageRules::ClawOff + World->GetDeltaSeconds());
                bHit = true;
            }
            if (Second->GetPose() == Pose::Attack && Elapsed < MageRules::ClawOff + 0.4f) return false;
            Test.TestTrue(TEXT("Exactly one hit from this swing, collision off during recovery"),
                bHit && Hero->GetHP() == InitialHealth - MageRules::HitDamage && !Second->ClawActive());
            Test.TestTrue(TEXT("Observed full death animation"), bFinishedFall);
            Stage = EStage::Defeat;
            StageStart = Now;
            return false;
        }

    private:
        enum class EStage { Setup, Aim, Cast, Flight, Pursuit, Melee, Defeat, LastPose };
        FAutomationTestBase& Test;
        EStage Stage = EStage::Setup;
        double Started = 0.;
        double StageStart = 0.;
        TWeakObjectPtr<ARisenZombie> Target, Bystander;
        TWeakObjectPtr<AMageOrb> Orb;
        FVector PalmAtRest = FVector::ZeroVector;
        FVector FellAt = FVector::ZeroVector;
        FName Head;
        float InitialHealth = 0.f;
        bool bReleasedMouse = false;
        bool bCharged = false;
        bool bMovedHand = false;
        bool bFinishedFall = false;
        bool bRushed = false;
        bool bHit = false;
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMageCourtIntegrationTest, "MageSurvival.Integration.MoonCourt",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMageCourtIntegrationTest::RunTest(const FString& Parameters)
{
    if (!GEditor || GEditor->PlayWorld)
    {
        AddError(TEXT("Run MoonCourt automation from outside PIE"));
        return false;
    }
    ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/Mage/MoonCourt")));
    ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
    ADD_LATENT_AUTOMATION_COMMAND(MoonCourtTest::FPlayCourt(*this));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}

#endif
