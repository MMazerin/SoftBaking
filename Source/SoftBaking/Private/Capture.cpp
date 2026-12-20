#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"
#include "Engine/StaticMesh.h"
#include "StaticMeshResources.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "TextureResource.h"
#include "Misc/ScopeExit.h"
#include "UObject/StrongObjectPtr.h"

#include "EngineUtils.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Materials/MaterialInterface.h"
#include "IMaterialBakingModule.h"
#include "MaterialBakingStructures.h"
#include "Async/ParallelFor.h"

namespace SoftBake
{
struct FSample
{
    FVector Point = FVector::ZeroVector;
    FVector Normal = FVector::ZeroVector;
    FVector Face = FVector::ZeroVector;
    FVector2D UV = FVector2D::ZeroVector;
    int32 Slot = INDEX_NONE;
    double Score = -1;
    uint8 Pass = 0;
};

#include "Direct.inl"

TSharedPtr<FDirectScene> BuildDirect(UWorld* W)
{
    auto Result = MakeShared<FDirectScene>();
    Result->Gather(W);
    return Result;
}

// LOD0 render vertices contain generated lightmap UVs as well as authored channels.
static bool Rasterize(UStaticMeshComponent* Mesh, int32 Size, TArray<FSample>& Samples, bool Direct, int32 Channel)
{
    const UStaticMesh* Asset = Mesh->GetStaticMesh();
    const auto& LOD = Asset->GetRenderData()->LODResources[0];
    const auto& VB = LOD.VertexBuffers;
    const auto Indices = LOD.IndexBuffer.GetArrayView();
    const FTransform Transform = Mesh->GetComponentTransform();
    Samples.SetNum(Size * Size);
    int32 Used = 0;
    int32 Section = 0;
    const auto NormalMatrix = Transform.ToMatrixWithScale().Inverse().GetTransposed();
    for (int32 I = 0; I + 2 < Indices.Num(); I += 3)
    {
        FVector P[3], Normals[3];
        FVector2D UV[3];
        {
            while (Section < LOD.Sections.Num() && uint32(I) >= LOD.Sections[Section].FirstIndex + 3*LOD.Sections[Section].NumTriangles) ++Section;
            if (!LOD.Sections.IsValidIndex(Section)) return false;
        }
        FVector2D T[3];
        for (int32 J = 0; J < 3; ++J)
        {
            const uint32 V = Indices[I + J];
            if (Direct)
            {
                UV[J] = FVector2D(VB.StaticMeshVertexBuffer.GetVertexUV(V,0));
                Normals[J] = FVector(NormalMatrix.TransformVector(FVector(VB.StaticMeshVertexBuffer.VertexTangentZ(V)))).GetSafeNormal();
            }
            P[J] = Transform.TransformPosition(FVector(VB.PositionVertexBuffer.VertexPosition(V)));
            T[J] = FVector2D(VB.StaticMeshVertexBuffer.GetVertexUV(V, Channel)) * Size;
            if (T[J].ContainsNaN() || T[J].X < 0 || T[J].X > Size || T[J].Y < 0 || T[J].Y > Size)
                return false;
        }
        const FVector2D A = T[1] - T[0], B = T[2] - T[0];
        const double Det = A ^ B;
        if (FMath::Abs(Det) < 1.e-9) continue;
        const FVector N = ((P[1] - P[0]) ^ (P[2] - P[0])).GetSafeNormal();
        const FVector2D Lo = FVector2D(FMath::Min3(T[0].X, T[1].X, T[2].X), FMath::Min3(T[0].Y, T[1].Y, T[2].Y));
        const FVector2D Hi = FVector2D(FMath::Max3(T[0].X, T[1].X, T[2].X), FMath::Max3(T[0].Y, T[1].Y, T[2].Y));
        for (int32 Y = int32(Lo.Y); Y < Hi.Y; ++Y)
        for (int32 X = int32(Lo.X); X < Hi.X; ++X)
        {
            const FVector2D D = FVector2D(X + .5, Y + .5) - T[0];
            const double U = (D ^ B) / Det, V = (A ^ D) / Det;
            if (U < -1.e-7 || V < -1.e-7 || U + V > 1.0000001) continue;
            FSample& S = Samples[Y * Size + X];
            const FVector Q = P[0] + U * (P[1] - P[0]) + V * (P[2] - P[0]);
            if (S.Score >= 0 && !Q.Equals(S.Point, .01)) return false;
            if (S.Score < 0) ++Used;
            S.Point = Q;
            S.Normal = N;
            S.Slot = LOD.Sections[Section].MaterialIndex;
            if (Direct)
            {
                S.Normal = ((1.-U-V)*Normals[0]+U*Normals[1]+V*Normals[2]).GetSafeNormal();
                S.Face = (S.Normal | N) < 0 ? -N : N;
                S.UV = UV[0] + U*(UV[1]-UV[0]) + V*(UV[2]-UV[0]);
            }
            S.Score = 0;
        }
    }
    return Used > 0;
}

// A capture inside a closed solid can see the subject through the back faces.
// Check the signed solid angle at the subject's centre and eight AABB corners.
// Use local coordinates and orient each face with its authored normals.
static bool Inside(const FStaticMeshLODResources& LOD, const FVector& P)
{
    const auto& VB = LOD.VertexBuffers;
    const auto Indices = LOD.IndexBuffer.GetArrayView();
    double Angle = 0;
    for (int32 I = 0; I + 2 < Indices.Num(); I += 3)
    {
        const FVector A = FVector(VB.PositionVertexBuffer.VertexPosition(Indices[I])) - P;
        const FVector B = FVector(VB.PositionVertexBuffer.VertexPosition(Indices[I+1])) - P;
        const FVector C = FVector(VB.PositionVertexBuffer.VertexPosition(Indices[I+2])) - P;
        const FVector N = (B - A) ^ (C - A);
        if (N.IsNearlyZero()) continue;
        const double X = A.Size(), Y = B.Size(), Z = C.Size();
        if (FMath::Min3(X, Y, Z) < .001) return false;
        const FVector TangentZ = FVector(VB.StaticMeshVertexBuffer.VertexTangentZ(Indices[I]));
        const double Sign = (N | TangentZ) < 0 ? -1. : 1.;
        Angle += 2. * FMath::Atan2(Sign * (A | N), X*Y*Z + (A|B)*Z + (B|C)*X + (C|A)*Y);
    }
    return FMath::Abs(Angle - 4. * PI) < .01;
}

static bool Enclosed(UStaticMeshComponent* Mesh, const TArray<UStaticMeshComponent*>& Scene)
{
    const FBox Box = Mesh->Bounds.GetBox();
    for (auto* Other : Scene)
    {
        if (Other == Mesh || !Other->Bounds.GetBox().IsInside(Box)) continue;
        const auto& LOD = Other->GetStaticMesh()->GetRenderData()->LODResources[0];
        const FTransform& Transform = Other->GetComponentTransform();
        if (!Inside(LOD, Transform.InverseTransformPosition(Box.GetCenter()))) continue;
        bool All = true;
        for (int32 I = 0; I < 8 && All; ++I)
        {
            const FVector Corner(I & 1 ? Box.Max.X : Box.Min.X, I & 2 ? Box.Max.Y : Box.Min.Y,
                I & 4 ? Box.Max.Z : Box.Min.Z);
            All = Inside(LOD, Transform.InverseTransformPosition(Corner));
        }
        if (All) return true;
    }
    return false;
}

#if ENGINE_MINOR_VERSION >= 9
// Static visibility from the dominant sun. No depth map is used in game.
static FVector SunDirection(UWorld* W)
{
    FVector Direction = FVector::ZeroVector;
    float Best = 0;
    for (TActorIterator<AActor> It(W); It; ++It)
    {
        TInlineComponentArray<UDirectionalLightComponent*> Lights;
        It->GetComponents(Lights);
        for (auto* L : Lights)
            if (L->IsVisible() && L->CastShadows && L->Intensity > Best && L->GetForwardVector().Z < -.01)
            {
                Direction = L->GetForwardVector();
                Best = L->Intensity;
            }
    }
    return Direction;
}

static bool GroundVisibility(UStaticMeshComponent* Mesh, int32 Size,
    const TArray<FSample>& Samples, TArray<FFloat16Color>& Pixels, FString& Reason)
{
    Reason = TEXT("Soleil ou profondeur indisponible / Missing sun or depth");
    const FVector Ray = SunDirection(Mesh->GetWorld());
    if (Ray.IsNearlyZero()) return false;
    const int32 Width = Size * 2;
    const double R = FMath::Max(10., double(Mesh->Bounds.SphereRadius));
    const FVector Eye = Mesh->Bounds.Origin - Ray * (R * 32.);
    const FQuat Rotation = Ray.Rotation().Quaternion();
    const double Focal = .5 * Width * 30.;
    TStrongObjectPtr<UTextureRenderTarget2D> Target(NewObject<UTextureRenderTarget2D>());
    Target->InitCustomFormat(Width, Width, PF_A32B32G32R32F, true);
    Target->UpdateResourceImmediate(true);
    auto* Camera = NewObject<USceneCaptureComponent2D>(GetTransientPackage(), NAME_None, RF_Transient);
    Camera->bCaptureEveryFrame = false;
    Camera->bCaptureOnMovement = false;
    Camera->CaptureSource = SCS_SceneDepth;
    Camera->TextureTarget = Target.Get();
    Camera->FOVAngle = FMath::RadiansToDegrees(2. * FMath::Atan(1. / 30.));
    Camera->SetWorldLocationAndRotation(Eye, Rotation);
    Camera->RegisterComponentWithWorld(Mesh->GetWorld());
    ON_SCOPE_EXIT { Camera->DestroyComponent(); };
    Camera->CaptureScene();
    TArray<FLinearColor> Frame;
    if (!Target->GameThread_GetRenderTargetResource()->ReadLinearColorPixels(Frame,
        FReadSurfaceDataFlags(RCM_MinMax)) || Frame.Num() != Width * Width) return false;
    Pixels.SetNumZeroed(Samples.Num());
    int32 Blocked = 0, Seen = 0;
    for (int32 I = 0; I < Samples.Num(); ++I)
    {
        const auto& S = Samples[I];
        if (S.Score < 0) continue;
        const FVector P = Rotation.UnrotateVector(S.Point - Eye);
        const int32 X = FMath::FloorToInt(Width * .5 + Focal * P.Y / P.X);
        const int32 Y = FMath::FloorToInt(Width * .5 - Focal * P.Z / P.X);
        if (X < 1 || Y < 1 || X >= Width - 1 || Y >= Width - 1) return false;
        const double Bias = 2.5 * P.X / (Focal * FMath::Max(.15, FMath::Abs(S.Normal | Ray)));
        int32 Occlusion = 0;
        for (int32 V = -1; V <= 1; ++V)
        for (int32 U = -1; U <= 1; ++U)
        {
            const float D = Frame[(Y + V) * Width + X + U].R;
            if (D > 0 && D < P.X - Bias) ++Occlusion;
        }
        if (Occlusion >= 5) ++Blocked;
        ++Seen;
        const float Shade = 1.f - .82f * Occlusion / 9.f;
        Pixels[I] = FFloat16Color(FLinearColor(Shade, Shade, Shade, 1));
    }
    UE_LOG(LogTemp, Display, TEXT("Ombres au sol / Ground shadows %d/%d"), Blocked, Seen);
    return Seen > 0 && Blocked < Seen;
}
#endif

bool Capture(UStaticMeshComponent* Mesh, const TArray<UStaticMeshComponent*>& Scene,
    int32 Size, TArray<FFloat16Color>& Pixels, FString& Reason, FDirectScene* Direct, bool Lumen,
    bool Recover, int32& Channel, int32& Estimated)
{
    TArray<FSample> Samples;
    Reason = TEXT("dans un autre solide / inside another solid");
    if (Enclosed(Mesh, Scene)) return false;
    Reason = TEXT("UV invalides ou superposés / invalid or overlapping UVs");
    Estimated = 0;
    if (!Rasterize(Mesh, Size, Samples, Direct != nullptr, Channel))
    {
        if (!Recover) return false;
        const auto& VB = Mesh->GetStaticMesh()->GetRenderData()->LODResources[0].VertexBuffers;
        const int32 Count = VB.StaticMeshVertexBuffer.GetNumTexCoords();
        int32 Alternative = INDEX_NONE;
        for (int32 UV = 0; UV < Count; ++UV)
        {
            if (UV == Channel) continue;
            Samples.Reset();
            if (Rasterize(Mesh, Size, Samples, false, UV)) { Alternative = UV; break; }
        }
        if (Alternative == INDEX_NONE) return false;
        Channel = Alternative;
    }

    int32 Valid = 0;
    for (const auto& S : Samples) if (S.Score == 0) ++Valid;
#if ENGINE_MINOR_VERSION >= 9
    if (Recover && Mesh->GetOwner()->ActorHasTag(TEXT("SoftBakeGround")))
    {
        if (!GroundVisibility(Mesh, Size, Samples, Pixels, Reason)) return false;
        for (auto& S : Samples) if (S.Score == 0) S.Score = 1;
    }
    else
#endif
    if (Direct)
    {
        if (!Direct->Shade(Mesh, Size, Samples, Pixels, Reason)) return false;
    }
    else
    {
        Reason = TEXT("profondeur ou lecture du rendu / depth range or render readback");
        const int32 Width = Size * 2;
        TStrongObjectPtr<UTextureRenderTarget2D> Target(NewObject<UTextureRenderTarget2D>());
    #if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION < 4
        // Older render targets reject RGBA32f. Depth in alpha is in centimetres.
        if (Mesh->Bounds.SphereRadius > 20000.) return false;
        Target->InitCustomFormat(Width, Width, PF_FloatRGBA, true);
    #else
        Target->InitCustomFormat(Width, Width, PF_A32B32G32R32F, true);
    #endif
        Target->UpdateResourceImmediate(true);
        USceneCaptureComponent2D* Camera = NewObject<USceneCaptureComponent2D>(
            GetTransientPackage(), NAME_None, RF_Transient);
        Camera->bCaptureEveryFrame = false;
        Camera->bCaptureOnMovement = false;
        Camera->ShowFlags.SetDynamicShadows(true);
        if (Lumen)
        {
            Camera->bAlwaysPersistRenderingState = true;
            Camera->PostProcessBlendWeight = 1.f;
            auto& PP = Camera->PostProcessSettings;
            PP.bOverride_DynamicGlobalIlluminationMethod = true;
            PP.DynamicGlobalIlluminationMethod = EDynamicGlobalIlluminationMethod::Lumen;
            PP.bOverride_ReflectionMethod = true;
            PP.ReflectionMethod = EReflectionMethod::None;
        }
        Camera->CaptureSource = SCS_SceneColorSceneDepth;
        Camera->TextureTarget = Target.Get();
        Camera->FOVAngle = 60;
        Camera->RegisterComponentWithWorld(Mesh->GetWorld());
        ON_SCOPE_EXIT { Camera->DestroyComponent(); };
        Pixels.SetNumZeroed(Size * Size);
        const double Radius = FMath::Max(10., double(Mesh->Bounds.SphereRadius));
        const double Focal = .5 * Width / FMath::Tan(PI / 6.);
        int32 Unresolved = 0;
        for (const FSample& S : Samples) if (S.Score == 0) ++Unresolved;
        // Preserve the best axial sample. Try four diagonal pairs in the complete
        // scene before isolation, so nearby geometry still casts shadows.
        const FVector Axes[] = {FVector::ForwardVector, FVector::RightVector, FVector::UpVector};
        const FVector Oblique[] = {
            FVector(1,1,1).GetSafeNormal(), FVector(-1,1,1).GetSafeNormal(),
            FVector(1,-1,1).GetSafeNormal(), FVector(-1,-1,1).GetSafeNormal()
        };
        for (uint8 Pass = 0; Pass < 3; ++Pass)
        {
            if (!Unresolved) break;
            if (Pass == 1 && Unresolved * 1000 < Valid) continue;
            if (Pass == 2)
            {
                if (Unresolved == Valid)
                {
                    Reason = TEXT("aucune surface visible / no visible surface in scene");
                    return false;
                }
                Camera->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
                Camera->ShowOnlyComponent(Mesh);
            }
            const TArrayView<const FVector> Directions = Pass == 1
                ? TArrayView<const FVector>(Oblique) : TArrayView<const FVector>(Axes);
            for (const FVector& Axis : Directions)
            for (const int32 Sign : {-1, 1})
            {
                const FVector Forward = Axis * Sign;
                const FVector Eye = Mesh->Bounds.Origin - Forward * (Radius * 2.25);
                const FQuat Rotation = Forward.Rotation().Quaternion();
                Camera->SetWorldLocationAndRotation(Eye, Rotation);
                if (Lumen)
                {
                    Camera->bCameraCutThisFrame = true;
                    // Rebuild temporal history for each direction without moving level cameras.
                    for (int32 Warm = 0; Warm < 5; ++Warm) Camera->CaptureScene();
                }
                Camera->CaptureScene();
                TArray<FLinearColor> Frame;
                if (!Target->GameThread_GetRenderTargetResource()->ReadLinearColorPixels(
                        Frame, FReadSurfaceDataFlags(RCM_MinMax)) || Frame.Num() != Width * Width) return false;
                for (int32 I = 0; I < Samples.Num(); ++I)
                {
                    FSample& S = Samples[I];
                    if (S.Score < 0 || (S.Score > 0 && S.Pass != Pass)) continue;
                    const FVector Local = Rotation.UnrotateVector(S.Point - Eye);
                    const double Face = FMath::Abs(S.Normal | (S.Point - Eye).GetSafeNormal());
                    if (Face <= FMath::Max(.15, S.Score) || Local.X <= 0) continue;
                    const int32 X = FMath::FloorToInt(Width * .5 + Focal * Local.Y / Local.X);
                    const int32 Y = FMath::FloorToInt(Width * .5 - Focal * Local.Z / Local.X);
                    if (X < 0 || X >= Width || Y < 0 || Y >= Width) continue;
                    const FLinearColor C = Frame[Y * Width + X];
                    // Alpha stores linear view-space depth. Reject foreground occluders.
                    if (!FMath::IsFinite(C.A) || FMath::Abs(C.A - Local.X) > Local.X / (Focal * Face)) continue;
                    if (!FMath::IsFinite(C.R + C.G + C.B)) continue;
                    if (S.Score == 0) --Unresolved;
                    S.Score = Face;
                    S.Pass = Pass;
                    Pixels[I] = FFloat16Color(FLinearColor(C.R, C.G, C.B, 1));
                }
            }
        }
    }
    int32 Covered = 0, Missing = 0;
    TArray<int32> Edge;
    for (int32 I = 0; I < Samples.Num(); ++I)
    {
        if (Samples[I].Score > 0) { ++Covered; Edge.Add(I); }
        else if (Samples[I].Score == 0) ++Missing;
    }
    Reason = FString::Printf(TEXT("couverture en profondeur / depth coverage %d/%d"), Covered, Valid);
    if (!Covered || Missing * 100 > Valid * (Recover ? 25 : 5)) return false;

    // Opt-in approximation. Only measured samples from the same material slot
    // can contribute. Never let a reconstructed sample seed another estimate.
    if (Recover && Missing)
    {
        struct FMean
        {
            FLinearColor Sum = FLinearColor::Black;
            int32 Count = 0;
            void Add(const FLinearColor& Color) { Sum += Color; ++Count; }
        };
        TMap<int32, FMean> Slots;
        TMap<FIntVector, TMap<int32, FMean>> Grid;
        const double Scale = 32. / FMath::Max(1., double(Mesh->Bounds.SphereRadius));
        auto Cell = [&](const FVector& Point)
        {
            const FVector P = (Point - Mesh->Bounds.Origin) * Scale;
            return FIntVector(FMath::FloorToInt(P.X), FMath::FloorToInt(P.Y), FMath::FloorToInt(P.Z));
        };
        for (int32 I : Edge)
        {
            const FSample& S = Samples[I];
            const FLinearColor Color(Pixels[I]);
            Slots.FindOrAdd(S.Slot).Add(Color);
            Grid.FindOrAdd(Cell(S.Point)).FindOrAdd(S.Slot).Add(Color);
        }
        for (int32 I = 0; I < Samples.Num(); ++I)
        {
            FSample& S = Samples[I];
            if (S.Score != 0) continue;
            const FMean* Mean = nullptr;
            if (const auto* Bin = Grid.Find(Cell(S.Point))) Mean = Bin->Find(S.Slot);
            if (!Mean) Mean = Slots.Find(S.Slot);
            if (!Mean || !Mean->Count) return false;
            FLinearColor Color = Mean->Sum / float(Mean->Count);
            Color.A = 1;
            Pixels[I] = FFloat16Color(Color);
            S.Score = 1;
            Edge.Add(I);
            ++Estimated;
        }
        Missing = 0;
    }

    // Dilate valid pixels into the UV padding. Reject larger unobserved holes.
    for (int32 Pass = 0; Pass < 8; ++Pass)
    {
        TArray<int32> Next;
        for (int32 I : Edge)
        for (int32 J : {I - 1, I + 1, I - Size, I + Size})
        {
            if (!Samples.IsValidIndex(J) || FMath::Abs(J % Size - I % Size) > 1 || Samples[J].Score > 0) continue;
            if (Samples[J].Score == 0) --Missing;
            Samples[J].Score = 1;
            Pixels[J] = Pixels[I];
            Next.Add(J);
        }
        Edge = MoveTemp(Next);
    }
    if (Missing) return false;
    int32 Extra = 0, Isolated = 0;
    for (const FSample& S : Samples)
    {
        if (S.Pass == 1) ++Extra;
        if (S.Pass == 2) ++Isolated;
    }
    UE_LOG(LogTemp, Display, TEXT("Soft Baking %s: %d scène/scene, %d isolés/isolated, %d dilatés/dilated UV texels (%d obliques/oblique)"),
        *Mesh->GetOwner()->GetActorLabel(), Covered - Isolated, Isolated, Valid - Covered, Extra);
    return true;
}
}
