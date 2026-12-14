#pragma once

#include "Commandlets/Commandlet.h"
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
