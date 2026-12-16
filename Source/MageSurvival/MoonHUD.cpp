#include "MoonHUD.h"
#include "MoonMage.h"
#include "MoonGameMode.h"
#include "RisenZombie.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"

void AMoonHUD::DrawHUD()
{
    Super::DrawHUD();
    const AMoonMage* Hero = Cast<AMoonMage>(GetOwningPawn());
    const AMoonGameMode* Mode = GetWorld()->GetAuthGameMode<AMoonGameMode>();
    if (!Canvas || !Hero || !Mode || !GEngine || !PlayerOwner) return;

    const float W = Canvas->ClipX, H = Canvas->ClipY;
    const float S = FMath::Clamp(FMath::Min(W/1280.f, H/720.f), 0.55f, 2.8f);
    const FLinearColor Ink(0.008f,0.011f,0.022f,0.86f), Gold(1.f,0.63f,0.19f);
    const FLinearColor Frost(0.5f,0.8f,1.f), White(0.95f,0.95f,0.96f);
    const int32 T = FMath::FloorToInt(Mode->SurvivalTime());
    const FString Score = FString::Printf(TEXT("%02d:%02d     /     %d kills"), T / 60, T % 60, Mode->GetKills());
    auto Label = [&](const FString& Text, float X, float Y, FLinearColor Color, float Size, bool bCenter = false)
    {
        UFont* Font = GEngine->GetMediumFont();
        float Width = 0.f, Height = 0.f;
        GetTextSize(Text, Width, Height, Font, Size * S);
        DrawText(Text, Color, X - (bCenter ? Width / 2.f : 0.f), Y, Font, Size * S);
    };

    if (Hero->HurtFlash() > 0.f) DrawRect(FLinearColor(1,0,0,0.23f * Hero->HurtFlash()), 0,0,W,H);
    DrawRect(Ink, 26*S,24*S,246*S,82*S);
    Label(FString::Printf(TEXT("HP  %.0f   /   100"), Hero->GetHP()), 42*S,34*S,White,1.08f);
    for (int I=0; I<4; ++I)
        DrawRect(Hero->GetHP() > I*25 ? Frost : FLinearColor(0.16f,0.17f,0.2f),
                 (42+I*54)*S,61*S,51*S,9*S);
    DrawRect(Gold,42*S,83*S,213*S*Hero->SpellProgress(),5*S);
    DrawRect(Ink,W-266*S,24*S,240*S,51*S);
    Label(Score,W-146*S,37*S,Gold,1.15f,true);

    if (!Hero->HasRig())
    {
        Label(TEXT("Hero setup failed. Check LogMoonRig in the game log."), W/2,120*S,Gold,1.3f,true);
        return;
    }
    if (!Hero->IsAlive())
    {
        const bool bFinished = Hero->CanRestart();
        DrawRect(Ink,0,H-142*S,W,142*S);
        Label(TEXT("MOON COURT"),W/2,H-122*S,Frost,1.3f,true);
        Label(Score,W/2,H-88*S,White,1.6f,true);
        if (bFinished) Label(TEXT("[R]  Play again"),W/2,H-42*S,Gold,1.1f,true);
        return;
    }

    const float Gap = 6.f + (1.f - Hero->SpellProgress()) * 9.f;
    DrawRect(Gold, W/2-1.6f*S,H/2-1.6f*S,3.2f*S,3.2f*S);
    for (float Side : {-1.f, 1.f})
    {
        DrawLine(W/2+Side*Gap*S,H/2,W/2+Side*(Gap+6)*S,H/2,White,1.6f*S);
        DrawLine(W/2,H/2+Side*Gap*S,W/2,H/2+Side*(Gap+6)*S,White,1.6f*S);
    }

    const bool bRanges = PlayerOwner && PlayerOwner->IsInputKeyDown(EKeys::LeftShift);
    if (Mode->SurvivalTime() < 10.f || bRanges)
    {
        DrawRect(Ink,W/2-282*S,H-66*S,564*S,42*S);
        Label(TEXT("WASD  Move      LMB  Fireball      Hold Shift  Ranges"),W/2,H-55*S,White,1.f,true);
    }
    // Canvas runs after the 3D view. Project floor arcs explicitly so they
    // also work outside Development builds and never join across the camera.
    auto Ring = [&](const FVector& Center, float Radius, int Segments, FLinearColor Color)
    {
        if (!PlayerOwner) return;
        FVector2D Last = FVector2D::ZeroVector;
        bool bLastVisible = false;
        for (int I = 0; I <= Segments; ++I)
        {
            const float Angle = I * 2.f * UE_PI / Segments;
            const FVector P = Center + Radius * FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0);
            FVector2D Point = FVector2D::ZeroVector;
            const bool bVisible = PlayerOwner->ProjectWorldLocationToScreen(P, Point, true);
            if (bVisible && bLastVisible)
                DrawLine(Last.X, Last.Y, Point.X, Point.Y, Color, 2.f * S);
            Last = Point;
            bLastVisible = bVisible;
        }
    };
    if (bRanges)
        Ring(Hero->GetActorLocation() - FVector(0,0,86), Mode->WakeRadius, 96, Frost);

    for (TActorIterator<ARisenZombie> It(GetWorld()); It; ++It)
    {
        if (!It->IsAlive()) continue;
        const bool bAttack = It->GetPose() == MageRules::Pose::Attack;
        if (!bRanges && !bAttack) continue;
        if (!bRanges && !PlayerOwner->LineOfSightTo(*It)) continue;
        const FLinearColor Color = It->ClawActive() ? FLinearColor::Red :
            (bAttack ? Gold : FLinearColor(1.f,0.65f,0.2f,0.4f));
        Ring(It->GetActorLocation() - FVector(0,0,98), MageRules::Reach, 36, Color);
        if (bRanges && It->ClawActive()) Ring(It->RightPalm(),27.f,16,FLinearColor::Red);
    }
}
