<#
.SYNOPSIS
Vérifie une sauvegarde Soft Baking sans modifier les fichiers.
Checks a Soft Baking backup without modifying files.
.PARAMETER Folder
Dossier contenant verified.txt. / Directory containing verified.txt.
#>
[CmdletBinding()]
param([Parameter(Mandatory)][string]$Folder)
$ErrorActionPreference = 'Stop'
$root = Get-Item -LiteralPath $Folder
if (!$root.PSIsContainer -or $root.PSProvider.Name -ne 'FileSystem' -or $root.LinkType) {
    throw 'Dossier local attendu / Expected a local directory'
}
$manifest = Get-Item -LiteralPath (Join-Path $root.FullName 'verified.txt')
if ($manifest.LinkType -or $manifest.PSIsContainer -or $manifest.Length -gt 1MB) {
    throw 'Manifeste invalide / Invalid manifest'
}
$lines = @(Get-Content -LiteralPath $manifest.FullName -Encoding UTF8)
if ($lines.Count -lt 2 -or $lines[0] -notmatch '^Source /Game/(?:[^/]+/)*([^/]+)$') {
    throw 'Source absente / Missing source'
}
$stem = $Matches[1]
$seen = @{}
foreach ($line in $lines[1..($lines.Count-1)]) {
    if ($line -notmatch '^([0-9a-f]{32})  ([0-9]+)  ([^/\\:]+)$') {
        throw 'Entrée invalide / Invalid entry'
    }
    $hash, $length, $name = $Matches[1], [long]$Matches[2], $Matches[3]
    $allowed = '^' + [regex]::Escape($stem) + '(?:\.umap|_BuiltData\.uasset|(?:_BuiltData)?\.(?:uexp|ubulk|uptnl|upayload))$'
    if ($name -notmatch $allowed -or $seen.ContainsKey($name)) {
        throw "Nom invalide ou dupliqué / Invalid or duplicate name $name"
    }
    $item = Get-Item -LiteralPath (Join-Path $root.FullName $name)
    if ($item.LinkType -or $item.PSIsContainer -or $item.Length -ne $length -or
        (Get-FileHash -LiteralPath $item.FullName -Algorithm MD5).Hash -ne $hash) {
        throw "Fichier non conforme / File mismatch $name"
    }
    $seen[$name] = $length
}
if ($seen["$stem.umap"] -le 0) { throw 'Carte absente ou vide / Missing or empty map' }
"Fichiers vérifiés / Files verified $($seen.Count) | $stem"
