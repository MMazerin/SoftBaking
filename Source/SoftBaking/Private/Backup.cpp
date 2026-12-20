#include "CoreMinimal.h"
#include "Misc/Paths.h"
#include "Misc/SecureHash.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"

namespace SoftBake
{
// Preserve exact package bytes outside Content. No asset registration or renaming.
bool Backup(const FString& Map, const FString& Destination, const FString& Package)
{
    IFileManager& Files = IFileManager::Get();
    if (Files.DirectoryExists(*Destination) || Files.FileSize(*Map) <= 0 ||
        !Files.MakeDirectory(*Destination, true)) return false;
    FString Manifest = TEXT("Source ") + Package + TEXT("\n");
    const FString Stem = FPaths::GetBaseFilename(Map, false);
    TMap<FString, FMD5Hash> Originals;
    for (const TCHAR* Suffix : {TEXT(".umap"), TEXT(".uexp"), TEXT(".ubulk"), TEXT(".uptnl"),
        TEXT(".upayload"), TEXT("_BuiltData.uasset"), TEXT("_BuiltData.uexp"),
        TEXT("_BuiltData.ubulk"), TEXT("_BuiltData.uptnl"), TEXT("_BuiltData.upayload")})
    {
        const FString Source = Stem + Suffix;
        if (!Files.FileExists(*Source))
        {
            if (Source == Map) return false;
            continue;
        }
        const FString Name = FPaths::GetCleanFilename(Source);
        const FString Copy = Destination / Name;
        const FMD5Hash Before = FMD5Hash::HashFile(*Source);
        if (!Before.IsValid() || Files.Copy(*Copy, *Source, false) != COPY_OK ||
            Files.FileSize(*Copy) != Files.FileSize(*Source) ||
            !(Before == FMD5Hash::HashFile(*Copy))) return false;
        Originals.Add(Source, Before);
        Manifest += FString::Printf(TEXT("%s  %lld  %s\n"), *LexToString(Before), Files.FileSize(*Copy), *Name);
    }
    // Do not accept a mixed snapshot if a package changed during the copy.
    for (const auto& Entry : Originals)
        if (!(Entry.Value == FMD5Hash::HashFile(*Entry.Key))) return false;
    return Originals.Contains(Map) && Files.FileExists(*(Destination / FPaths::GetCleanFilename(Map))) &&
        FFileHelper::SaveStringToFile(Manifest, *(Destination / TEXT("verified.txt")),
            FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}
}
