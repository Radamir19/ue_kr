#include "MoonMage.h"
#include "MageOrb.h"
#include "Camera/CameraComponent.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "GameFramework/Controller.h"
#include "Components/CapsuleComponent.h"
#include "Components/InputComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "Kismet/GameplayStatics.h"

AMoonMage::AMoonMage()
{
    GetCapsuleComponent()->InitCapsuleSize(36.f, 90.f);
    GetCapsuleComponent()->SetGenerateOverlapEvents(true);
    GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_GameTraceChannel1, ECR_Overlap);
    bUseControllerRotationYaw = true;
    GetCharacterMovement()->MaxWalkSpeed = 350.f;
    GetCharacterMovement()->MaxAcceleration = 3000.f;
    GetCharacterMovement()->BrakingDecelerationWalking = 2600.f;

    Boom = CreateDefaultSubobject<USpringArmComponent>(TEXT("Shoulder"));
    Boom->SetupAttachment(GetRootComponent());
    Boom->bUsePawnControlRotation = true;
    Boom->TargetArmLength = 340.f;
    Boom->TargetOffset = FVector(0,0,66);
    Boom->SocketOffset = FVector(0,54,0);
    Boom->ProbeSize = 12.f;
    View = CreateDefaultSubobject<UCameraComponent>(TEXT("View"));
    View->SetupAttachment(Boom, USpringArmComponent::SocketName);
    View->FieldOfView = 83.f;

    Charge = CreateDefaultSubobject<UPointLightComponent>(TEXT("GatherLight"));
    Charge->SetupAttachment(GetMesh());
    Charge->SetIntensityUnits(ELightUnits::Lumens);
    Charge->SetLightColor(FLinearColor(1.f,0.27f,0.035f));
    Charge->SetAttenuationRadius(255.f);
    Charge->SetCastShadows(false);
    Charge->SetIntensity(0.f);
}

void AMoonMage::BeginPlay()
{
    Super::BeginPlay();
    SetUpRig(true);
    if (HasRig())
    {
        Charge->AttachToComponent(GetMesh(), FAttachmentTransformRules::SnapToTargetNotIncludingScale, HandBone);
    }
}

void AMoonMage::SetupPlayerInputComponent(UInputComponent* Input)
{
    Super::SetupPlayerInputComponent(Input);
    Input->BindAxis("Forward", this, &AMoonMage::Forward);
    Input->BindAxis("Strafe", this, &AMoonMage::Strafe);
    Input->BindAxis("Yaw", this, &AMoonMage::LookHorizontal);
    Input->BindAxis("Pitch", this, &AMoonMage::LookVertical);
    Input->BindAction("Cast", IE_Pressed, this, &AMoonMage::BeginCast);
    Input->BindAction("Restart", IE_Pressed, this, &AMoonMage::RestartRound);
}

void AMoonMage::Forward(float Axis)
{
    if (!IsAlive() || Spell.Active) return;
    GetCharacterMovement()->MaxWalkSpeed = Axis < 0.f ? 268.f : 350.f;
    AddMovementInput(GetActorForwardVector(), Axis);
}

void AMoonMage::Strafe(float Axis)
{
    if (IsAlive() && !Spell.Active) AddMovementInput(GetActorRightVector(), Axis);
}

void AMoonMage::LookHorizontal(float Axis) { if (IsAlive()) AddControllerYawInput(Axis); }
void AMoonMage::LookVertical(float Axis) { if (IsAlive()) AddControllerPitchInput(Axis); }

MageRules::Pose AMoonMage::GetPose() const
{
    if (!IsAlive()) return MageRules::Pose::Dead;
    if (Spell.Active) return MageRules::Pose::Attack;
    const FVector VelocityLocal = GetActorTransform().InverseTransformVectorNoScale(GetVelocity());
    return MageRules::Travel(VelocityLocal.X, VelocityLocal.Y);
}

void AMoonMage::BeginCast()
{
    if (IsAlive() && Spell.Begin()) Halt();
}

void AMoonMage::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    Flash = FMath::Max(0.f, Flash - 3.5f * DeltaSeconds);
    SafeTime = FMath::Max(0.f, SafeTime - DeltaSeconds);
    if (!IsAlive())
    {
        TimeDead += DeltaSeconds;
        return;
    }
    if (!Spell.Active) return;
    if (Spell.Tick(DeltaSeconds)) Release();
    Charge->SetIntensity(Spell.Released ? 0.f : 950.f * Spell.Elapsed / MageRules::ReleaseAt);
}

float AMoonMage::SpellProgress() const
{
    return Spell.Active ? Spell.Elapsed / MageRules::CastLength : 1.f;
}

void AMoonMage::Release()
{
    // First determine the reticle target, then sweep to the actual animated hand.
    // The camera is offset, and the hand may extend through a wall or a nearby zombie.
    FVector Eye;
    FRotator Facing;
    if (Controller) Controller->GetPlayerViewPoint(Eye, Facing);
    else GetActorEyesViewPoint(Eye, Facing);
    const FVector Far = Eye + Facing.Vector() * 9000.f;
    FCollisionQueryParams Filter(SCENE_QUERY_STAT(MageAim), false, this);
    FHitResult Aim;
    const FVector Target = GetWorld()->LineTraceSingleByChannel(Aim, Eye, Far, ECC_Visibility, Filter)
        ? Aim.ImpactPoint : Far;
    const FVector Chest = GetActorLocation() + FVector(0,0,28);
    const FVector Hand = RightPalm();
    FHitResult Near;
    const bool bBlocked = GetWorld()->SweepSingleByChannel(Near, Chest, Hand, FQuat::Identity,
        ECC_Visibility, FCollisionShape::MakeSphere(AMageOrb::Radius), Filter);
    const FVector Origin = bBlocked ? Near.Location : Hand;
    FVector Direction = (Target - Origin).GetSafeNormal();
    if (FVector::DotProduct(Direction, Facing.Vector()) <= 0.) Direction = Facing.Vector();

    FActorSpawnParameters Params;
    Params.Owner = this;
    Params.Instigator = this;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    AMageOrb* Orb = GetWorld()->SpawnActor<AMageOrb>(Origin, Direction.Rotation(), Params);
    if (Orb && bBlocked) Orb->Impact(Near);
}

void AMoonMage::ReceiveClaw()
{
    if (!IsAlive() || SafeTime > 0.f) return;
    Health = FMath::Max(0.f, Health - MageRules::HitDamage);
    SafeTime = 0.55f;
    Flash = 1.f;
    if (!IsAlive())
    {
        Spell.Active = false;
        Charge->SetIntensity(0.f);
        bUseControllerRotationYaw = false;
        Halt();
        GetCharacterMovement()->DisableMovement();
        GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Boom->TargetArmLength = 455.f;
    }
}

void AMoonMage::RestartRound()
{
    if (CanRestart()) UGameplayStatics::OpenLevel(this, FName(*UGameplayStatics::GetCurrentLevelName(this)));
}
