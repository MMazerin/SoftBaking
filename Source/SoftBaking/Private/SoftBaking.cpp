#include "CoreMinimal.h"
#include "ToolMenus.h"
#include "Editor.h"
#include "FileHelpers.h"
#include "Engine/World.h"
#include "Engine/Level.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/StaticMesh.h"
#include "StaticMeshResources.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Texture2D.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionTextureSample.h"
#include "MaterialEditingLibrary.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "UObject/SavePackage.h"
#include "Misc/MessageDialog.h"
#include "Misc/ScopedSlowTask.h"
#include "Misc/PackageName.h"
#include "EngineUtils.h"
#include "RHI.h"
#include "AssetCompilingManager.h"
#include "Components/LightComponentBase.h"

namespace SoftBake
{
bool Capture(UStaticMeshComponent* Mesh, const TArray<UStaticMeshComponent*>& Scene,
    int32 Size, TArray<FFloat16Color>& Pixels, FString& Reason);
bool Backup(const FString& Map, const FString& Destination, const FString& Package);

static bool SaveAsset(UObject* Asset)
{
    UPackage* P = Asset->GetOutermost();
    FAssetRegistryModule::AssetCreated(Asset);
    Asset->MarkPackageDirty();
    const FString File = FPackageName::LongPackageNameToFilename(P->GetName(), TEXT(".uasset"));
    FSavePackageArgs Args;
    Args.TopLevelFlags = RF_Public | RF_Standalone;
    return UPackage::SavePackage(P, Asset, *File, Args);
}

static UMaterial* WriteSurface(const FString& Base, int32 Channel, int32 Size,
    const TArray<FFloat16Color>& Pixels)
{
    const EObjectFlags Flags = RF_Public | RF_Standalone | RF_Transactional;
    UTexture2D* T = NewObject<UTexture2D>(CreatePackage(*(Base + TEXT("_HDR"))),
        *FPackageName::GetShortName(Base + TEXT("_HDR")), Flags);
    T->Source.Init(Size, Size, 1, 1, TSF_RGBA16F, reinterpret_cast<const uint8*>(Pixels.GetData()));
    T->SRGB = false;
    T->CompressionSettings = TC_HDR_Compressed;
    T->PostEditChange();
    if (!SaveAsset(T)) return nullptr;
    UMaterial* M = NewObject<UMaterial>(CreatePackage(*Base), *FPackageName::GetShortName(Base), Flags);
    M->SetShadingModel(MSM_Unlit);
    auto* Sample = Cast<UMaterialExpressionTextureSample>(
        UMaterialEditingLibrary::CreateMaterialExpression(M, UMaterialExpressionTextureSample::StaticClass(), -400, 0));
    if (!Sample) return nullptr;
    Sample->Texture = T;
    Sample->ConstCoordinate = Channel;
    Sample->SamplerType = SAMPLERTYPE_LinearColor;
    if (!UMaterialEditingLibrary::ConnectMaterialProperty(Sample, TEXT("RGB"), MP_EmissiveColor)) return nullptr;
    M->PostEditChange();
    return SaveAsset(M) ? M : nullptr;
}

static TArray<UStaticMeshComponent*> Candidates(UWorld* W)
{
    TArray<UStaticMeshComponent*> Result;
    for (TActorIterator<AStaticMeshActor> It(W); It; ++It)
    {
        if (It->GetClass() != AStaticMeshActor::StaticClass() || It->GetLevel() != W->PersistentLevel ||
            It->ActorHasTag(TEXT("SoftBakeSkip")) || It->IsHidden() || It->IsEditorOnly() ||
            It->GetParentActor() || It->IsHiddenEd()) continue;
        auto* C = It->GetStaticMeshComponent();
        if (!C || C->Mobility != EComponentMobility::Static || !C->IsVisible()) continue;
        UStaticMesh* S = C->GetStaticMesh();
        if (!S || S->IsCompiling() || !S->GetRenderData() || !S->GetRenderData()->LODResources.Num()) continue;
        const auto& LOD = S->GetRenderData()->LODResources[0];
        const int32 UV = S->GetLightMapCoordinateIndex();
        if (UV < 0 || UV >= int32(LOD.VertexBuffers.StaticMeshVertexBuffer.GetNumTexCoords())) continue;
        bool Opaque = C->GetNumMaterials() > 0;
        for (int32 I = 0; I < C->GetNumMaterials(); ++I)
        {
            auto* M = C->GetMaterial(I);
            if (!M || M->GetBlendMode() != BLEND_Opaque || M->IsTwoSided()) Opaque = false;
        }
        if (Opaque) Result.Add(C);
    }
    return Result;
}

// Count unconverted surfaces in the whole level, including Blueprint components.
// Unknown material slots are treated conservatively. Do not rely on candidate count.
static int32 LightingDependencies(UWorld* W)
{
    int32 Count = 0;
    for (TActorIterator<AActor> It(W); It; ++It)
    {
        if (It->IsEditorOnly()) continue;
        TInlineComponentArray<UPrimitiveComponent*> Primitives;
        It->GetComponents(Primitives);
        for (auto* C : Primitives)
        {
            if (C->IsEditorOnly()) continue;
            const int32 Slots = C->GetNumMaterials();
            for (int32 I = 0; I < Slots; ++I)
            {
                auto* M = C->GetMaterial(I);
                if (!M || !M->GetShadingModels().HasOnlyShadingModel(MSM_Unlit))
                {
                    ++Count;
                    UE_LOG(LogTemp, Display, TEXT("Soft Baking retains lights for %s / %s"),
                        *It->GetActorLabel(), *C->GetName());
                    break;
                }
            }
        }
    }
    return Count;
}

static FString Run(bool Analyze, int32 Size, bool Interactive)
{
    if (!GEditor || GEditor->PlayWorld) return TEXT("Stop PIE before running Soft Baking.");
    UWorld* W = GEditor->GetEditorWorldContext().World();
    if (!W || !W->PersistentLevel || W->GetWorldPartition() || W->PersistentLevel->IsUsingExternalActors()
        || W->GetStreamingLevels().Num() || W->GetNumLevels() != 1)
        return TEXT("Only standalone, non-partitioned maps with internal actors are supported.");
    UPackage* Source = W->GetOutermost();
    const FString Package = Source->GetName();
    const int32 Count = Candidates(W).Num();
    if (Analyze || Count == 0) return FString::Printf(TEXT("%d candidate(s). UV and visibility checks run during baking."), Count);
    if (!Package.StartsWith(TEXT("/Game/")) || Source->IsDirty() || GUsingNullRHI)
        return TEXT("Save the map under /Game and use a graphics device.");
    const FString Map = FPackageName::LongPackageNameToFilename(Package, TEXT(".umap"));
    const FString Id = FDateTime::UtcNow().ToString(TEXT("%Y%m%d_%H%M%S_")) + FGuid::NewGuid().ToString().Left(8);
    const FString Folder = TEXT("/Game/SoftBaking/B_") + Id;
    const FString Output = Folder / TEXT("Baked");
    const FString File = FPackageName::LongPackageNameToFilename(Output, TEXT(".umap"));
    const FString Destination = FPaths::ProjectSavedDir() / TEXT("SoftBaking/Backups") / Id;
    if (Interactive && FMessageDialog::Open(EAppMsgType::YesNo, FText::FromString(
        FString::Printf(TEXT("Back up %s and switch to %s?\n%d candidates, %d px. You can keep lights for excluded objects."),
            *Package, *Output, Count, Size))) != EAppReturnType::Yes) return TEXT("Cancelled.");
    if (IFileManager::Get().DirectoryExists(*FPaths::GetPath(File)) || !Backup(Map, Destination, Package))
        return TEXT("Backup or destination check failed. Conversion stopped.");
    UE_LOG(LogTemp, Display, TEXT("Soft Baking backup: %s"), *Destination);
    if (!FEditorFileUtils::SaveMap(W, File)) return TEXT("Save As failed.");
    W = GEditor->GetEditorWorldContext().World();
    if ((!W || W->GetOutermost()->GetName() != Output) &&
        !FEditorFileUtils::LoadMap(File, false, false)) return TEXT("Cannot open output.");
    W = GEditor->GetEditorWorldContext().World();
    if (!W || W->GetOutermost()->GetName() != Output) return TEXT("Output mismatch. Stopped.");
    FAssetCompilingManager::Get().FinishAllCompilation();
    auto Meshes = Candidates(W);
    FScopedSlowTask Progress(Meshes.Num(), FText::FromString(TEXT("Soft Baking")));
    if (Interactive) Progress.MakeDialog(true);
    TMap<UStaticMeshComponent*, UMaterial*> Pending;
    int32 Index = 0;
    for (auto* C : Meshes)
    {
        if (Progress.ShouldCancel()) return TEXT("Cancelled before assignment. Partial assets may remain.");
        Progress.EnterProgressFrame(1, FText::FromString(C->GetOwner()->GetActorLabel()));
        TArray<FFloat16Color> Pixels;
        FString Reason;
        if (!Capture(C, Meshes, Size, Pixels, Reason))
        {
            UE_LOG(LogTemp, Display, TEXT("Soft Baking skipped %s: %s"), *C->GetOwner()->GetActorLabel(), *Reason);
            continue;
        }
        UMaterial* M = WriteSurface(Folder / FString::Printf(TEXT("M_%05d"), ++Index),
            C->GetStaticMesh()->GetLightMapCoordinateIndex(), Size, Pixels);
        if (!M) return TEXT("Asset save failed. Partial output retained.");
        Pending.Add(C, M);
    }
    // Never let an earlier baked material influence later captures.
    for (const auto& Pair : Pending)
    {
        Pair.Key->Modify();
        for (int32 I = 0; I < Pair.Key->GetNumMaterials(); ++I)
            Pair.Key->SetMaterial(I, Pair.Value);
    }
    const int32 Remaining = LightingDependencies(W);
    const bool Locked = Remaining > 0 || Pending.Num() != Count || Pending.Num() != Meshes.Num();
    if (!Locked && Pending.Num() && Interactive && FMessageDialog::Open(EAppMsgType::YesNo, FText::FromString(
        FString::Printf(TEXT("Converted %d/%d candidates. Disable native light actors in the copy? No lit material slots detected. Dynamic or spawned objects may still need lights."), Pending.Num(), Meshes.Num()))) == EAppReturnType::Yes)
    {
        for (TActorIterator<AActor> It(W); It; ++It)
        {
            if (!It->GetClass()->HasAnyClassFlags(CLASS_Native) || It->GetParentActor() ||
                It->ActorHasTag(TEXT("SoftBakeSkip"))) continue;
            if (auto* Light = Cast<ULightComponentBase>(It->GetRootComponent()))
            {
                Light->Modify();
                Light->SetVisibility(false);
            }
        }
    }
    if (!FEditorFileUtils::SaveMap(W, File)) return TEXT("Final save failed. Inspect the open copy.");
    const FString Notice = Locked ? FString::Printf(
        TEXT("\nLights kept: %d potentially lit components or incomplete bake. See Output Log."), Remaining) : FString();
    return FString::Printf(TEXT("Baked %d/%d.%s\n%s\nBackup: %s"), Pending.Num(), Meshes.Num(), *Notice, *Output, *Destination);
}
}

class FSoftBakingModule : public IModuleInterface
{
public:
    void StartupModule() override
    {
        if (!IsRunningCommandlet())
            UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FSoftBakingModule::Register));
    }
    void ShutdownModule() override
    {
        if (!IsRunningCommandlet())
        {
            UToolMenus::UnRegisterStartupCallback(this);
            UToolMenus::UnregisterOwner(this);
        }
    }
    void Register()
    {
        FToolMenuOwnerScoped Owner(this);
        auto& Section = UToolMenus::Get()->ExtendMenu("LevelEditor.MainMenu.Tools")->AddSection(
            "SoftBaking", FText::FromString(TEXT("Soft Baking")));
        for (int32 Size : {0, 256, 512, 1024})
        {
            const FString Title = Size ? FString::Printf(TEXT("Backup + Bake (%d px)"), Size) : TEXT("Analyze level");
            Section.AddMenuEntry(*FString::Printf(TEXT("SoftBake%d"), Size), FText::FromString(Title),
                FText::FromString(TEXT("Soft Baking | Static meshes")), FSlateIcon(),
                FUIAction(FExecuteAction::CreateLambda([Size] {
                    FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(SoftBake::Run(!Size, Size, true)));
                })));
        }
    }
};

IMPLEMENT_MODULE(FSoftBakingModule, SoftBaking)

#if WITH_DEV_AUTOMATION_TESTS
#include "Tests/AutomationEditorCommon.h"
#include "Misc/AutomationTest.h"
#include "Misc/SecureHash.h"
#include "Engine/DirectionalLight.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoftBakingSmoke, "SoftBaking.IsolatedCube",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoftBakingSmoke::RunTest(const FString&)
{
    if (!FParse::Param(FCommandLine::Get(), TEXT("SoftBakingScratch")) ||
        FString(FApp::GetProjectName()) != TEXT("HostProject") || !FApp::IsUnattended())
    {
        AddWarning(TEXT("Requires unattended temporary HostProject with -SoftBakingScratch"));
        return true;
    }
    UWorld* W = FAutomationEditorCommonUtils::CreateNewMap();
    if (!W) return false;
    auto* Cube = W->SpawnActor<AStaticMeshActor>();
    auto* Asset = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (!Asset || !Cube) return false;
    Cube->GetStaticMeshComponent()->SetStaticMesh(Asset);
    auto* Skipped = W->SpawnActor<AStaticMeshActor>(FVector(500, 0, 0), FRotator::ZeroRotator);
    Skipped->Tags.Add(TEXT("SoftBakeSkip"));
    Skipped->GetStaticMeshComponent()->SetStaticMesh(Asset);
    W->SpawnActor<ADirectionalLight>();
    FAssetCompilingManager::Get().FinishAllCompilation();
    const FString Root = TEXT("/Game/Test_") + FGuid::NewGuid().ToString();
    const FString Source = FPackageName::LongPackageNameToFilename(Root, TEXT(".umap"));
    if (!FEditorFileUtils::SaveMap(W, Source)) return false;
    const auto Original = FMD5Hash::HashFile(*Source);
    W->GetOutermost()->SetDirtyFlag(true);
    TestTrue(TEXT("Dirty level blocked"), SoftBake::Run(false, 256, false).StartsWith(TEXT("Save the map")));
    W->GetOutermost()->SetDirtyFlag(false);
    const FString Report = SoftBake::Run(false, 256, false);
    AddInfo(Report);
    if (!TestTrue(TEXT("Converted cube"), Report.StartsWith(TEXT("Baked 1/1")))) return false;
    FString Head, BackupPath;
    if (!Report.Split(TEXT("Backup: "), &Head, &BackupPath)) return false;
    TestTrue(TEXT("Source unchanged"), Original.IsValid() && Original == FMD5Hash::HashFile(*Source));
    TestTrue(TEXT("Backup matches"), Original == FMD5Hash::HashFile(*(BackupPath / FPaths::GetCleanFilename(Source))));
    TestFalse(TEXT("Refuses overwrite"), SoftBake::Backup(Source, BackupPath, Root));
    W = GEditor->GetEditorWorldContext().World();
    if (SoftBake::Candidates(W).Num() != 1) return false;
    Cube = CastChecked<AStaticMeshActor>(SoftBake::Candidates(W)[0]->GetOwner());
    TestTrue(TEXT("Output distinct"), W->GetOutermost()->GetName().StartsWith(TEXT("/Game/SoftBaking/")));
    TestTrue(TEXT("Unlit"), Cube->GetStaticMeshComponent()->GetMaterial(0)->GetShadingModels().HasShadingModel(MSM_Unlit));
    const FString BakedFile = FPackageName::LongPackageNameToFilename(W->GetOutermost()->GetName(), TEXT(".umap"));
    const FString TexName = Cube->GetStaticMeshComponent()->GetMaterial(0)->GetOutermost()->GetName() + TEXT("_HDR");
    auto* Tex = LoadObject<UTexture2D>(nullptr, *(TexName + TEXT(".") + FPackageName::GetShortName(TexName)));
    TArray64<uint8> Bytes;
    if (!Tex || !Tex->Source.GetMipData(Bytes, 0) || Bytes.Num() != 256 * 256 * sizeof(FFloat16Color)) return false;
    float Peak = 0;
    for (int32 I = 0; I < 256 * 256; ++I)
        Peak = FMath::Max(Peak, reinterpret_cast<const FFloat16Color*>(Bytes.GetData())[I].R.GetFloat());
    AddInfo(FString::Printf(TEXT("HDR peak red: %f"), Peak));
    TestTrue(TEXT("Lit pixels"), Peak > .01f);
    if (!FEditorFileUtils::LoadMap(Source, false, false)) return false;
    W = GEditor->GetEditorWorldContext().World();
    auto OriginalMeshes = SoftBake::Candidates(W);
    if (OriginalMeshes.Num() != 1) return false;
    TestFalse(TEXT("Original still lit"), OriginalMeshes[0]->GetMaterial(0)->GetShadingModels().HasShadingModel(MSM_Unlit));
    if (!FEditorFileUtils::LoadMap(BakedFile, false, false)) return false;
    W = GEditor->GetEditorWorldContext().World();
    int32 Lit = 0, Unlit = 0;
    for (TActorIterator<AStaticMeshActor> It(W); It; ++It)
    {
        const bool Baked = It->GetStaticMeshComponent()->GetMaterial(0)->GetShadingModels().HasShadingModel(MSM_Unlit);
        if (Baked) ++Unlit;
        else if (It->ActorHasTag(TEXT("SoftBakeSkip"))) ++Lit;
    }
    TestTrue(TEXT("Lighting guard for excluded cube"), SoftBake::LightingDependencies(W) > 0);
    TestTrue(TEXT("Separate persisted meshes and skip tag"), Lit == 1 && Unlit == 1);
    return true;
}
#endif

#if WITH_DEV_AUTOMATION_TESTS && ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 9
#include "StageTest.inl"
#endif
