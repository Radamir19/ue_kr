#include "RisenZombie.h"
#include "MoonGameMode.h"
#include "CollisionQueryParams.h"
#include "MoonMage.h"
#include "RitualArena.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"

ARisenZombie::ARisenZombie()
{
    AutoPossessAI = EAutoPossessAI::Disabled;
    bUseControllerRotationYaw = false;
    GetCharacterMovement()->bRunPhysicsWithNoController = true;
    GetCharacterMovement()->MaxAcceleration = 2200.f;
    GetCharacterMovement()->BrakingDecelerationWalking = 2300.f;
    GetCapsuleComponent()->InitCapsuleSize(36.f,102.f);
    GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
    GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_GameTraceChannel1, ECR_Ignore);

    Claw = CreateDefaultSubobject<USphereComponent>(TEXT("RightClaw"));
    Claw->SetupAttachment(GetMesh());
    Claw->InitSphereRadius(27.f);
    Claw->SetUsingAbsoluteScale(true);
    Claw->SetGenerateOverlapEvents(true);
    Claw->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Claw->SetCollisionObjectType(ECC_GameTraceChannel1);
    Claw->SetCollisionResponseToAllChannels(ECR_Ignore);
    Claw->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
    Claw->SetCanEverAffectNavigation(false);
}

void ARisenZombie::BeginPlay()
{
    Super::BeginPlay();
    SetUpRig(false);
    if (!HasRig()) return;
    Claw->AttachToComponent(GetMesh(), FAttachmentTransformRules::SnapToTargetNotIncludingScale, HandBone);
    Claw->SetWorldScale3D(FVector::OneVector);
    Claw->OnComponentBeginOverlap.AddDynamic(this, &ARisenZombie::OnContact);
}

bool ARisenZombie::ClawActive() const
{
    return Claw->GetCollisionEnabled() != ECollisionEnabled::NoCollision;
}

float ARisenZombie::SwingProgress() const
{
    return Brain.State == MageRules::Pose::Attack ? Brain.Elapsed / MageRules::SwingLength : 0.f;
}

void ARisenZombie::SetClaw(bool bEnabled)
{
    if (ClawActive() != bEnabled)
        Claw->SetCollisionEnabled(bEnabled ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
}

bool ARisenZombie::ClearPath(const FVector& End) const
{
    return !GetWorld()->LineTraceTestByObjectType(GetActorLocation(), End, FCollisionObjectQueryParams(ECC_WorldStatic));
}

void ARisenZombie::CheckContact(AMoonMage* Hero)
{
    if (Hero && Hero->IsAlive() && ClawActive() && Brain.CanHit() &&
        ClearPath(Hero->GetActorLocation()) && Brain.HitOnce())
    {
        Hero->ReceiveClaw();
        SetClaw(false);
    }
}

void ARisenZombie::OnContact(UPrimitiveComponent*, AActor* Other, UPrimitiveComponent* Part,
    int32, bool, const FHitResult&)
{
    AMoonMage* Hero = Cast<AMoonMage>(Other);
    if (Hero && Part == Hero->GetCapsuleComponent()) CheckContact(Hero);
}

void ARisenZombie::ReceiveOrb(bool bDirect, float DistanceCm)
{
    if (!Brain.Impact(bDirect, DistanceCm)) return;
    SetClaw(false);
    Halt();
    if (!IsAlive())
    {
        GetCharacterMovement()->DisableMovement();
        GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        if (AMoonGameMode* Mode = GetWorld()->GetAuthGameMode<AMoonGameMode>()) Mode->RegisterKill();
        SetLifeSpan(MageRules::ZombieFall + 1.f);
    }
}

void ARisenZombie::Approach(const AMoonMage& Hero)
{
    const AMoonGameMode* Mode = GetWorld()->GetAuthGameMode<AMoonGameMode>();
    const FVector Here = GetActorLocation();
    const FVector Goal = Hero.GetActorLocation();
    const FVector Waypoint = Mode && Mode->GetArena() ? Mode->GetArena()->NextWaypoint(Here, Goal) : Goal;
    FVector Heading = (Waypoint - Here).GetSafeNormal2D();

    // Steer around other bodies. A small tangential component breaks a queue
    // behind a stationary enemy without removing a single pawn collision.
    FVector Separation = FVector::ZeroVector;
    for (TActorIterator<ARisenZombie> It(GetWorld()); It; ++It)
    {
        if (*It == this || !It->IsAlive()) continue;
        const FVector Delta = Here - It->GetActorLocation();
        const double Distance = Delta.Size2D();
        if (Distance >= 125.) continue;
        const FVector Away = Delta.GetSafeNormal2D();
        const double Amount = (125. - Distance) / 53.;
        Separation += Away * (0.65 * Amount);
        if (FVector::DotProduct(Away, Heading) < -0.75)
            Separation += FVector(-Heading.Y, Heading.X, 0) * (1.3 * Amount);
    }
    Heading = (Heading + Separation).GetSafeNormal2D();
    GetCharacterMovement()->MaxWalkSpeed = Brain.Enraged ? MageRules::RunSpeed : MageRules::WalkSpeed;
    SetActorRotation(Heading.Rotation());
    AddMovementInput(Heading, 1.f, true);
}

void ARisenZombie::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!IsAlive()) return;
    AMoonMage* Hero = Cast<AMoonMage>(UGameplayStatics::GetPlayerPawn(this, 0));
    if (!Hero || !Hero->IsAlive())
    {
        SetClaw(false);
        Halt();
        if (Brain.State != MageRules::Pose::Idle) Brain.Change(MageRules::Pose::Idle);
        return;
    }
    const AMoonGameMode* Mode = GetWorld()->GetAuthGameMode<AMoonGameMode>();
    if (!Mode) return;
    const FVector Offset = Hero->GetActorLocation() - GetActorLocation();
    const float Distance = Offset.Size2D();
    const bool bCanStrike = Distance <= MageRules::Reach && ClearPath(Hero->GetActorLocation());
    const MageRules::Pose Before = Brain.State;
    Brain.Tick(DeltaSeconds, Distance, Mode->WakeRadius, bCanStrike);

    if (Brain.State == MageRules::Pose::Attack && Before != Brain.State)
    {
        Halt();
        SetActorRotation(Offset.GetSafeNormal2D().Rotation()); // lock direction during the swing
    }
    SetClaw(Brain.CanHit() && HasRig());
    if (ClawActive() && Claw->IsOverlappingComponent(Hero->GetCapsuleComponent())) CheckContact(Hero);
    if (Brain.State == MageRules::Pose::Forward || Brain.State == MageRules::Pose::Run) Approach(*Hero);
}
