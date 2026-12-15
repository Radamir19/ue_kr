#pragma once

#include "Commandlets/Commandlet.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "MakeMageAnimCommandlet.generated.h"

/** Builds editable AnimGraphs after the FBX import. Pass -ValidateOnly to check saved assets. */
UCLASS()
class UMakeMageAnimCommandlet : public UCommandlet
{
    GENERATED_BODY()

public:
    UMakeMageAnimCommandlet();
    virtual int32 Main(const FString& Params) override;
};

/** Entry point for the Python editor startup script after importing the two meshes. */
UCLASS()
class UMageAssetLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintCallable, Category = "Mage|Editor")
    static bool BuildMageGraphs(bool bValidateOnly);
};
