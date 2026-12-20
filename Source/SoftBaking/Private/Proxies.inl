// Opt-in proxies for static, tagged actors only. All graph edits target new assets.
template<class T> static T* Node(UMaterial* M, int32 X, int32 Y)
{
    return Cast<T>(UMaterialEditingLibrary::CreateMaterialExpression(M, T::StaticClass(), X, Y));
}

static void Input(UMaterialExpressionCustom* E, const TCHAR* Name, UMaterialExpression* Source, int32 Output = 0)
{
    auto& Pin = E->Inputs.AddDefaulted_GetRef();
    Pin.InputName = FName(Name);
    Pin.Input.Connect(Output, Source);
}

static bool BaseInput(UMaterial* M, UMaterialExpressionCustom* E)
{
    auto& Base = M->GetEditorOnlyData()->BaseColor;
    if (Base.Expression && !Base.UseConstant)
        Input(E, TEXT("Albedo"), Base.Expression, Base.OutputIndex);
    else if (Base.UseConstant)
    {
        auto* Color = Node<UMaterialExpressionConstant3Vector>(M, -800, 200);
        if (!Color) return false;
        Color->Constant = Base.Constant;
        Input(E, TEXT("Albedo"), Color);
    }
    else return false;
    return true;
}

static UMaterial* Proxy(UMaterialInterface* Source, bool Glass, const FString& Path)
{
    auto* Parent = Cast<UMaterial>(Source);
    if (!Glass && (!Parent || Parent->bUseMaterialAttributes)) return nullptr;
    auto* P = CreatePackage(*Path);
    const FName Name(*FPackageName::GetShortName(Path));
    UMaterial* M = Glass ? NewObject<UMaterial>(P, Name, RF_Public | RF_Standalone | RF_Transactional)
        : DuplicateObject<UMaterial>(Parent, P, Name);
    if (!M) return nullptr;
    M->SetFlags(RF_Public | RF_Standalone | RF_Transactional);
    M->SetShadingModel(MSM_Unlit);
    auto* E = Node<UMaterialExpressionCustom>(M, -350, 0);
    if (!E) return nullptr;
    E->Inputs.Reset();
    E->OutputType = CMOT_Float3;
    if (Glass)
    {
        M->BlendMode = BLEND_Translucent;
        M->TwoSided = Source->IsTwoSided();
        auto* R = Node<UMaterialExpressionReflectionVectorWS>(M, -800, 0);
        auto* F = Node<UMaterialExpressionFresnel>(M, -800, 320);
        auto* Alpha = Node<UMaterialExpressionCustom>(M, -350, 320);
        if (!R || !F || !Alpha) return nullptr;
        Input(E, TEXT("SkyDir"), R);
        E->Code = TEXT("return lerp(float3(0.047,0.062,0.052),float3(0.075,0.097,0.101),smoothstep(-0.15,0.55,SkyDir.z));");
        Alpha->Inputs.Reset();
        Alpha->OutputType = CMOT_Float1;
        Input(Alpha, TEXT("Edge"), F);
        Alpha->Code = TEXT("return saturate(0.63 + 0.30 * Edge);");
        M->GetEditorOnlyData()->Opacity.Connect(0, Alpha);
    }
    else
    {
        auto* N = Node<UMaterialExpressionPixelNormalWS>(M, -800, 0);
        if (!N || !BaseInput(M, E)) return nullptr;
        Input(E, TEXT("LeafNormal"), N);
        E->Code = TEXT("return Albedo.rgb * lerp(float3(.35,.44,.32),float3(2.12,2.38,1.71),saturate(.45+.55*LeafNormal.z));");
    }
    auto& Emission = M->GetEditorOnlyData()->EmissiveColor;
    Emission.UseConstant = false;
    Emission.Connect(0, E);
    M->PostEditChange();
    return SaveAsset(M) ? M : nullptr;
}

static void ApplyProxies(UWorld* W, const FString& Folder, FString& Audit)
{
    TMap<UMaterialInterface*,UMaterial*> Cache;
    for (TActorIterator<AStaticMeshActor> It(W); It; ++It)
    {
        const bool Glass = It->ActorHasTag(TEXT("SoftBakeGlass"));
        if (!Glass && !It->ActorHasTag(TEXT("SoftBakeFoliage"))) continue;
        if (It->GetClass() != AStaticMeshActor::StaticClass() || It->GetLevel() != W->PersistentLevel ||
            It->ActorHasTag(TEXT("SoftBakeSkip")) || It->IsHidden() || It->IsEditorOnly() ||
            It->GetParentActor() || It->IsHiddenEd()) continue;
        auto* C = It->GetStaticMeshComponent();
        if (!C || C->Mobility != EComponentMobility::Static || !C->IsVisible()) continue;
        for (int32 I = 0; I < C->GetNumMaterials(); ++I)
        {
            auto* Original = C->GetMaterial(I);
            if (!Original) continue;
            const auto Blend = Original->GetBlendMode();
            if (Glass ? Blend != BLEND_Translucent : (Blend != BLEND_Masked && Blend != BLEND_Opaque)) continue;
            if (!Cache.Contains(Original))
                Cache.Add(Original, Proxy(Original, Glass, Folder / FString::Printf(TEXT("Proxy_%03d"), Cache.Num())));
            auto* M = Cache.FindChecked(Original);
            if (M) { C->Modify(); C->SetMaterial(I, M); }
            Audit += FString::Printf(TEXT("Proxy %s [%d] | %s\n"), *It->GetName(), I,
                M ? *M->GetPathName() : TEXT("Non pris en charge / Unsupported"));
        }
    }
}
