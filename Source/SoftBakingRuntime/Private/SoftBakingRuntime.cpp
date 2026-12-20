#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "SceneInterface.h"
#include "SceneView.h"
#include "SceneViewExtension.h"

namespace
{
class FBakedViews final : public FSceneViewExtensionBase
{
public:
    explicit FBakedViews(const FAutoRegister& Init) : FSceneViewExtensionBase(Init) {}
    // GameViewportClient reapplies the Lit preset after SetupViewFamily.
    void SetupViewFamily(FSceneViewFamily&) override {}
    void SetupView(FSceneViewFamily& Family, FSceneView&) override
    {
        UWorld* World = Family.Scene ? Family.Scene->GetWorld() : nullptr;
        if (!World || !World->IsGameWorld() || !World->PersistentLevel) return;
        const AWorldSettings* Settings = World->GetWorldSettings(false, false);
        if (!Settings || !Settings->ActorHasTag(TEXT("SoftBaking.NoLighting.v1"))) return;

        auto& Flags = Family.EngineShowFlags;
        Flags.SetLighting(false);
        Flags.SetDynamicShadows(false);
        Flags.SetGlobalIllumination(false);
        Flags.SetLumenGlobalIllumination(false);
        Flags.SetLumenReflections(false);
        Flags.SetReflectionEnvironment(false);
        Flags.SetScreenSpaceReflections(false);
        Flags.SetAmbientOcclusion(false);
    }
    void BeginRenderViewFamily(FSceneViewFamily&) override {}
};
}

class FSoftBakingRuntime : public IModuleInterface
{
    TSharedPtr<FBakedViews, ESPMode::ThreadSafe> Views;
public:
    void StartupModule() override
    {
        if (!IsRunningCommandlet() && !IsRunningDedicatedServer())
            Views = FSceneViewExtensions::NewExtension<FBakedViews>();
    }
    void ShutdownModule() override { Views.Reset(); }
};
IMPLEMENT_MODULE(FSoftBakingRuntime, SoftBakingRuntime)
