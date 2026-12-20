#include "CoreMinimal.h"
#include "HAL/IConsoleManager.h"
#include "ShaderCompiler.h"
#include "RenderingThread.h"
#include "Misc/FileHelper.h"
#include "ToolMenus.h"
#include "Editor.h"
#include "FileHelpers.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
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

#if ENGINE_MINOR_VERSION >= 9
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionReflectionVectorWS.h"
#include "Materials/MaterialExpressionFresnel.h"
#include "Materials/MaterialExpressionPixelNormalWS.h"
#endif

namespace SoftBake
{
struct FDirectScene;
#if WITH_DEV_AUTOMATION_TESTS
bool CheckDirectShadow();
#endif
TSharedPtr<FDirectScene> BuildDirect(UWorld* W);
bool Capture(UStaticMeshComponent* Mesh, const TArray<UStaticMeshComponent*>& Scene,
    int32 Size, TArray<FFloat16Color>& Pixels, FString& Reason, FDirectScene* Direct, bool Lumen,
    bool Recover, int32& Channel, int32& Estimated);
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

#if ENGINE_MINOR_VERSION >= 9
#include "Proxies.inl"
#endif

static UMaterial* WriteSurface(const FString& Base, int32 Channel, int32 Size,
    const TArray<FFloat16Color>& Pixels, UMaterial* Ground)
{
    const EObjectFlags Flags = RF_Public | RF_Standalone | RF_Transactional;
    UTexture2D* T = NewObject<UTexture2D>(CreatePackage(*(Base + TEXT("_HDR"))),
        *FPackageName::GetShortName(Base + TEXT("_HDR")), Flags);
    T->Source.Init(Size, Size, 1, 1, TSF_RGBA16F, reinterpret_cast<const uint8*>(Pixels.GetData()));
    T->SRGB = false;
    T->CompressionSettings = TC_HDR_Compressed;
    T->PostEditChange();
    if (!SaveAsset(T)) return nullptr;
    UMaterial* M = Ground ? DuplicateObject<UMaterial>(Ground, CreatePackage(*Base), *FPackageName::GetShortName(Base))
        : NewObject<UMaterial>(CreatePackage(*Base), *FPackageName::GetShortName(Base), Flags);
    if (!M) return nullptr;
    M->SetFlags(Flags);
    M->SetShadingModel(MSM_Unlit);
    auto* Sample = Cast<UMaterialExpressionTextureSample>(
        UMaterialEditingLibrary::CreateMaterialExpression(M, UMaterialExpressionTextureSample::StaticClass(), -400, 0));
    if (!Sample) return nullptr;
    Sample->Texture = T;
    Sample->ConstCoordinate = Channel;
    Sample->SamplerType = SAMPLERTYPE_LinearColor;
#if ENGINE_MINOR_VERSION >= 9
    if (Ground)
    {
        auto* E = Node<UMaterialExpressionCustom>(M, -200, 200);
        if (!E) return nullptr;
        E->Inputs.Reset();
        E->OutputType = CMOT_Float3;
        if (!BaseInput(M, E)) return nullptr;
        Input(E, TEXT("VisibilityMask"), Sample);
        E->Code = TEXT("return Albedo.rgb * VisibilityMask.r * 2.36;");
        auto& Emission = M->GetEditorOnlyData()->EmissiveColor;
        Emission.UseConstant = false;
        Emission.Connect(0, E);
    }
    else
#endif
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
                    UE_LOG(LogTemp, Display, TEXT("Soft Baking — lumières conservées pour / retains lights for %s / %s"),
                        *It->GetActorLabel(), *C->GetName());
                    break;
                }
            }
        }
    }
    return Count;
}

// Check the live material slots again immediately before changing any light.
static int32 DisableNativeLights(UWorld* W, bool Locked)
{
    if (Locked || LightingDependencies(W) > 0) return 0;
    int32 Disabled = 0;
    for (TActorIterator<AActor> It(W); It; ++It)
    {
        if (!It->GetClass()->HasAnyClassFlags(CLASS_Native) || It->GetParentActor() ||
            It->ActorHasTag(TEXT("SoftBakeSkip"))) continue;
        if (auto* Light = Cast<ULightComponentBase>(It->GetRootComponent()))
        {
            if (!Light->IsVisible()) continue;
            Light->Modify();
            Light->SetVisibility(false);
            ++Disabled;
        }
    }
    return Disabled;
}

// Generate a fresh lightmap layout on a duplicate only. The original mesh may
// be shared by actors in other maps, including excluded Blueprint components.
static UStaticMesh* RepackUVs(UStaticMesh* Original, const FString& Path)
{
    if (!Original || Original->GetNumSourceModels() != 1 || !Original->IsMeshDescriptionValid(0)) return nullptr;
    const auto& LOD = Original->GetRenderData()->LODResources[0];
    const int32 Target = LOD.VertexBuffers.StaticMeshVertexBuffer.GetNumTexCoords();
    if (Target < 1 || Target >= MAX_STATIC_TEXCOORDS) return nullptr;
    UStaticMesh* Copy = DuplicateObject<UStaticMesh>(Original, CreatePackage(*Path), *FPackageName::GetShortName(Path));
    if (!Copy) return nullptr;
    Copy->SetFlags(RF_Public | RF_Standalone | RF_Transactional);
    auto& Settings = Copy->GetSourceModel(0).BuildSettings;
    Settings.bGenerateLightmapUVs = true;
    Settings.MinLightmapResolution = 256;
    Settings.SrcLightmapIndex = 0;
    Settings.DstLightmapIndex = Target;
    Copy->SetLightMapCoordinateIndex(Target);
    Copy->Build(true);
    FAssetCompilingManager::Get().FinishAllCompilation();
    if (!Copy->GetRenderData() || !Copy->GetRenderData()->LODResources.Num() ||
        int32(Copy->GetRenderData()->LODResources[0].VertexBuffers.StaticMeshVertexBuffer.GetNumTexCoords()) <= Target)
        return nullptr;
    return Copy;
}

static FString Run(bool Analyze, int32 Size, bool Interactive, bool Direct = false, bool Lumen = false, bool Offline = false)
{
    if (!GEditor || GEditor->PlayWorld) return TEXT("Arrêtez le mode jeu avant de lancer Soft Baking.\nStop PIE before running Soft Baking.");
    UWorld* W = GEditor->GetEditorWorldContext().World();
    if (!W || !W->PersistentLevel || W->GetWorldPartition() || W->PersistentLevel->IsUsingExternalActors()
        || W->GetStreamingLevels().Num() || W->GetNumLevels() != 1)
        return TEXT("Utilisez une carte autonome sans partition ni acteurs externes.\nOnly standalone, non-partitioned maps with internal actors are supported.");
    if (W->GetWorldSettings()->ActorHasTag(TEXT("SoftBaking.NoLighting.v1")))
        return TEXT("Repartez de la carte éclairée. / Start from the lit source map.");
    if (Offline && Interactive && FMessageDialog::Open(EAppMsgType::YesNo, FText::FromString(TEXT(
        "Copie expérimentale. Estimer les zones invisibles et couper tout éclairage et Lumen en jeu ? Les exclusions, vitres, Blueprints et objets dynamiques seront aussi affichés sans éclairage.\n\n"
        "Experimental copy. Estimate unseen regions and disable lighting and Lumen in game? Exclusions, glass, Blueprints and dynamic objects will also render without lighting."))) != EAppReturnType::Yes)
        return TEXT("Annulé. / Cancelled.");
    UPackage* Source = W->GetOutermost();
    const FString Package = Source->GetName();
    const int32 Count = Candidates(W).Num();
    if (Analyze || Count == 0) return FString::Printf(TEXT("%d candidat(s). UV et visibilité vérifiés pendant le bake.\n%d candidate(s). UV and visibility checks run during baking."), Count, Count);
    if (!Package.StartsWith(TEXT("/Game/")) || Source->IsDirty() || GUsingNullRHI)
        return TEXT("Enregistrez la carte sous /Game et utilisez un périphérique graphique.\nSave the map under /Game and use a graphics device.");
#if ENGINE_MINOR_VERSION >= 1
    if (Lumen)
    {
        auto Enabled = [](const TCHAR* Name)
        {
            auto* V = IConsoleManager::Get().FindConsoleVariable(Name);
            return V && V->GetInt() == 1;
        };
        if (Direct || !Enabled(TEXT("r.DynamicGlobalIlluminationMethod")) ||
            !Enabled(TEXT("r.Lumen.DiffuseIndirect.Allow")) || !Enabled(TEXT("r.GenerateMeshDistanceFields")) ||
            GMaxRHIFeatureLevel < ERHIFeatureLevel::SM6)
            return TEXT("Activez Lumen GI, les champs de distance, SM6 et la qualité GI élevée.\nEnable Lumen GI, mesh distance fields, SM6 and High GI quality.");
    }
#else
    if (Lumen) return TEXT("UE 5.1+ requis / UE 5.1+ required");
#endif
    const FString Map = FPackageName::LongPackageNameToFilename(Package, TEXT(".umap"));
    const FString Id = FDateTime::UtcNow().ToString(TEXT("%Y%m%d_%H%M%S_")) + FGuid::NewGuid().ToString().Left(8);
    const FString Folder = TEXT("/Game/SoftBaking/B_") + Id;
    const FString Output = Folder / TEXT("Baked");
    const FString File = FPackageName::LongPackageNameToFilename(Output, TEXT(".umap"));
    const FString Destination = FPaths::ProjectSavedDir() / TEXT("SoftBaking/Backups") / Id;
    if (Interactive && FMessageDialog::Open(EAppMsgType::YesNo, FText::FromString(
        FString::Printf(TEXT("Sauvegarder %s et ouvrir %s ?\n%d candidats, %d px. Vous pouvez garder les lumières pour les objets exclus.\n\nBack up %s and switch to %s?\n%d candidates, %d px. You can keep lights for excluded objects."),
            *Package, *Output, Count, Size, *Package, *Output, Count, Size))) != EAppReturnType::Yes) return TEXT("Annulé.\nCancelled.");
    if (IFileManager::Get().DirectoryExists(*FPaths::GetPath(File)) || !Backup(Map, Destination, Package))
        return TEXT("Échec de la sauvegarde ou de la vérification de la destination. Conversion arrêtée.\nBackup or destination check failed. Conversion stopped.");
    UE_LOG(LogTemp, Display, TEXT("Sauvegarde / Soft Baking backup: %s"), *Destination);
    if (!FEditorFileUtils::SaveMap(W, File)) return TEXT("Échec de l’enregistrement de la copie.\nSave As failed.");
    W = GEditor->GetEditorWorldContext().World();
    if ((!W || W->GetOutermost()->GetName() != Output) &&
        !FEditorFileUtils::LoadMap(File, false, false)) return TEXT("Impossible d’ouvrir la copie.\nCannot open output.");
    W = GEditor->GetEditorWorldContext().World();
    if (!W || W->GetOutermost()->GetName() != Output) return TEXT("La carte active ne correspond pas à la copie. Arrêt.\nOutput mismatch. Stopped.");
    FAssetCompilingManager::Get().FinishAllCompilation();
    if (GShaderCompilingManager) GShaderCompilingManager->FinishAllCompilation();
    W->SendAllEndOfFrameUpdates();
    FlushRenderingCommands();
    auto Meshes = Candidates(W);
    FScopedSlowTask Progress(Meshes.Num(), FText::FromString(TEXT("Soft Baking")));
    if (Interactive) Progress.MakeDialog(true);
    TMap<UStaticMeshComponent*, UMaterial*> Pending;
    TSharedPtr<FDirectScene> Scene;
    if (Direct) Scene = BuildDirect(W);
    FString Audit = FString::Printf(TEXT("Source %s\nCopie / Copy %s\nMode %s | %d px\n"), *Package, *Output,
        Direct ? TEXT("UV Direct") : Lumen ? TEXT("Lumen GI") : TEXT("Capture"), Size);
    int32 Index = 0;
    for (auto* C : Meshes)
    {
        if (Progress.ShouldCancel()) return TEXT("Annulé avant affectation. Des assets partiels peuvent subsister.\nCancelled before assignment. Partial assets may remain.");
        Progress.EnterProgressFrame(1, FText::FromString(C->GetOwner()->GetActorLabel()));
        UMaterial* Ground = nullptr;
#if ENGINE_MINOR_VERSION >= 9
        if (Offline && C->GetOwner()->ActorHasTag(TEXT("SoftBakeGround")))
        {
            Ground = Cast<UMaterial>(C->GetMaterial(0));
            bool Uniform = Ground && !Ground->bUseMaterialAttributes;
            for (int32 Slot = 1; Slot < C->GetNumMaterials(); ++Slot)
                if (C->GetMaterial(Slot) != Ground) Uniform = false;
            if (!Ground || !Uniform || (!Ground->GetEditorOnlyData()->BaseColor.Expression && !Ground->GetEditorOnlyData()->BaseColor.UseConstant))
            {
                Audit += TEXT("Sol incompatible / Unsupported ground\n");
                continue;
            }
        }
#endif
        const int32 Resolution = Ground ? 1024 : Size;
        TArray<FFloat16Color> Pixels;
        FString Reason;
        int32 Channel = C->GetStaticMesh()->GetLightMapCoordinateIndex();
        int32 Estimated = 0;
        bool Ready = Capture(C, Meshes, Resolution, Pixels, Reason, Scene.Get(), Lumen, Offline, Channel, Estimated);
        UStaticMesh* Original = C->GetStaticMesh();
        if (!Ready && Offline && Reason.Contains(TEXT("invalid or overlapping UVs")))
        {
            UStaticMesh* Repacked = RepackUVs(Original, Folder / FString::Printf(TEXT("SM_%05d"), Meshes.IndexOfByKey(C)));
            if (Repacked && C->SetStaticMesh(Repacked))
            {
                W->SendAllEndOfFrameUpdates();
                FlushRenderingCommands();
                Channel = Repacked->GetLightMapCoordinateIndex();
                Ready = Capture(C, Meshes, Resolution, Pixels, Reason, nullptr, Lumen, true, Channel, Estimated);
            }
        }
        if (Ready)
        {
            Ready = false;
            Reason = TEXT("texture noire / black texture");
            for (const auto& Pixel : Pixels)
            {
                const float R = Pixel.R.GetFloat(), G = Pixel.G.GetFloat(), B = Pixel.B.GetFloat();
                if (!FMath::IsFinite(R + G + B))
                {
                    Ready = false;
                    Reason = TEXT("valeur HDR invalide / invalid HDR value");
                    break;
                }
                if (R > 0 || G > 0 || B > 0) Ready = true;
            }
        }
        if (!Ready)
        {
            if (C->GetStaticMesh() != Original) C->SetStaticMesh(Original);
            Audit += FString::Printf(TEXT("Ignoré / Skipped %s | %s\n"), *C->GetOwner()->GetName(), *Reason);
            UE_LOG(LogTemp, Display, TEXT("Soft Baking — objet ignoré / skipped %s: %s"), *C->GetOwner()->GetActorLabel(), *Reason);
            continue;
        }
        if (C->GetStaticMesh() != Original)
        {
            if (!SaveAsset(C->GetStaticMesh())) return TEXT("Échec du mesh dupliqué. / Duplicate mesh save failed.");
            Audit += FString::Printf(TEXT("UV régénérés / Repacked UVs %s\n"), *C->GetStaticMesh()->GetPathName());
        }
        UMaterial* M = WriteSurface(Folder / FString::Printf(TEXT("M_%05d"), ++Index),
            Channel, Resolution, Pixels, Ground);
        if (!M) return TEXT("Échec de l’enregistrement des assets. Copie partielle conservée.\nAsset save failed. Partial output retained.");
        Audit += FString::Printf(TEXT("Prêt / Ready %s | %s\n"), *C->GetOwner()->GetName(), *M->GetPathName());
        if (Offline) Audit += FString::Printf(TEXT("UV %d | Texels estimés / Estimated texels %d\n"), Channel, Estimated);
        Pending.Add(C, M);
    }
    FAssetCompilingManager::Get().FinishAllCompilation();
    if (GShaderCompilingManager) GShaderCompilingManager->FinishAllCompilation();
    if (Progress.ShouldCancel()) return TEXT("Annulé avant affectation. / Cancelled before assignment.");
    // Never let an earlier baked material influence later captures.
    for (const auto& Pair : Pending)
    {
        Pair.Key->Modify();
        for (int32 I = 0; I < Pair.Key->GetNumMaterials(); ++I)
            Pair.Key->SetMaterial(I, Pair.Value);
    }
    W->SendAllEndOfFrameUpdates();
    FlushRenderingCommands();
    for (const auto& Pair : Pending)
    {
        for (int32 Slot = 0; Slot < Pair.Key->GetNumMaterials(); ++Slot)
            if (Pair.Key->GetMaterial(Slot) != Pair.Value)
                return TEXT("Affectation incomplète. Copie non finalisée.\nIncomplete assignment. Output not finalized.");
    }
#if ENGINE_MINOR_VERSION >= 9
    if (Offline && Pending.Num())
    {
        ApplyProxies(W, Folder, Audit);
        FAssetCompilingManager::Get().FinishAllCompilation();
        if (GShaderCompilingManager) GShaderCompilingManager->FinishAllCompilation();
    }
#endif
    const int32 Remaining = LightingDependencies(W);
    const bool Locked = Remaining > 0 || Pending.Num() != Count || Pending.Num() != Meshes.Num();
    int32 Disabled = 0;
    if (Offline && Pending.Num())
    {
        auto* Settings = W->GetWorldSettings();
        Settings->Modify();
        Settings->Tags.AddUnique(TEXT("SoftBaking.NoLighting.v1"));
        Audit += TEXT("Éclairage et Lumen coupés en jeu par SoftBakingRuntime / Lighting and Lumen disabled in game by SoftBakingRuntime\n");
    }
    if (!Offline && !Locked && Pending.Num() && Interactive && FMessageDialog::Open(EAppMsgType::YesNo, FText::FromString(
        FString::Printf(TEXT("%d/%d candidats convertis. Désactiver les lumières natives dans la copie ? Aucun matériau éclairé détecté. Les objets dynamiques ou créés en jeu peuvent encore en avoir besoin.\n\nConverted %d/%d candidates. Disable native light actors in the copy? No lit material slots detected. Dynamic or spawned objects may still need lights."), Pending.Num(), Meshes.Num(), Pending.Num(), Meshes.Num()))) == EAppReturnType::Yes)
    {
        Disabled = DisableNativeLights(W, Locked);
    }
    if (!FEditorFileUtils::SaveMap(W, File)) return TEXT("Échec de l’enregistrement final. Vérifiez la copie ouverte.\nFinal save failed. Inspect the open copy.");
    Audit += FString::Printf(TEXT("Convertis / Converted %d/%d | Protection / Guard %d\n"), Pending.Num(), Meshes.Num(), int32(Locked));
    Audit += FString::Printf(TEXT("Lumières désactivées / Lights disabled %d\n"), Disabled);
    if (!FFileHelper::SaveStringToFile(Audit, *(Destination / TEXT("report.txt")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
        UE_LOG(LogTemp, Warning, TEXT("Rapport non écrit / Report write failed: %s"), *Destination);
    if (Offline && Pending.Num())
        return FString::Printf(TEXT("%d/%d convertis. Éclairage et Lumen coupés en jeu uniquement. %d composants potentiellement affectés.\nBaked %d/%d. Lighting and Lumen disabled in game only. %d potentially affected components.\n%s\n%s"), Pending.Num(), Meshes.Num(), Remaining, Pending.Num(), Meshes.Num(), Remaining, *Output, *Destination);
    const FString Notice = Locked ? FString::Printf(
        TEXT("\nLights kept: %d potentially lit components or incomplete bake. See Output Log."), Remaining) : FString();
    const FString French = Interactive ? FString::Printf(TEXT("%d/%d objets convertis. %s\nCarte %s\nSauvegarde %s\n\n"),
        Pending.Num(), Meshes.Num(), Locked ? *FString::Printf(TEXT("Lumières conservées. %d composants potentiellement éclairés ou bake incomplet. Voir le journal."), Remaining) : TEXT(""),
        *Output, *Destination) : FString();
    return French + FString::Printf(TEXT("Baked %d/%d.%s\n%s\nBackup: %s"), Pending.Num(), Meshes.Num(), *Notice, *Output, *Destination);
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
        TArray<int32> Options = {0, 256, 512, 1024, -256, -512, -1024};
#if ENGINE_MINOR_VERSION >= 1
        Options.Add(1512);
        Options.Add(2512);
#endif
        for (int32 Option : Options)
        {
            const bool Offline = Option == 2512;
            const bool Lumen = Option == 1512 || Offline;
            const int32 Size = Lumen ? 512 : FMath::Abs(Option);
            const bool Direct = Option < 0;
            const FString Title = Offline ? TEXT("Copie sans éclairage en jeu / Lighting-free game copy (512 px, expérimental / experimental)") : Lumen ? TEXT("Sauvegarde + Lumen GI / Backup + Lumen GI (512 px, alpha)") : Direct ? FString::Printf(TEXT("Sauvegarde + UV Direct expérimental / Backup + UV Direct (experimental, %d px)"), Size) : Size ? FString::Printf(TEXT("Sauvegarde + Bake / Backup + Bake (%d px)"), Size) : TEXT("Analyser le niveau / Analyze level");
            Section.AddMenuEntry(*FString::Printf(TEXT("SoftBake%d"), Option), FText::FromString(Title),
                FText::FromString(Offline ? TEXT("UE 5.9+ : tags acteurs SoftBakeGround (sol), SoftBakeFoliage (feuillage) et SoftBakeGlass (verre). / UE 5.9+ actor tags SoftBakeGround (ground), SoftBakeFoliage (foliage) and SoftBakeGlass (glass).") : Lumen ? TEXT("Capture des rebonds diffus, sans reflets Lumen / Capture diffuse bounces without Lumen reflections") : Direct ? TEXT("Éclairage diffus direct sans capture. Sans Lumen ni reflets. / Direct diffuse lighting without captures. No Lumen or reflections.") : TEXT("Maillages statiques / Static meshes")), FSlateIcon(),
                FUIAction(FExecuteAction::CreateLambda([Size, Direct, Lumen, Offline] {
                    FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(SoftBake::Run(!Size, Size, true, Direct, Lumen, Offline)));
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
    TestTrue(TEXT("Dirty level blocked"), SoftBake::Run(false, 256, false).Contains(TEXT("Save the map")));
    W->GetOutermost()->SetDirtyFlag(false);
    const bool Direct = FParse::Param(FCommandLine::Get(), TEXT("SoftBakingUV"));
    if (Direct) TestTrue(TEXT("Directional shadow, point range, shadow toggle and spot cone"), SoftBake::CheckDirectShadow());
    const FString Report = SoftBake::Run(false, 256, false, Direct, FParse::Param(FCommandLine::Get(), TEXT("SoftBakingLumen")));
    AddInfo(Report);
    if (!TestTrue(TEXT("Converted cube"), Report.StartsWith(TEXT("Baked 1/1")))) return false;
    FString Head, BackupPath;
    if (!Report.Split(TEXT("Backup: "), &Head, &BackupPath)) return false;
    FString AuditText;
    TestTrue(TEXT("Rapport / Report"), FFileHelper::LoadFileToString(AuditText, *(BackupPath / TEXT("report.txt"))) &&
        AuditText.Contains(TEXT("Converted 1/1")) && AuditText.Contains(TEXT("Guard 1")));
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
    TestTrue(TEXT("Exclusion protégée / Exclusion protected"), SoftBake::DisableNativeLights(W, false) == 0);

    // Independent positive control. Never change the source or the persisted hybrid copy.
    W = FAutomationEditorCommonUtils::CreateNewMap();
    if (!W) return false;
    auto* Single = W->SpawnActor<AStaticMeshActor>();
    auto* Sun = W->SpawnActor<ADirectionalLight>();
    auto* Protected = W->SpawnActor<ADirectionalLight>();
    auto* Shape = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (!Single || !Shape || !Sun || !Protected) return false;
    Protected->Tags.Add(TEXT("SoftBakeSkip"));
    Single->GetStaticMeshComponent()->SetStaticMesh(Shape);
    FAssetCompilingManager::Get().FinishAllCompilation();
    const FString CleanFile = FPackageName::LongPackageNameToFilename(Root + TEXT("_Full"), TEXT(".umap"));
    if (!FEditorFileUtils::SaveMap(W, CleanFile)) return false;
    const auto CleanHash = FMD5Hash::HashFile(*CleanFile);
    const FString Full = SoftBake::Run(false, 256, false);
    if (!TestTrue(TEXT("Conversion complète / Complete bake"), Full.StartsWith(TEXT("Baked 1/1")) && !Full.Contains(TEXT("Lights kept")))) return false;
    W = GEditor->GetEditorWorldContext().World();
    if (!TestTrue(TEXT("Une lumière désactivée / One light disabled"), SoftBake::DisableNativeLights(W, false) == 1)) return false;
    const FString CopyFile = FPackageName::LongPackageNameToFilename(W->GetOutermost()->GetName(), TEXT(".umap"));
    if (CopyFile == CleanFile || !FEditorFileUtils::SaveMap(W, CopyFile) ||
        !FEditorFileUtils::LoadMap(CleanFile, false, false) || !FEditorFileUtils::LoadMap(CopyFile, false, false)) return false;
    W = GEditor->GetEditorWorldContext().World();
    int32 CheckedLights = 0;
    for (TActorIterator<ADirectionalLight> It(W); It; ++It)
    {
        ++CheckedLights;
        TestTrue(TEXT("État des lumières / Light visibility"), It->GetRootComponent()->IsVisible() == It->ActorHasTag(TEXT("SoftBakeSkip")));
    }
    TestTrue(TEXT("Original intact / Source intact"), CleanHash.IsValid() && CleanHash == FMD5Hash::HashFile(*CleanFile));
    return CheckedLights == 2;
}
#endif

#if WITH_DEV_AUTOMATION_TESTS && ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 9
#include "StageTest.inl"
#endif
