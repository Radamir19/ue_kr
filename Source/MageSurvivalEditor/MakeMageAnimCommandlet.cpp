#include "MakeMageAnimCommandlet.h"

#include "MageAnimInstance.h"
#include "MageRules.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "AnimationGraph.h"
#include "AnimationGraphSchema.h"
#include "AnimGraphNode_BlendListByBool.h"
#include "AnimGraphNode_Root.h"
#include "AnimGraphNode_SequencePlayer.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "AssetToolsModule.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraph/EdGraphSchema.h"
#include "Engine/SkeletalMesh.h"
#include "Factories/AnimBlueprintFactory.h"
#include "IAssetTools.h"
#include "K2Node_VariableGet.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "KismetCompiler.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Modules/ModuleManager.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/UnrealType.h"
#include "UObject/EnumProperty.h"

DEFINE_LOG_CATEGORY_STATIC(LogMageGraph, Log, All);

namespace MageGraph
{
// Ordered by priority, idle first. The last blend in each graph always selects death.
struct FClip
{
    FString Take;
    FName Condition;
    bool bLoop = true;
    float Rate = 1.f;
    UAnimSequence* Sequence = nullptr;
};

int32 Match(const FString& Candidate, const FString& Take)
{
    if (Candidate.Equals(Take, ESearchCase::IgnoreCase)) return 3;
    if (!Candidate.EndsWith(Take, ESearchCase::IgnoreCase)) return 0;
    const TCHAR Separator = Candidate[Candidate.Len() - Take.Len() - 1];
    if (!FChar::IsAlnum(Separator)) return 2;
    // Some importers strip the separators between FBX stack and take names.
    if (Take == TEXT("Idle") && Candidate.EndsWith(TEXT("LongIdle"), ESearchCase::IgnoreCase)) return 0;
    return 1;
}

bool LoadClips(const FString& Folder, TArray<FClip>& Clips, USkeletalMesh*& Mesh)
{
    IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
    Registry.ScanPathsSynchronous({Folder}, true);
    TArray<FAssetData> Assets;
    Registry.GetAssetsByPath(FName(*Folder), Assets, true);
    TArray<FAssetData> Takes;
    for (const FAssetData& Asset : Assets)
    {
        if (Asset.AssetClassPath == USkeletalMesh::StaticClass()->GetClassPathName())
        {
            if (Mesh)
            {
                UE_LOG(LogMageGraph, Error, TEXT("More than one skeletal mesh under %s"), *Folder);
                return false;
            }
            Mesh = Cast<USkeletalMesh>(Asset.GetAsset());
        }
        else if (Asset.AssetClassPath == UAnimSequence::StaticClass()->GetClassPathName())
        {
            Takes.Add(Asset);
        }
    }
    if (!Mesh || !Mesh->GetSkeleton())
    {
        UE_LOG(LogMageGraph, Error, TEXT("No imported skeletal mesh with skeleton under %s"), *Folder);
        return false;
    }

    for (FClip& Clip : Clips)
    {
        int32 BestScore = 0;
        const FAssetData* Best = nullptr;
        bool bAmbiguous = false;
        for (const FAssetData& Take : Takes)
        {
            const int32 Score = Match(Take.AssetName.ToString(), Clip.Take);
            if (Score > BestScore)
            {
                Best = &Take;
                BestScore = Score;
                bAmbiguous = false;
            }
            else if (Score == BestScore && Score > 0) bAmbiguous = true;
        }
        if (!Best || bAmbiguous)
        {
            UE_LOG(LogMageGraph, Error, TEXT("Missing or ambiguous %s clip under %s (%d sequences)"),
                *Clip.Take, *Folder, Takes.Num());
            for (const FAssetData& Take : Takes)
            {
                UE_LOG(LogMageGraph, Display, TEXT("Found %s"), *Take.PackageName.ToString());
            }
            return false;
        }
        Clip.Sequence = Cast<UAnimSequence>(Best->GetAsset());
        if (!Clip.Sequence || Clip.Sequence->GetPlayLength() <= 0.f ||
            Clip.Sequence->GetSkeleton() != Mesh->GetSkeleton())
        {
            UE_LOG(LogMageGraph, Error, TEXT("Invalid duration or wrong skeleton on %s for %s"),
                *Best->PackageName.ToString(), *Mesh->GetPathName());
            return false;
        }
        UE_LOG(LogMageGraph, Display, TEXT("%s -> %s (%0.3f s at %0.2fx)"),
            *Clip.Condition.ToString(), *Best->PackageName.ToString(),
            Clip.Sequence->GetPlayLength() / Clip.Rate, Clip.Rate);
    }
    return true;
}

UEdGraph* FindGraph(UAnimBlueprint* Blueprint, bool bCreate)
{
    for (UEdGraph* Graph : Blueprint->FunctionGraphs)
    {
        if (Graph && Graph->GetFName() == TEXT("AnimGraph")) return Graph;
    }
    if (!bCreate) return nullptr;

    // In a headless commandlet the normal asset-editor initialization may not run.
    UEdGraph* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint, TEXT("AnimGraph"),
        UAnimationGraph::StaticClass(), UAnimationGraphSchema::StaticClass());
    if (Graph)
    {
        Graph->bAllowDeletion = false;
        Blueprint->FunctionGraphs.Add(Graph);
        Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
    }
    return Graph;
}

template <class T>
T* Place(UEdGraph* Graph, int32 X, int32 Y)
{
    T* Node = NewObject<T>(Graph, NAME_None, RF_Transactional);
    Graph->AddNode(Node, false, false);
    Node->CreateNewGuid();
    Node->NodePosX = X;
    Node->NodePosY = Y;
    return Node;
}

bool Link(UEdGraphPin* Output, UEdGraphPin* Input)
{
    if (!Output || !Input || !Output->GetOwningNode()->GetSchema()->TryCreateConnection(Output, Input))
    {
        UE_LOG(LogMageGraph, Error, TEXT("Failed to connect AnimGraph pins %s -> %s"),
            Output ? *Output->PinName.ToString() : TEXT("<missing>"),
            Input ? *Input->PinName.ToString() : TEXT("<missing>"));
        return false;
    }
    return true;
}

// The blend-list runtime settings are private on recent engines. Edit the reflected
// node template before allocating its pins so the serialized defaults match the pins.
bool ConfigureBlend(UEdGraphNode* Blend)
{
    Blend->PostPlacedNewNode();
    const FStructProperty* Template = FindFProperty<FStructProperty>(Blend->GetClass(), TEXT("Node"));
    if (!Template) return false;
    void* Data = Template->ContainerPtrToValuePtr<void>(Blend);
    // The UE 5.6+ enum supersedes bResetChildOnActivation. Its serialized
    // spelling changed, so look up the field without relying on a private member.
    FProperty* Mode = Template->Struct->FindPropertyByName(TEXT("ChildUpdateMode"));
    if (!Mode) Mode = Template->Struct->FindPropertyByName(TEXT("ChildUpateMode"));
    if (const FEnumProperty* Enum = CastField<FEnumProperty>(Mode))
    {
        const int64 Value = Enum->GetEnum()->GetValueByNameString(TEXT("ResetChildOnActivate"));
        if (Value == INDEX_NONE) return false;
        Enum->GetUnderlyingProperty()->SetIntPropertyValue(Mode->ContainerPtrToValuePtr<void>(Data), Value);
    }
    else if (const FByteProperty* Byte = CastField<FByteProperty>(Mode))
    {
        Byte->SetPropertyValue_InContainer(Data, 1); // ResetChildOnActivate
    }
    else if (const FBoolProperty* Reset = FindFProperty<FBoolProperty>(Template->Struct, TEXT("bResetChildOnActivation")))
    {
        Reset->SetPropertyValue_InContainer(Data, true);
    }
    else return false;
    if (const FArrayProperty* Times = FindFProperty<FArrayProperty>(Template->Struct, TEXT("BlendTime")))
    {
        if (const FFloatProperty* Seconds = CastField<FFloatProperty>(Times->Inner))
        {
            FScriptArrayHelper BlendTimes(Times, Times->ContainerPtrToValuePtr<void>(Data));
            for (int32 Index = 0; Index < BlendTimes.Num(); ++Index)
            {
                Seconds->SetPropertyValue(BlendTimes.GetRawPtr(Index), 0.08f);
            }
        }
    }
    Blend->AllocateDefaultPins();
    for (UEdGraphPin* Pin : Blend->Pins)
    {
        if (Pin->PinName == TEXT("BlendTime_0") || Pin->PinName == TEXT("BlendTime_1"))
        {
            Pin->DefaultValue = TEXT("0.08");
        }
    }
    return true;
}

bool BuildGraph(UEdGraph* Graph, UEdGraphPin* Result, const TArray<FClip>& Clips)
{
    UEdGraphPin* Previous = nullptr;
    for (int32 Index = 0; Index < Clips.Num(); ++Index)
    {
        const FClip& Clip = Clips[Index];
        const int32 X = (FMath::Max(1, Index) - Clips.Num()) * 480 - 420;
        const int32 Y = (Clips.Num() - Index - 1) * 320;
        UAnimGraphNode_SequencePlayer* Player = Place<UAnimGraphNode_SequencePlayer>(Graph, X, Y);
        Player->Node.SetSequence(Clip.Sequence);
        Player->Node.SetLoopAnimation(Clip.bLoop);
        Player->Node.SetPlayRate(Clip.Rate);
        Player->AllocateDefaultPins();
        if (UEdGraphPin* Rate = Player->FindPin(TEXT("PlayRate"), EGPD_Input))
        {
            Rate->DefaultValue = FString::SanitizeFloat(Clip.Rate);
        }
        UEdGraphPin* Pose = Player->FindPin(TEXT("Pose"), EGPD_Output);
        if (Index == 0)
        {
            Previous = Pose;
            continue;
        }

        UK2Node_VariableGet* GetFlag = Place<UK2Node_VariableGet>(Graph, X, Y - 100);
        GetFlag->VariableReference.SetSelfMember(Clip.Condition);
        GetFlag->AllocateDefaultPins();
        UAnimGraphNode_BlendListByBool* Blend = Place<UAnimGraphNode_BlendListByBool>(Graph, X + 420, Y);
        if (!ConfigureBlend(Blend))
        {
            UE_LOG(LogMageGraph, Error, TEXT("Could not configure %s blend for %s"),
                *Blend->GetName(), *Clip.Take);
            return false;
        }
        // Blend Poses by bool maps slot 0 to true and slot 1 to false.
        if (!Link(GetFlag->FindPin(Clip.Condition, EGPD_Output), Blend->FindPin(TEXT("bActiveValue"))) ||
            !Link(Pose, Blend->FindPin(TEXT("BlendPose_0"))) ||
            !Link(Previous, Blend->FindPin(TEXT("BlendPose_1")))) return false;
        Previous = Blend->FindPin(TEXT("Pose"), EGPD_Output);
    }
    return Link(Previous, Result);
}

UEdGraphPin* Upstream(UEdGraphPin* Pin)
{
    return Pin && Pin->LinkedTo.Num() == 1 ? Pin->LinkedTo[0] : nullptr;
}

bool CheckGraph(UEdGraphPin* Result, const TArray<FClip>& Clips)
{
    // Walk the actual connected graph. Detached nodes cannot satisfy this check.
    UEdGraphPin* Output = Upstream(Result);
    for (int32 Index = Clips.Num() - 1; Index >= 0; --Index)
    {
        const FClip& Clip = Clips[Index];
        UEdGraphPin* Source = Output;
        if (Index != 0)
        {
            UAnimGraphNode_BlendListByBool* Blend = Output ?
                Cast<UAnimGraphNode_BlendListByBool>(Output->GetOwningNode()) : nullptr;
            UEdGraphPin* Flag = Blend ? Upstream(Blend->FindPin(TEXT("bActiveValue"))) : nullptr;
            if (!Flag || Flag->PinName != Clip.Condition || !Flag->GetOwningNode()->IsA<UK2Node_VariableGet>())
            {
                UE_LOG(LogMageGraph, Error, TEXT("Missing blend or wrong condition for %s (expected %s)"),
                    *Clip.Take, *Clip.Condition.ToString());
                return false;
            }
            Source = Upstream(Blend->FindPin(TEXT("BlendPose_0")));
            Output = Upstream(Blend->FindPin(TEXT("BlendPose_1")));
        }
        const UAnimGraphNode_SequencePlayer* Player = Source ?
            Cast<UAnimGraphNode_SequencePlayer>(Source->GetOwningNode()) : nullptr;
        if (!Player || Player->Node.GetSequence() != Clip.Sequence ||
            Player->Node.GetLoopAnimation() != Clip.bLoop ||
            !FMath::IsNearlyEqual(Player->Node.GetPlayRate(), Clip.Rate))
        {
            UE_LOG(LogMageGraph, Error, TEXT("Wrong sequence, loop or rate at %s (loop %d, rate %.2f)"),
                *Clip.Take, Clip.bLoop, Clip.Rate);
            return false;
        }
    }
    return true;
}

bool Prepare(const FString& Character, TArray<FClip> Clips, bool bValidateOnly)
{
    const FString Root = TEXT("/Game/Mage");
    const FString Name = TEXT("ABP_") + Character;
    const FString PackageName = Root / Name;
    USkeletalMesh* Mesh = nullptr;
    if (!LoadClips(Root / Character, Clips, Mesh)) return false;

    const bool bExisting = FPackageName::DoesPackageExist(PackageName);
    UAnimBlueprint* Blueprint = nullptr;
    if (bExisting)
    {
        const FString ObjectPath = PackageName + TEXT(".") + Name;
        Blueprint = LoadObject<UAnimBlueprint>(nullptr, *ObjectPath);
    }
    else if (!bValidateOnly)
    {
        UAnimBlueprintFactory* Factory = NewObject<UAnimBlueprintFactory>();
        Factory->ParentClass = UMageAnimInstance::StaticClass();
        Factory->TargetSkeleton = Mesh->GetSkeleton();
        IAssetTools& Tools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
        Blueprint = Cast<UAnimBlueprint>(Tools.CreateAsset(Name, Root, UAnimBlueprint::StaticClass(), Factory));
    }
    if (!Blueprint || Blueprint->ParentClass != UMageAnimInstance::StaticClass() ||
        Blueprint->TargetSkeleton != Mesh->GetSkeleton())
    {
        UE_LOG(LogMageGraph, Error, TEXT("Missing %s or incompatible parent class or skeleton for %s"),
            *PackageName, *Mesh->GetPathName());
        return false;
    }

    UEdGraph* Graph = FindGraph(Blueprint, !bExisting);
    UEdGraphPin* Result = nullptr;
    if (Graph)
    {
        for (UEdGraphNode* Node : Graph->Nodes)
        {
            if (Node && Node->IsA<UAnimGraphNode_Root>())
            {
                Result = Node->FindPin(TEXT("Result"), EGPD_Input);
                break;
            }
        }
    }
    if (!Result)
    {
        UE_LOG(LogMageGraph, Error, TEXT("No AnimGraph output in %s"), *PackageName);
        return false;
    }
    if (!bExisting && !BuildGraph(Graph, Result, Clips)) return false;
    if (!CheckGraph(Result, Clips))
    {
        UE_LOG(LogMageGraph, Error, TEXT("Validation failed for %s. No existing file overwritten."), *PackageName);
        return false;
    }
    if (!bExisting) FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
    FCompilerResultsLog Results;
    FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::None, &Results);
    if (Results.NumErrors || Blueprint->Status == BS_Error || !Blueprint->GeneratedClass ||
        !Blueprint->GeneratedClass->IsChildOf(UMageAnimInstance::StaticClass()))
    {
        UE_LOG(LogMageGraph, Error, TEXT("Compile failed for %s (%d errors)"), *PackageName, Results.NumErrors);
        return false;
    }
    if (!bExisting)
    {
        UPackage* Package = Blueprint->GetOutermost();
        Package->MarkPackageDirty();
        const FString Filename = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
        FSavePackageArgs SaveArgs;
        SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
        if (!UPackage::SavePackage(Package, Blueprint, *Filename, SaveArgs))
        {
            UE_LOG(LogMageGraph, Error, TEXT("Could not save %s"), *Filename);
            return false;
        }
    }
    UE_LOG(LogMageGraph, Display, TEXT("%s %s, %d verified clips (%d compiler warnings)"),
        bExisting ? TEXT("Checked") : TEXT("Created"), *PackageName, Clips.Num(), Results.NumWarnings);
    return true;
}
}

UMakeMageAnimCommandlet::UMakeMageAnimCommandlet()
{
    IsClient = false;
    IsServer = false;
    IsEditor = true;
    LogToConsole = true;
}

int32 UMakeMageAnimCommandlet::Main(const FString& Params)
{
    const bool bValidateOnly = FParse::Param(*Params, TEXT("ValidateOnly"));
    return UMageAssetLibrary::BuildMageGraphs(bValidateOnly) ? 0 : 1;
}

bool UMageAssetLibrary::BuildMageGraphs(bool bValidateOnly)
{
    const bool bHero = MageGraph::Prepare(TEXT("Hero"), {
        {TEXT("Idle"), NAME_None},
        {TEXT("Running"), TEXT("bForward")},
        {TEXT("RunBack"), TEXT("bBack")},
        {TEXT("RunLeft"), TEXT("bLeft")},
        {TEXT("RunRight"), TEXT("bRight")},
        {TEXT("SpellCast"), TEXT("bAttack"), false, MageRules::CastRate},
        {TEXT("Death"), TEXT("bDead"), false}
    }, bValidateOnly);
    const bool bZombie = MageGraph::Prepare(TEXT("Zombie"), {
        {TEXT("Idle"), NAME_None},
        {TEXT("Walk"), TEXT("bForward"), true, MageRules::WalkRate},
        {TEXT("Running"), TEXT("bRun")},
        {TEXT("HitRight"), TEXT("bAttack"), false, MageRules::SwingRate},
        {TEXT("FallBack"), TEXT("bDead"), false}
    }, bValidateOnly);
    return bHero && bZombie;
}
