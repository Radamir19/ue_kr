#include "RitualArena.h"

#include "Components/BoxComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/PostProcessComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/Scene.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"
#include "UObject/UnrealType.h"

#include <algorithm>
#include <cmath>

namespace RitualLayout
{
    constexpr double HalfX = 3200;
    constexpr double HalfY = 2800;

    struct FPoint { double X, Y; };
    struct FCover { double X, Y, HalfWidth, HalfDepth, Height; };

    // The same footprints drive the solid blockers, the artwork and the routing graph.
    constexpr FCover Cover[] = {
        { 830, -510, 110, 110, 520}, { 830,  510, 110, 110, 460},
        {1780,-1040, 110, 430, 225}, {1780, 1040, 110, 430, 225},
        {-100,-1880, 400, 110, 240}, {-100, 1880, 400, 110, 240},
        {-1320,-1520,130, 130, 380}, {-1320,1520,130, 130, 440},
        {-990,    0, 110, 420, 225},
        {-2290, -630,320, 115, 210}, {-2290, 630,320, 115, 210},
        {2150,-2140, 100, 100, 400}, {2150,2140, 100, 100, 340}
    };

    constexpr FPoint Spawns[] = {
        {1080, 0}, {350,-1380}, {250,1460}, {1980,-250}, {2360,390},
        {1320,1550}, {1210,-1640}, {-770,1720}, {-760,-1740}, {-1870,90},
        {-1720,1030}, {-1650,-1120}, {-2280,1530}, {-2280,-1540},
        {-150,2420}, {70,-2470}, {1940,2410}, {1780,-2400},
        {2770,1070}, {2710,-1060}, {-2770,-180}, {-2750,220}
    };

    constexpr double Clearance = 40; // 36 cm capsule plus a small margin
    constexpr double CornerOffset = 66;
    constexpr int NumCorners = 4 * (sizeof(Cover) / sizeof(FCover));
    constexpr double Far = 1.e9;

    double Distance(FPoint A, FPoint B)
    {
        const double DX = B.X - A.X;
        const double DY = B.Y - A.Y;
        return std::sqrt(DX * DX + DY * DY);
    }

    // A real capsule can hug the wall closer than our padded rectangle.
    FPoint OutsideCover(FPoint P)
    {
        for (const FCover& Wall : Cover)
        {
            const double DX = Wall.HalfWidth + Clearance - std::abs(P.X - Wall.X);
            const double DY = Wall.HalfDepth + Clearance - std::abs(P.Y - Wall.Y);
            if (DX >= 0 && DY >= 0)
            {
                if (DX < DY) P.X += std::copysign(DX + 1, P.X - Wall.X);
                else P.Y += std::copysign(DY + 1, P.Y - Wall.Y);
            }
        }
        return P;
    }

    bool Clear(FPoint A, FPoint B)
    {
        // Separating-axis test between a segment and each expanded footprint.
        const double DX = B.X - A.X;
        const double DY = B.Y - A.Y;
        for (const FCover& Wall : Cover)
        {
            const double X = Wall.HalfWidth + Clearance;
            const double Y = Wall.HalfDepth + Clearance;
            if (std::abs(A.X + B.X - 2 * Wall.X) > 2 * X + std::abs(DX) ||
                std::abs(A.Y + B.Y - 2 * Wall.Y) > 2 * Y + std::abs(DY)) continue;

            if (std::abs((A.X - Wall.X) * DY - (A.Y - Wall.Y) * DX) <=
                X * std::abs(DY) + Y * std::abs(DX)) return false;
        }
        return true;
    }

    struct FPaths
    {
        FPoint Nodes[NumCorners];
        double Cost[NumCorners][NumCorners];

        FPaths()
        {
            int Index = 0;
            for (const FCover& Wall : Cover)
            {
                for (int SX : {-1, 1})
                    for (int SY : {-1, 1})
                        Nodes[Index++] = {Wall.X + SX * (Wall.HalfWidth + CornerOffset),
                                          Wall.Y + SY * (Wall.HalfDepth + CornerOffset)};
            }
            // Small immutable map: compute shortest distances between all
            // corners once, then only connect the two moving endpoints.
            for (int I = 0; I < NumCorners; ++I)
                for (int J = 0; J < NumCorners; ++J)
                    Cost[I][J] = Clear(Nodes[I], Nodes[J]) ? Distance(Nodes[I], Nodes[J]) : Far;

            for (int K = 0; K < NumCorners; ++K)
                for (int I = 0; I < NumCorners; ++I)
                    for (int J = 0; J < NumCorners; ++J)
                        Cost[I][J] = std::min(Cost[I][J], Cost[I][K] + Cost[K][J]);
        }

        FPoint Next(FPoint Start, FPoint Goal) const
        {
            const FPoint A = OutsideCover(Start);
            const FPoint B = OutsideCover(Goal);
            if (Clear(A, B)) return B;
            double FinalLeg[NumCorners];
            for (int J = 0; J < NumCorners; ++J)
                FinalLeg[J] = Clear(Nodes[J], B) ? Distance(Nodes[J], B) : Far;

            double Best = Far;
            FPoint Result = A;
            for (int I = 0; I < NumCorners; ++I)
            {
                const double FirstLeg = Distance(A, Nodes[I]);
                if (FirstLeg < 1 || !Clear(A, Nodes[I])) continue;
                for (int J = 0; J < NumCorners; ++J)
                {
                    const double Length = FirstLeg + Cost[I][J] + FinalLeg[J];
                    if (Length < Best)
                    {
                        Best = Length;
                        Result = Nodes[I];
                    }
                }
            }
            return Result;
        }
    };
}

ARitualArena::ARitualArena()
{
    using namespace RitualLayout;
    USceneComponent* Origin = CreateDefaultSubobject<USceneComponent>(TEXT("Courtyard"));
    Origin->SetMobility(EComponentMobility::Static);
    SetRootComponent(Origin);

    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    BlockMesh = Cube.Object;
    GlobeMesh = Sphere.Object;

    // One continuous collision floor, no capsule snags on joints or carved trim.
    int32 Counter = 0;
    auto Solid = [&](const FVector& Center, const FVector& Extent)
    {
        const FName Part(*FString::Printf(TEXT("Stone_%02d"), Counter++));
        UBoxComponent* Box = CreateDefaultSubobject<UBoxComponent>(Part);
        Box->SetupAttachment(Origin);
        Box->SetMobility(EComponentMobility::Static);
        Box->InitBoxExtent(Extent);
        Box->SetRelativeLocation(Center);
        Box->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
        Box->SetGenerateOverlapEvents(false);
        Box->SetCanEverAffectNavigation(false);
    };
    Solid(FVector(0, 0, -50), FVector(HalfX + 100, HalfY + 100, 50));
    for (int Sign : {-1, 1})
    {
        Solid(FVector(Sign * (HalfX + 65), 0, 160), FVector(65, HalfY + 130, 160));
        Solid(FVector(0, Sign * (HalfY + 65), 160), FVector(HalfX, 65, 160));
    }
    for (const FCover& Wall : Cover)
    {
        Solid(FVector(Wall.X, Wall.Y, Wall.Height / 2),
              FVector(Wall.HalfWidth, Wall.HalfDepth, Wall.Height / 2));
    }

    UDirectionalLightComponent* Moon = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("Moonlight"));
    Moon->SetupAttachment(Origin);
    Moon->SetMobility(EComponentMobility::Movable);
    Moon->SetRelativeRotation(FRotator(-42, 159, 0));
    Moon->SetLightColor(FLinearColor(0.52f, 0.73f, 1.f));
    Moon->SetIntensity(3.1f);
    // The sky fill stays at priority 0. Select moonlight for fog and translucency.
    if (const FIntProperty* Priority = FindFProperty<FIntProperty>(Moon->GetClass(), TEXT("ForwardShadingPriority")))
    {
        Priority->SetPropertyValue_InContainer(Moon, 1);
    }

    UDirectionalLightComponent* Fill = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("SkyBounce"));
    Fill->SetupAttachment(Origin);
    Fill->SetMobility(EComponentMobility::Movable);
    Fill->SetRelativeRotation(FRotator(-49, -30, 0));
    Fill->SetLightColor(FLinearColor(0.42f, 0.60f, 1.f));
    Fill->SetIntensity(1.05f);
    Fill->SetCastShadows(false);

    UExponentialHeightFogComponent* Haze = CreateDefaultSubobject<UExponentialHeightFogComponent>(TEXT("BlueHour"));
    Haze->SetupAttachment(Origin);
    Haze->SetFogDensity(0.033f);
    Haze->SetFogHeightFalloff(0.20f);
    Haze->SetStartDistance(750.f);
    Haze->SetFogInscatteringColor(FLinearColor(0.033f, 0.077f, 0.155f));
    Haze->SetFogMaxOpacity(0.92f);

    UPostProcessComponent* Exposure = CreateDefaultSubobject<UPostProcessComponent>(TEXT("MoonExposure"));
    Exposure->SetupAttachment(Origin);
    Exposure->bUnbound = true;
    Exposure->Priority = 20.f;
    FPostProcessSettings& Settings = Exposure->Settings;
    Settings.bOverride_AutoExposureMethod = true;
    Settings.AutoExposureMethod = AEM_Manual;
    Settings.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
    Settings.AutoExposureApplyPhysicalCameraExposure = false;
    Settings.bOverride_AutoExposureBias = true;
    Settings.AutoExposureBias = 0.f;
    Settings.bOverride_BloomIntensity = true;
    Settings.BloomIntensity = 0.35f;
    Settings.bOverride_MotionBlurAmount = true;
    Settings.MotionBlurAmount = 0.f;
}

void ARitualArena::PostInitializeComponents()
{
    Super::PostInitializeComponents();
    for (const RitualLayout::FPoint& P : RitualLayout::Spawns)
        SpawnPoints.Add(GetActorLocation() + FVector(P.X, P.Y, 0));

    if (GetNetMode() != NM_DedicatedServer) BuildScenery();
}

FVector ARitualArena::NextWaypoint(const FVector& Start, const FVector& Target) const
{
    static const RitualLayout::FPaths Paths;
    const FVector Origin = GetActorLocation();
    const RitualLayout::FPoint Goal = Paths.Next({Start.X - Origin.X, Start.Y - Origin.Y},
                                                  {Target.X - Origin.X, Target.Y - Origin.Y});
    return FVector(Origin.X + Goal.X, Origin.Y + Goal.Y, Start.Z);
}

void ARitualArena::BuildScenery()
{
    using namespace RitualLayout;
    // Batch the decorative layer once by mesh/material. Only the boxes in the
    // constructor take part in targeting, camera collision and movement.
    enum ETone { Basalt, Slate, Ash, Copper, Inlay, Flame, Star, MoonDisk, Count };
    const FLinearColor Tints[Count] = {
        {0.046f, 0.057f, 0.093f}, {0.145f, 0.184f, 0.24f}, {0.245f, 0.27f, 0.32f},
        {0.46f, 0.225f, 0.081f}, {0.058f, 0.36f, 0.51f}, {9.f, 2.1f, 0.23f},
        {0.68f, 1.15f, 1.95f}, {2.7f, 3.65f, 4.2f}
    };
    TArray<FTransform> Instances[Count];
    auto Piece = [&](ETone Tone, const FVector& Position, const FVector& Size,
                     FRotator Rotation = FRotator::ZeroRotator)
    {
        Instances[Tone].Emplace(Rotation, Position, Size / 100.0);
    };

    // Square flagstones and brass-inlaid ritual circle on the initial plaza.
    Piece(Basalt, FVector(0,0,-12), FVector(2 * HalfX, 2 * HalfY, 20));
    FRandomStream Weathering(518);
    for (int X = -16; X < 16; ++X)
    {
        for (int Y = -14; Y < 14; ++Y)
        {
            Piece(Weathering.FRand() > .83f ? Ash : Slate,
                  FVector(200 * X + 100, 200 * Y + 100, -4), FVector(197,197,8));
        }
    }

    for (int I = 0; I < 96; ++I)
    {
        const double Angle = I * 3.75;
        const FVector Axis = FRotator(0, Angle, 0).Vector();
        const FRotator Rotation(0, Angle, 0);
        const FVector Lift(0, 0, .35);
        Piece(Copper, Axis * 450 + Lift, FVector(11,30,0.5), Rotation);
        Piece(Inlay, Axis * 382 + Lift, FVector(4,25.3,0.5), Rotation);
        if (I % 3 == 0)
        {
            Piece(I % 12 == 0 ? Inlay : Copper, Axis * 416 + Lift,
                  FVector(I % 12 == 0 ? 44 : 15, 6, .5), Rotation);
        }
    }

    auto Lamp = [&](FVector Location)
    {
        UPointLightComponent* Light = NewObject<UPointLightComponent>(this);
        Light->SetupAttachment(GetRootComponent());
        Light->SetMobility(EComponentMobility::Movable);
        Light->SetRelativeLocation(Location);
        Light->SetIntensityUnits(ELightUnits::Lumens);
        Light->SetLightColor(FLinearColor(1.f, 0.31f, 0.059f));
        Light->SetIntensity(4700.f);
        Light->SetAttenuationRadius(960.f);
        Light->SetCastShadows(false);
        Light->RegisterComponent();
    };

    // Broken pillars and stone tombs share an inset bronze cornice. Tall
    // pilasters have slits of blue light, low ruins carry sheltered lanterns.
    for (const FCover& Wall : Cover)
    {
        const FVector Base(Wall.X, Wall.Y, 0);
        const double Width = Wall.HalfWidth * 2;
        const double Depth = Wall.HalfDepth * 2;
        const double H = Wall.Height;
        const bool bPillar = H > 300;
        Piece(Basalt, Base + FVector(0,0,20), FVector(Width, Depth, 40));
        Piece(Copper, Base + FVector(0,0,44), FVector(Width - 8, Depth - 8, 8));
        Piece(Slate, Base + FVector(0,0,H / 2 + 5), FVector(Width - 20, Depth - 20, H - 86));
        Piece(Copper, Base + FVector(0,0,H - 35), FVector(Width - 8, Depth - 8, 6));
        Piece(Ash, Base + FVector(0,0,H - 16), FVector(Width, Depth, 32));
        const int Ribs = bPillar ? 2 : 4;
        for (int I = 0; I < Ribs; ++I)
        {
            const double T = (I / double(Ribs - 1) - .5) * .81;
            if (Width >= Depth)
                Piece(Basalt, Base + FVector(T * Width,0,H / 2 + 5), FVector(22,Depth,H - 86));
            if (Depth >= Width)
                Piece(Basalt, Base + FVector(0,T * Depth,H / 2 + 5), FVector(Width,22,H - 86));
        }
        if (bPillar)
        {
            for (int S : {-1,1})
            {
                Piece(Inlay, Base + FVector(S * (Wall.HalfWidth - 8), 0, H * .48), FVector(5,7,H * .42));
                Piece(Inlay, Base + FVector(0, S * (Wall.HalfDepth - 8), H * .48), FVector(7,5,H * .42));
            }
        }

        // Hanging fixtures stay inside the physical footprint, even on the
        // short walls. No invisible torch props can intercept a projectile.
        const bool bAlongY = Depth >= Width;
        const FVector Normal = bAlongY ? FVector(Wall.X > 0 ? -1 : 1, 0, 0)
                                       : FVector(0, Wall.Y > 0 ? -1 : 1, 0);
        const FVector Anchor = Base + Normal * (std::min(Width, Depth) / 2 - 5)
                             + FVector(0, 0, bPillar ? 246 : 126);
        const FRotator Diamond = bAlongY ? FRotator(0,0,45) : FRotator(45,0,0);
        Piece(Copper, Anchor, bAlongY ? FVector(8,68,68) : FVector(68,8,68), Diamond);
        Piece(Flame, Anchor + Normal * 3.0, bAlongY ? FVector(4,45,45) : FVector(45,4,45), Diamond);
        Lamp(Anchor + Normal * 70);
    }

    // Four sides with crenellations, irregular citadel silhouettes beyond
    // the parapet and a high ruined gateway silhouetted against the moon.
    for (int Side = 0; Side < 4; ++Side)
    {
        const FRotator Rot(0, 90 * Side, 0);
        const double Depth = Side % 2 == 0 ? HalfX : HalfY;
        const int CountPerSide = Side % 2 == 0 ? 7 : 8;
        auto Rim = [&](ETone Tone, double X, double Y, double Z, FVector Size)
        {
            Piece(Tone, Rot.RotateVector(FVector(Depth + X, Y, Z)), Size, Rot);
        };
        Rim(Basalt, 65, 0, 150, FVector(130, CountPerSide * 800 + 180, 300));
        Rim(Slate, 65, 0, 305, FVector(134, CountPerSide * 800 + 180, 30));
        for (int I = -CountPerSide; I <= CountPerSide; ++I)
        {
            const int Y = 400 * I;
            Rim(Slate, 39, Y, 176, FVector(82, 118, 352));
            Rim(Ash, 55, Y, 365, FVector(114, 139, 26));
            Rim(Inlay, -3, Y, 175, FVector(4, 9, 172));

            if (Side == 0 && FMath::Abs(I) <= 1) continue;
            const double H = Weathering.FRandRange(510.f, 1530.f);
            const double X = Weathering.FRandRange(770.f, 2100.f);
            Rim(Basalt, X, Y, H / 2 - 140, FVector(390, 345, H));
            Rim(Slate, X, Y, H - 160, FVector(435, 388, 46));
            for (int Window = 0; Window < 3; ++Window)
                if (Weathering.FRand() < .36f)
                    Rim(Inlay, X - 196, Y + 76 * (Window - 1), H - 336, FVector(5, 23, 114));
        }
    }
    for (int Side : {-1,1})
    {
        const FVector Gate(HalfX + 330, Side * 490, 0);
        Piece(Slate, Gate + FVector(0,0,503), FVector(342,240,1006));
        Piece(Copper, Gate + FVector(0,0,993), FVector(355,310,47));
        Piece(Basalt, Gate + FVector(0,0,1080), FVector(378,336,127));
        Piece(Flame, Gate + FVector(-172,0,689), FVector(5,16,450));
    }
    Piece(MoonDisk, FVector(11400, 0, 2170), FVector(1770));
    for (int I = 0; I < 235; ++I)
    {
        const double Azimuth = 360 * Weathering.FRand();
        const double Altitude = 9 + 68 * Weathering.FRand();
        const FVector Position = FRotator(Altitude, Azimuth, 0).Vector() * 15500;
        Piece(Star, Position, FVector(Weathering.FRandRange(7.f, 23.f)));
    }

    UMaterialInterface* Stone = LoadObject<UMaterialInterface>(nullptr,
        TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    UMaterialInterface* Glow = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Mage/M_Glow.M_Glow"));
    for (int32 I = 0; I < Count; ++I)
    {
        const bool bShining = I >= Inlay && Glow;
        UInstancedStaticMeshComponent* Batch = NewObject<UInstancedStaticMeshComponent>(this);
        Batch->SetupAttachment(GetRootComponent());
        Batch->SetMobility(EComponentMobility::Static);
        Batch->SetStaticMesh(I == MoonDisk ? GlobeMesh.Get() : BlockMesh.Get());
        Batch->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Batch->SetGenerateOverlapEvents(false);
        Batch->SetCanEverAffectNavigation(false);
        Batch->SetCastShadow(I < Inlay);
        if (UMaterialInterface* Material = bShining ? Glow : Stone)
        {
            UMaterialInstanceDynamic* Tint = UMaterialInstanceDynamic::Create(Material, Batch);
            Tint->SetVectorParameterValue(bShining ? TEXT("Glow") : TEXT("Color"), Tints[I]);
            Batch->SetMaterial(0, Tint);
        }
        Batch->AddInstances(Instances[I], false, false, false);
        Batch->RegisterComponent();
    }
}
