// CPU visibility against opaque render triangles, independent of collision and cameras.
// All UObject access is confined to the game thread before ParallelFor.
struct FShadowTriangle
{
    FVector P, E, F;
    FVector Center() const { return P + (E + F) / 3.; }
};

struct FShadowNode
{
    FBox Box = FBox(ForceInit);
    int32 Start = 0, Count = 0, Left = -1, Right = -1;
};

struct FDirectLight
{
    FVector Origin, Axis;
    FLinearColor Color;
    double Radius = 0, Inner = 1, Outer = -2, Falloff = 0;
    bool Shadows = true;
};

struct FSurfaceData
{
    TArray<FColor> Base, Emission, Metal;
    float Scale = 1;
};

struct FDirectScene
{
    TArray<FShadowTriangle> Triangles;
    TArray<FShadowNode> Nodes;
    TArray<FDirectLight> Lights;
    TMap<UMaterialInterface*, FSurfaceData> Materials;

    int32 Build(int32 First, int32 Count, int32 Depth)
    {
        const int32 Index = Nodes.AddDefaulted();
        FShadowNode Node;
        Node.Start = First;
        Node.Count = Count;
        for (int32 I = First; I < First + Count; ++I)
        {
            const auto& T = Triangles[I];
            Node.Box += T.P;
            Node.Box += T.P + T.E;
            Node.Box += T.P + T.F;
        }
        if (Count > 8 && Depth < 40)
        {
            const FVector Extent = Node.Box.GetExtent();
            const int32 Axis = Extent.X > Extent.Y ? (Extent.X > Extent.Z ? 0 : 2) : (Extent.Y > Extent.Z ? 1 : 2);
            const double Pivot = Node.Box.GetCenter()[Axis];
            int32 Split = First;
            for (int32 I = First; I < First + Count; ++I)
                if (Triangles[I].Center()[Axis] < Pivot) Triangles.Swap(I, Split++);
            if (Split == First || Split == First + Count) Split = First + Count / 2;
            Node.Left = Build(First, Split - First, Depth + 1);
            Node.Right = Build(Split, First + Count - Split, Depth + 1);
        }
        Nodes[Index] = Node;
        return Index;
    }

    bool Blocked(int32 Index, const FVector& Origin, const FVector& Ray, double Limit) const
    {
        const auto& Node = Nodes[Index];
        double NearT = 0, FarT = Limit;
        for (int32 I = 0; I < 3; ++I)
        {
            const double A = Node.Box.Min[I] - Origin[I], B = Node.Box.Max[I] - Origin[I];
            if (FMath::Abs(Ray[I]) < 1.e-12)
            {
                if (A > 0 || B < 0) return false;
                continue;
            }
            const double X = A / Ray[I], Y = B / Ray[I];
            NearT = FMath::Max(NearT, FMath::Min(X,Y));
            FarT = FMath::Min(FarT, FMath::Max(X,Y));
            if (NearT > FarT) return false;
        }
        if (Node.Left >= 0)
            return Blocked(Node.Left, Origin, Ray, Limit) || Blocked(Node.Right, Origin, Ray, Limit);
        for (int32 I = Node.Start; I < Node.Start + Node.Count; ++I)
        {
            const auto& T = Triangles[I];
            const FVector H = Ray ^ T.F;
            const double D = T.E | H;
            if (FMath::Abs(D) < 1.e-10) continue;
            const FVector Offset = Origin - T.P;
            const double U = (Offset | H) / D;
            if (U < 0 || U > 1) continue;
            const FVector Q = Offset ^ T.E;
            const double V = (Ray | Q) / D;
            if (V < 0 || U + V > 1) continue;
            const double Distance = (T.F | Q) / D;
            if (Distance > .001 && Distance < Limit) return true;
        }
        return false;
    }

    void Gather(UWorld* World)
    {
        for (TActorIterator<AActor> It(World); It; ++It)
        {
            if (It->IsHidden() || It->IsEditorOnly() || It->IsHiddenEd()) continue;
            TInlineComponentArray<ULightComponent*> Sources;
            It->GetComponents(Sources);
            for (auto* L : Sources)
            {
                if (!L->IsVisible() || !L->bAffectsWorld || L->Intensity <= 0) continue;
                FDirectLight Light;
                Light.Origin = L->GetComponentLocation();
                Light.Axis = L->GetForwardVector();
                Light.Color = L->GetColoredLightBrightness();
                Light.Shadows = L->CastShadows;
                if (auto* Point = Cast<UPointLightComponent>(L))
                {
                    Light.Radius = Point->AttenuationRadius;
                    if (Light.Radius <= 0) continue;
                    if (!Point->bUseInverseSquaredFalloff) Light.Falloff = FMath::Max(.001f, Point->LightFalloffExponent);
                    if (auto* Spot = Cast<USpotLightComponent>(Point))
                    {
                        Light.Inner = FMath::Cos(FMath::DegreesToRadians(Spot->InnerConeAngle));
                        Light.Outer = FMath::Cos(FMath::DegreesToRadians(Spot->OuterConeAngle));
                    }
                }
                else if (!L->IsA<UDirectionalLightComponent>()) continue;
                Lights.Add(Light);
            }
            TInlineComponentArray<UStaticMeshComponent*> Components;
            It->GetComponents(Components);
            for (auto* C : Components)
            {
                if (!C->IsVisible() || !C->CastShadow || C->Mobility != EComponentMobility::Static ||
                    C->GetClass() != UStaticMeshComponent::StaticClass()) continue;
                UStaticMesh* Asset = C->GetStaticMesh();
                if (!Asset || Asset->IsCompiling() || !Asset->GetRenderData() || !Asset->GetRenderData()->LODResources.Num()) continue;
                const auto& LOD = Asset->GetRenderData()->LODResources[0];
                const auto Indices = LOD.IndexBuffer.GetArrayView();
                for (const auto& Section : LOD.Sections)
                {
                    auto* M = C->GetMaterial(Section.MaterialIndex);
                    if (!M || M->GetBlendMode() != BLEND_Opaque || !Section.bCastShadow) continue;
                    for (uint32 I = 0; I < Section.NumTriangles; ++I)
                    {
                        FVector P[3];
                        for (int32 J = 0; J < 3; ++J)
                            P[J] = C->GetComponentTransform().TransformPosition(FVector(LOD.VertexBuffers.PositionVertexBuffer.VertexPosition(Indices[Section.FirstIndex + I*3 + J])));
                        Triangles.Add(FShadowTriangle{P[0], P[1]-P[0], P[2]-P[0]});
                    }
                }
            }
        }
        if (Triangles.Num()) Build(0, Triangles.Num(), 0);
        UE_LOG(LogTemp, Display, TEXT("Soft Baking UV Direct: %d lumières/lights, %d triangles d’ombre/shadow triangles"), Lights.Num(), Triangles.Num());
    }

    FLinearColor Irradiance(const FSample& S) const
    {
        FLinearColor Sum = FLinearColor::Black;
        for (const auto& L : Lights)
        {
            FVector Ray = -L.Axis;
            double Distance = 1.e15, Weight = 1;
            if (L.Radius > 0)
            {
                Ray = L.Origin - S.Point;
                Distance = Ray.Size();
                if (Distance >= L.Radius || Distance < .001) continue;
                Ray /= Distance;
                const double Ratio = FMath::Square(Distance / L.Radius);
                Weight = L.Falloff > 0 ? FMath::Pow(1.-Ratio, L.Falloff) :
                    FMath::Square(1.-Ratio*Ratio) / (1. + Distance*Distance);
                if (L.Outer > -2)
                    Weight *= FMath::Square(FMath::Clamp(((-Ray | L.Axis)-L.Outer) / FMath::Max(.0001,L.Inner-L.Outer),0.,1.));
            }
            Weight *= (Ray | S.Normal);
            if (Weight <= 0) continue;
            if (L.Shadows && Nodes.Num() && Blocked(0, S.Point + .05*S.Face, Ray, Distance)) continue;
            Sum += L.Color * float(Weight / PI);
        }
        return Sum;
    }

    bool Surface(UMaterialInterface* Material, int32 Size)
    {
        if (Materials.Contains(Material)) return true;
        FMaterialData Data;
        Data.Material = Material;
        for (auto Key : {MP_BaseColor, MP_EmissiveColor, MP_Metallic})
            Data.PropertySizes.Add(Key, FIntPoint(Size,Size));
        FMeshData Quad;
        Quad.TextureCoordinateBox = FBox2D(FVector2D(0,0), FVector2D(1,1));
        TArray<FBakeOutput> Out;
        auto& Module = FModuleManager::LoadModuleChecked<IMaterialBakingModule>("MaterialBaking");
        Module.BakeMaterials(TArray<FMaterialData*>{&Data}, TArray<FMeshData*>{&Quad}, Out);
        if (Out.Num() != 1) return false;
        FSurfaceData Result;
        auto Read = [&](EMaterialProperty Key, TArray<FColor>& Dest)
        {
            auto* Src = Out[0].PropertyData.Find(Key);
            if (!Src || (Src->Num()!=1 && Src->Num()!=Size*Size)) return false;
            Dest = MoveTemp(*Src);
            return true;
        };
        if (!Read(MP_BaseColor,Result.Base) || !Read(MP_EmissiveColor,Result.Emission) || !Read(MP_Metallic,Result.Metal)) return false;
        Result.Scale = Out[0].EmissiveScale;
        Materials.Add(Material, MoveTemp(Result));
        return true;
    }

    bool Shade(UStaticMeshComponent* Mesh, int32 Size, TArray<FSample>& Samples, TArray<FFloat16Color>& Pixels, FString& Reason)
    {
        Reason = TEXT("UV Direct exige des matériaux Default Lit exploitables en UV0. / UV Direct requires Default Lit materials with bakeable UV0 inputs");
        TArray<UMaterialInterface*> Slots;
        for (int32 I = 0; I < Mesh->GetNumMaterials(); ++I)
        {
            auto* M = Mesh->GetMaterial(I);
            if (!M || !M->GetShadingModels().HasOnlyShadingModel(MSM_DefaultLit) || !Surface(M,Size)) return false;
            Slots.Add(M);
        }
        TArray<const FSurfaceData*> Lookup;
        for (auto* M : Slots) Lookup.Add(&Materials.FindChecked(M));
        for (const auto& S : Samples)
            if (S.Score == 0 && (!Lookup.IsValidIndex(S.Slot) || S.UV.ContainsNaN())) return false;
        Pixels.SetNumZeroed(Samples.Num());
        ParallelFor(Size, [&](int32 Y)
        {
            for (int32 I = Y*Size; I < (Y+1)*Size; ++I)
            {
                auto& S = Samples[I];
                if (S.Score < 0) continue;
                const auto& Data = *Lookup[S.Slot];
                auto Wrap = [Size](double V) { return FMath::Clamp(int32((V-FMath::FloorToDouble(V))*Size),0,Size-1); };
                const int32 K = Wrap(S.UV.Y)*Size + Wrap(S.UV.X);
                auto Read = [K](const TArray<FColor>& A) { return A[A.Num()==1 ? 0 : K]; };
                const auto Base = FLinearColor::FromSRGBColor(Read(Data.Base));
                const auto Emission = FLinearColor::FromSRGBColor(Read(Data.Emission)) * Data.Scale;
                const float Diffuse = 1.f - float(Read(Data.Metal).R)/255.f;
                FLinearColor C = Base * Irradiance(S) * Diffuse + Emission;
                C.A = 1;
                Pixels[I] = FFloat16Color(C.GetClamped(0,65504));
                S.Score = 1;
            }
        });
        Reason = TEXT("Aucune surface éclairée en UV Direct. / UV Direct found no illuminated surface");
        for (const auto& P : Pixels)
            if (P.R.GetFloat()>0 || P.G.GetFloat()>0 || P.B.GetFloat()>0) return true;
        return false;
    }
};

#if WITH_DEV_AUTOMATION_TESTS
bool CheckDirectShadow()
{
    FDirectScene Scene;
    FSample Receiver;
    Receiver.Face = Receiver.Normal = FVector::UpVector;
    FDirectLight Lamp;
    Lamp.Axis = -Receiver.Normal;
    Lamp.Color = FLinearColor::White;
    Scene.Lights.Add(Lamp);
    for (int32 I = 0; I < 12; ++I)
    {
        const double X = I * 10.;
        Scene.Triangles.Add(FShadowTriangle{FVector(X-2,-2,10), FVector(4,0,0), FVector(2,4,0)});
    }
    Scene.Build(0, Scene.Triangles.Num(), 0);
    if (Scene.Irradiance(Receiver).R != 0) return false;
    Receiver.Point.X = 5;
    if (!FMath::IsNearlyEqual(Scene.Irradiance(Receiver).R, float(1./PI), .00001f)) return false;
    Receiver.Point.X = 0;
    auto& Point = Scene.Lights[0];
    Point.Radius = 100;
    Point.Origin = FVector(0,0,5);
    if (Scene.Irradiance(Receiver).R <= 0) return false;
    Point.Origin.Z = 20;
    if (Scene.Irradiance(Receiver).R != 0) return false;
    Point.Shadows = false;
    if (Scene.Irradiance(Receiver).R <= 0) return false;
    Point.Inner = .95;
    Point.Outer = .8;
    Point.Axis = FVector::ForwardVector;
    return Scene.Irradiance(Receiver).R == 0;
}
#endif
