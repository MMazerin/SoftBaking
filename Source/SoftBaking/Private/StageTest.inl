
#if WITH_DEV_AUTOMATION_TESTS
#include "ImageUtils.h"
#include "Engine/Blueprint.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Engine/PointLight.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/LightComponent.h"
#include "TextureResource.h"
#include "ShaderCompiler.h"
#include "RenderingThread.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoftLab, "SoftBaking.StageLab",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

static bool SnapshotSB(UWorld* W, FString File, TArray<FColor>& Out)
{
    FAssetCompilingManager::Get().FinishAllCompilation();
    GShaderCompilingManager->FinishAllCompilation();
    auto* T = NewObject<UTextureRenderTarget2D>();
    T->InitCustomFormat(960,540,PF_FloatRGBA,true);
    T->UpdateResourceImmediate(true);
    auto* Cam = NewObject<USceneCaptureComponent2D>(GetTransientPackage(),NAME_None,RF_Transient);
    Cam->bCaptureEveryFrame=false;
    Cam->bCaptureOnMovement=false;
    Cam->CaptureSource=SCS_SceneColorHDR;
    Cam->TextureTarget=T;
    Cam->FOVAngle=58;
    Cam->RegisterComponentWithWorld(W);
    const FVector Eye(-1130,-350,490);
    Cam->SetWorldLocationAndRotation(Eye,(FVector(30,0,110)-Eye).Rotation());
    W->SendAllEndOfFrameUpdates();
    FlushRenderingCommands();
    FAssetCompilingManager::Get().FinishAllCompilation();
    GShaderCompilingManager->FinishAllCompilation();
    W->SendAllEndOfFrameUpdates();
    Cam->CaptureScene();
    FlushRenderingCommands();
    Cam->CaptureScene();
    TArray<FLinearColor> Frame;
    const bool Read=T->GameThread_GetRenderTargetResource()->ReadLinearColorPixels(Frame,FReadSurfaceDataFlags(RCM_MinMax));
    Cam->DestroyComponent();
    if(!Read || Frame.Num()!=960*540) return false;
    for(const FLinearColor& C:Frame){
        auto Map=[](float X){return X/(X+1.f);};
        Out.Add(FLinearColor(Map(C.R),Map(C.G),Map(C.B),1).ToFColor(true));
    }
    TArray64<uint8> PNG;
    FImageUtils::PNGCompressImageArray(960,540,Out,PNG);
    return FFileHelper::SaveArrayToFile(PNG,*(FPaths::ProjectSavedDir()/File));
}

bool FSoftLab::RunTest(const FString&)
{
    if (!FParse::Param(FCommandLine::Get(), TEXT("SoftBakingScratch")) ||
        FString(FApp::GetProjectName()) != TEXT("HostProject") || !FApp::IsUnattended()) return false;
    UWorld* W=FAutomationEditorCommonUtils::CreateNewMap();
    const FString Root=TEXT("/Game/Lab_")+FGuid::NewGuid().ToString().Left(10);
    auto* BP=FKismetEditorUtilities::CreateBlueprint(AStaticMeshActor::StaticClass(),
        CreatePackage(*(Root/TEXT("BP_Panel"))),TEXT("BP_Panel"),BPTYPE_Normal);
    if(!BP || !BP->GeneratedClass || !SoftBake::SaveAsset(BP)) return false;
    TMap<FString,FTransform> Locations;
    auto Prop=[&](FString Label,FString Shape,FVector P,FVector Scale, double Yaw=0.) {
        const FString Path=TEXT("/Engine/BasicShapes/")+Shape+TEXT(".")+Shape;
        auto* Mesh=LoadObject<UStaticMesh>(nullptr,*Path);
        auto* A=W->SpawnActor<AStaticMeshActor>(Label==TEXT("Blueprint")?BP->GeneratedClass.Get():AStaticMeshActor::StaticClass(),P,FRotator(0,Yaw,0));
        A->SetActorLabel(Label);
        A->GetStaticMeshComponent()->SetStaticMesh(Mesh);
        A->SetActorScale3D(Scale);
        if(Label==TEXT("Skip")) A->Tags.Add(TEXT("SoftBakeSkip"));
        if(Label==TEXT("Movable")) A->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
        Locations.Add(Label,A->GetActorTransform());
    };
    Prop(TEXT("Floor"),TEXT("Cube"),{0,0,-12},{8,12,.24});
    Prop(TEXT("Wall"),TEXT("Cube"),{370,0,180},{.2,12,3.6});
    Prop(TEXT("Podium"),TEXT("Cylinder"),{0,0,12},{3.6,3.6,.24});
    Prop(TEXT("Desk"),TEXT("Cube"),{0,0,78},{.85,2.4,1.08},15);
    Prop(TEXT("Top"),TEXT("Cube"),{0,0,138},{1.05,2.65,.12},15);
    Prop(TEXT("Sphere"),TEXT("Sphere"),{0,0,194},{1,1,1});
    Prop(TEXT("HiddenInside"),TEXT("Cube"),{0,0,78},{.15,.15,.15});
    Prop(TEXT("Blueprint"),TEXT("Cube"),{280,0,200},{.15,3.5,1.9});
    Prop(TEXT("Skip"),TEXT("Cylinder"),{-180,420,70},{.8,.8,1.4});
    Prop(TEXT("Movable"),TEXT("Sphere"),{-180,-420,50},{1,1,1});
    for(int32 I=0;I<6;++I){
        const double Y=(I<3?-1:1)*(240+120*(I%3));
        Prop(FString::Printf(TEXT("Tower%d"),I),TEXT("Cube"),{160,Y,160},{.7,.7,3.2},20);
    }
    Prop(TEXT("Control"),TEXT("Cube"),{-300,0,90},{.55,.55,.55},27);
    W->SpawnActor<ADirectionalLight>(FVector(0,0,600),FRotator(-47,30,0));
    for(int32 I:{-1,1}){
        auto* Light=W->SpawnActor<APointLight>(FVector(-130,280*I,270),FRotator::ZeroRotator);
        Light->GetLightComponent()->SetMobility(EComponentMobility::Movable);
        Light->GetLightComponent()->SetLightColor(I<0?FLinearColor(.07f,.4f,1):FLinearColor(1,.25f,.04f));
        Light->GetLightComponent()->SetIntensity(42000);
    }
    FAssetCompilingManager::Get().FinishAllCompilation();
    const FString Source=FPackageName::LongPackageNameToFilename(Root/TEXT("Stage"),TEXT(".umap"));
    if(!FEditorFileUtils::SaveMap(W,Source)) return false;
    const auto Hash=FMD5Hash::HashFile(*Source);
    TArray<FColor> Before;
    if(!FEditorFileUtils::LoadMap(Source,false,false)) return false;
    W=GEditor->GetEditorWorldContext().World();
    if(!SnapshotSB(W,TEXT("Reference.png"),Before)) return false;
    FString Previous;
    const bool Lumen = FParse::Param(FCommandLine::Get(),TEXT("SoftBakingLumen"));
    for(int32 Size:{256,512,1024}){
        if (Lumen && Size != 512) continue;
        if(!FEditorFileUtils::LoadMap(Source,false,false)) return false;
        FAssetCompilingManager::Get().FinishAllCompilation();
        const double Start=FPlatformTime::Seconds();
        FString Report=SoftBake::Run(false,Size,false,FParse::Param(FCommandLine::Get(),TEXT("SoftBakingUV")),Lumen);
        AddInfo(FString::Printf(TEXT("LAB %dpx %.2fs %s"),Size,FPlatformTime::Seconds()-Start,*Report));
        if(!Report.StartsWith(TEXT("Baked "))) return false;
        FString Head, BackupPath;
        if(!Report.Split(TEXT("Backup: "),&Head,&BackupPath)) return false;
        TestTrue(TEXT("Independent backups"),BackupPath!=Previous);
        Previous=BackupPath;
        TestTrue(TEXT("Backup"),Hash==FMD5Hash::HashFile(*(BackupPath/TEXT("Stage.umap"))));
        TestTrue(TEXT("Source unchanged"),Hash==FMD5Hash::HashFile(*Source));
        W=GEditor->GetEditorWorldContext().World();
        // Unload the output before inspection, so the comparison uses persisted assets.
        const FString Output = FPackageName::LongPackageNameToFilename(W->GetOutermost()->GetName(), TEXT(".umap"));
        if (!FEditorFileUtils::LoadMap(Source,false,false) || !FEditorFileUtils::LoadMap(Output,false,false)) return false;
        W=GEditor->GetEditorWorldContext().World();
        int32 Actors=0,Baked=0;
        for(TActorIterator<AStaticMeshActor> It(W);It;++It){
            ++Actors;
            const auto Label=It->GetActorLabel();
            TestTrue(Label,Locations.Contains(Label) && Locations[Label].Equals(It->GetActorTransform(),.001));
            const bool Unlit=It->GetStaticMeshComponent()->GetMaterial(0)->GetShadingModels().HasShadingModel(MSM_Unlit);
            if(Label==TEXT("Blueprint") || Label==TEXT("Skip") || Label==TEXT("Movable") || Label==TEXT("HiddenInside")) TestFalse(Label,Unlit);
            if(Unlit){++Baked;AddInfo(TEXT("LAB converted ")+Label);}
        }
        TestTrue(TEXT("Count"),Actors==Locations.Num());
        TestTrue(TEXT("All exterior surfaces"),Baked==13);
        TestTrue(TEXT("Guard"),Report.Contains(TEXT("Lights kept")) && SoftBake::LightingDependencies(W)>0);
        // A map reload can leave a streaming placeholder bound to an Unlit sample.
        // Wait for the generated mip chains only in this isolated test scene.
        FAssetCompilingManager::Get().FinishAllCompilation();
        GShaderCompilingManager->FinishAllCompilation();
        for(TActorIterator<AStaticMeshActor> It(W);It;++It)
        {
            auto* Component=It->GetStaticMeshComponent();
            auto* Material=Component->GetMaterial(0);
            if(!Material->GetShadingModels().HasShadingModel(MSM_Unlit)) continue;
            const FString TexName=Material->GetOutermost()->GetName()+TEXT("_HDR");
            auto* Texture=LoadObject<UTexture2D>(nullptr,*(TexName+TEXT(".")+FPackageName::GetShortName(TexName)));
            if(!TestNotNull(TexName,Texture)) return false;
            if(!TestTrue(TexName, Texture->Source.GetSizeX()==Size && Texture->Source.GetSizeY()==Size)) return false;
            AddInfo(FString::Printf(TEXT("LAB texture %s %dx%d"),*It->GetActorLabel(),Texture->GetSizeX(),Texture->GetSizeY()));
            Texture->UpdateResource();
            FAssetCompilingManager::Get().FinishAllCompilation();
            FlushRenderingCommands();
            Texture->SetForceMipLevelsToBeResident(60.f);
            Texture->WaitForStreaming();
            Component->MarkRenderStateDirty();
        }
        W->SendAllEndOfFrameUpdates();
        FlushRenderingCommands();
        TArray<FColor> After;
        if(!SnapshotSB(W,FString::Printf(TEXT("Hybrid%d.png"),Size),After)) return false;
        // Discard the first readback after reload while render proxies settle.
        TArray<FColor> First = MoveTemp(After);
        After.Reset();
        if(!SnapshotSB(W,FString::Printf(TEXT("Hybrid%d.png"),Size),After)) return false;
        int32 ColdDelta=0;
        for(int32 J=0; J<After.Num(); ++J) if(First[J]!=After[J]) ++ColdDelta;
        AddInfo(FString::Printf(TEXT("LAB cold delta %d"),ColdDelta));
        // Fixed QA probes on the podium, backdrop, desk and towers. Never used for baking.
        for(FIntPoint P : {FIntPoint(410,355),FIntPoint(378,98),FIntPoint(440,301),
                           FIntPoint(140,200),FIntPoint(222,200),FIntPoint(300,200),
                           FIntPoint(590,200),FIntPoint(659,200),FIntPoint(731,200)})
        {
            const FColor Pixel=After[P.Y*960+P.X];
            TestTrue(FString::Printf(TEXT("Surface visible / Visible surface %d,%d"),P.X,P.Y),
                Pixel.R+Pixel.G+Pixel.B>6);
        }
        double Error=0;
        int32 Changed=0,Active=0;
        for(int32 J=0;J<After.Num();++J){
            auto A=Before[J], B=After[J];
            if(!(A.R+A.G+A.B+B.R+B.G)) continue;
            ++Active;
            int32 D=FMath::Abs(A.R-B.R)+FMath::Abs(A.G-B.G)+FMath::Abs(A.B-B.B);
            Error+=D;
            if(D>45) ++Changed;
        }
        AddInfo(FString::Printf(TEXT("LAB %d px Actors %d Baked %d Active %d MAE %.3f changed %.2f%%"),Size,Actors,Baked,Active,Error/(3.*Active),100.*Changed/Active));
        // Negative control only: simulate the unsafe action in memory, never save it.
        int32 Off=0;
        for(TActorIterator<AActor> It(W); It; ++It)
        {
            if (!It->GetClass()->HasAnyClassFlags(CLASS_Native) || It->GetParentActor() ||
                It->ActorHasTag(TEXT("SoftBakeSkip"))) continue;
            if (auto* Light = Cast<ULightComponentBase>(It->GetRootComponent()))
            {
                Light->Modify();
                Light->SetVisibility(false);
                ++Off;
            }
        }
        TArray<FColor> Dark;
        if(!SnapshotSB(W,FString::Printf(TEXT("DiagnosticOff%d.png"),Size),Dark)) return false;
        int32 Count=0,Black=0;
        for(int32 J=0;J<Dark.Num();++J){
            auto A=Before[J], B=Dark[J];
            if(!(A.R+A.G+A.B)) continue;
            ++Count;
            if(B.R+B.G+B.B<6) ++Black;
        }
        AddInfo(FString::Printf(TEXT("LAB Lights off %d, black %d/%d (%.2f%%)"),Off,Black,Count,100.*Black/Count));
        TestTrue(TEXT("Diagnostic retains most visible surfaces"),Off==3 && Count>10000 && Black<Count/4);
        for(TActorIterator<AActor> It(W); It; ++It)
            if (auto* Light = Cast<ULightComponentBase>(It->GetRootComponent())) Light->SetVisibility(true);
        TArray<FColor> Restored;
        if(!SnapshotSB(W,FString::Printf(TEXT("Restored%d.png"),Size),Restored)) return false;
        double Drift=0;
        for(int32 J=0;J<After.Num();++J)
        {
            const FColor A=After[J], B=Restored[J];
            Drift+=FMath::Abs(A.R-B.R)+FMath::Abs(A.G-B.G)+FMath::Abs(A.B-B.B);
        }
        Drift /= 3.*Active;
        AddInfo(FString::Printf(TEXT("LAB restore drift %.4f"),Drift));
        TestTrue(TEXT("Rendu stable / Stable render"),Drift<1.);
        TestTrue(TEXT("Source unchanged after lights off"),Hash==FMD5Hash::HashFile(*Source));
    }
    return FEditorFileUtils::LoadMap(Source, false, false);
}
#endif
