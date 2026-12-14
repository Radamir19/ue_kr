#pragma once
#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "MoonHUD.generated.h"

UCLASS()
class MAGESURVIVAL_API AMoonHUD : public AHUD
{
    GENERATED_BODY()

public:
    virtual void DrawHUD() override;
};
