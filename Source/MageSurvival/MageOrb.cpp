#include "MageOrb.h"

#include "MageRules.h"
#include "RisenZombie.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Components/CapsuleComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

namespace MageFlame
{
    constexpr float BurstSeconds = 0.46f;
    constexpr int32 EmberCount = 24;
}

AMageOrb::AMageOrb()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PostPhysics;
    SpawnCollisionHandlingMethod = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    InitialLifeSpan = 5.f; // Covers the 90 m reticle trace even on a diagonal.

    Collider = CreateDefaultSubobject<USphereComponent>(TEXT("OrbCollider"));
    SetRootComponent(Collider);
    Collider->InitSphereRadius(Radius);
    Collider->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    Collider->SetCollisionObjectType(ECC_WorldDynamic);
    Collider->SetCollisionResponseToAllChannels(ECR_Ignore);
    Collider->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
    Collider->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
    Collider->SetGenerateOverlapEvents(false);
    Collider->SetCanEverAffectNavigation(false);

    Flight = CreateDefaultSubobject<UProjectileMovementComponent>(TEXT("Flight"));
    Flight->SetUpdatedComponent(Collider);
    Flight->Velocity = FVector::ForwardVector * Speed;
    Flight->bInitialVelocityInLocalSpace = true;
    Flight->InitialSpeed = Flight->MaxSpeed = Speed;
    Flight->ProjectileGravityScale = 0.f;
    Flight->bSweepCollision = true;
    Flight->bShouldBounce = false;
    Flight->bRotationFollowsVelocity = true;

    static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    Core = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Flame"));
    Embers = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Embers"));
    UStaticMeshComponent* const Parts[] = {Core.Get(), Embers.Get()};
    for (UStaticMeshComponent* Part : Parts)
    {
        Part->SetupAttachment(Collider);
        Part->SetMobility(EComponentMobility::Movable);
        Part->SetStaticMesh(Sphere.Object);
        Part->SetCastShadow(false);
        Part->SetGenerateOverlapEvents(false);
        Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Part->SetCanEverAffectNavigation(false);
    }

    Light = CreateDefaultSubobject<UPointLightComponent>(TEXT("Firelight"));
    Light->SetupAttachment(Collider);
    Light->SetMobility(EComponentMobility::Movable);
    Light->SetCastShadows(false);
    Light->SetIntensityUnits(ELightUnits::Lumens);
    Light->SetLightColor(FLinearColor(1.f, 0.21f, 0.04f));
    Light->SetAttenuationRadius(400.f);
}

void AMageOrb::IgnoreCaster(bool bIgnore)
{
    if (APawn* Caster = GetInstigator())
    {
        Collider->IgnoreActorWhenMoving(Caster, bIgnore);
        if (UPrimitiveComponent* Root = Cast<UPrimitiveComponent>(Caster->GetRootComponent()))
            Root->IgnoreActorWhenMoving(this, bIgnore);
    }
}

void AMageOrb::BeginPlay()
{
    Super::BeginPlay();
    IgnoreCaster(true);
    if (GetOwner()) Collider->IgnoreActorWhenMoving(GetOwner(), true);
    Flight->OnProjectileStop.AddDynamic(this, &AMageOrb::Impact);
    LaunchPoint = GetActorLocation();
    if (UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Mage/M_Glow.M_Glow")))
    {
        CoreMaterial = Core->CreateDynamicMaterialInstance(0, Material);
        EmberMaterial = Embers->CreateDynamicMaterialInstance(0, Material);
    }
    Instances.Init(FTransform::Identity, MageFlame::EmberCount);
    Embers->AddInstances(Instances, false, false, false);
    AnimateFlame();

    // At point-blank range the first movement sweep might already start inside the target.
    FCollisionQueryParams Query(SCENE_QUERY_STAT(OrbAtRelease), false, GetInstigator());
    if (GetOwner()) Query.AddIgnoredActor(GetOwner());
    Query.AddIgnoredActor(this);
    Query.bFindInitialOverlaps = true;
    FHitResult Hit;
    if (GetWorld()->SweepSingleByChannel(Hit, LaunchPoint, LaunchPoint + GetActorForwardVector() * 0.1,
        FQuat::Identity, ECC_WorldDynamic, FCollisionShape::MakeSphere(Radius), Query,
        FCollisionResponseParams(Collider->GetCollisionResponseToChannels())))
    {
        Impact(Hit);
    }
}

void AMageOrb::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    IgnoreCaster(false);
    Super::EndPlay(EndPlayReason);
}

void AMageOrb::Impact(const FHitResult& Hit)
{
    if (bExploded) return;
    bExploded = true;
    Flight->StopMovementImmediately();
    Flight->Deactivate();
    Collider->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    SetActorEnableCollision(false);
    IgnoreCaster(false);

    // Keep the explosion on the near side of a wall. Hit.Location is the centre
    // of the swept sphere, whereas ImpactPoint lies directly on the obstacle.
    FVector Origin = GetActorLocation();
    if (Hit.bBlockingHit) Origin = Hit.Location;
    if (Hit.bStartPenetrating) Origin += Hit.Normal * (Hit.PenetrationDepth + 0.1f);
    SetActorLocationAndRotation(Origin, FRotator::ZeroRotator);
    ApplyBlast(Origin, Hit.GetActor());

    // Stop the short, decorative spark trails at the same cover that blocks damage.
    SparkPaths.Reserve(MageFlame::EmberCount);
    for (int32 I = 0; I < MageFlame::EmberCount; ++I)
    {
        const float Angle = 2.f * UE_PI * I / MageFlame::EmberCount;
        const FVector Ray(FMath::Cos(Angle), FMath::Sin(Angle), (I % 3 - 1) * 0.18f);
        const FVector Offset = Ray * (MageRules::BlastRadius * (1.f - (I % 2) * 0.42f));
        FHitResult Wall;
        const bool bBlocked = GetWorld()->LineTraceSingleByObjectType(Wall, Origin, Origin + Offset,
            FCollisionObjectQueryParams(ECC_WorldStatic));
        SparkPaths.Add(bBlocked ? Offset * Wall.Time : Offset);
    }
    Age = 0.f;
    SetLifeSpan(MageFlame::BurstSeconds);
    AnimateFlame();
}

void AMageOrb::ApplyBlast(const FVector& Origin, AActor* Direct)
{
    if (ARisenZombie* Target = Cast<ARisenZombie>(Direct)) Target->ReceiveOrb(true, 0.f);

    // A single instantaneous radial query. The visual expansion deals no further damage.
    TArray<FOverlapResult> Bodies;
    GetWorld()->OverlapMultiByObjectType(Bodies, Origin, FQuat::Identity, FCollisionObjectQueryParams(ECC_Pawn),
        FCollisionShape::MakeSphere(MageRules::BlastRadius));
    for (const FOverlapResult& Body : Bodies)
    {
        ARisenZombie* Enemy = Cast<ARisenZombie>(Body.GetActor());
        if (!Enemy || Enemy == Direct || Body.GetComponent() != Enemy->GetCapsuleComponent()) continue;
        const UCapsuleComponent* Capsule = Enemy->GetCapsuleComponent();
        const float R = Capsule->GetScaledCapsuleRadius();
        const FVector Arm = Capsule->GetUpVector() * (Capsule->GetScaledCapsuleHalfHeight() - R);
        const FVector Center = Capsule->GetComponentLocation();
        const FVector Closest = FMath::ClosestPointOnSegment(Origin, Center - Arm, Center + Arm);
        const float Distance = FMath::Max(0.f, static_cast<float>(FVector::Dist(Origin, Closest)) - R);
        if (Distance >= MageRules::BlastRadius) continue;
        // Only walls and the floor obstruct the wave, not other zombies.
        if (!GetWorld()->LineTraceTestByObjectType(Origin, Closest, FCollisionObjectQueryParams(ECC_WorldStatic)))
            Enemy->ReceiveOrb(false, Distance);
    }
}

void AMageOrb::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    Age += DeltaSeconds;
    AnimateFlame();
}

void AMageOrb::AnimateFlame()
{
    const float T = bExploded ? FMath::Clamp(Age / MageFlame::BurstSeconds, 0.f, 1.f) : 0.f;
    const float Fade = 1.f - T;
    const float Pulse = 1.f + 0.09f * FMath::Sin(Age * 37.f);
    const float Diameter = bExploded ? 55.f * Fade * Fade : 2.f * Radius * Pulse;
    Core->SetRelativeScale3D(FVector(FMath::Max(Diameter, 0.01f) / 100.f));
    if (CoreMaterial)
        CoreMaterial->SetVectorParameterValue(TEXT("Glow"), FLinearColor(17.f, 6.f, 0.7f) * (Pulse * Fade));
    if (EmberMaterial)
        EmberMaterial->SetVectorParameterValue(TEXT("Glow"), FLinearColor(8.f, 0.65f, 0.018f) * Fade);
    Light->SetIntensity((bExploded ? 4600.f : 1250.f) * Pulse * Fade * Fade);

    const float Travel = static_cast<float>(FVector::Dist(GetActorLocation(), LaunchPoint));
    for (int32 I = 0; I < Instances.Num(); ++I)
    {
        if (bExploded)
        {
            const FVector& Path = SparkPaths[I];
            const FVector Size(0.23f * Fade + 0.01f, 0.035f * Fade + 0.001f, 0.035f * Fade + 0.001f);
            Instances[I] = FTransform(Path.Rotation(), Path * (1.f - Fade * Fade), Size);
        }
        else
        {
            // Two braided streams. Clamp the tail at the release point in the first few frames.
            const float Fraction = static_cast<float>(I / 2) / (MageFlame::EmberCount / 2 - 1);
            const float Angle = Age * 18.f + Fraction * 5.f + (I % 2) * UE_PI;
            const float Spiral = 13.f * (1.f - 0.65f * Fraction);
            const FVector Offset(-FMath::Min(Travel, 112.f * Fraction),
                                 Spiral * FMath::Cos(Angle), Spiral * FMath::Sin(Angle));
            const float Width = 0.10f - 0.085f * Fraction;
            Instances[I] = FTransform(FQuat::Identity, Offset, FVector(Width * 2.4f, Width, Width));
        }
    }
    Embers->BatchUpdateInstancesTransforms(0, Instances, false, true, true);
}
