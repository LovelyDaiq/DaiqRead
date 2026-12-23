param(
    [string]$SourceExe = (Join-Path $PSScriptRoot 'single-file\Read.exe'),
    [string]$Destination = 'F:\desktop\cs',
    [switch]$WhatIf
)

$ErrorActionPreference = 'Stop'

if (-not (Test-Path -LiteralPath $SourceExe -PathType Leaf)) {
    throw "Build output not found: $SourceExe"
}

if (-not (Test-Path -LiteralPath $Destination -PathType Container)) {
    if (-not $WhatIf) {
        New-Item -ItemType Directory -Path $Destination -Force | Out-Null
    }
}

$versions = @()
if (Test-Path -LiteralPath $Destination -PathType Container) {
    foreach ($file in Get-ChildItem -LiteralPath $Destination -Filter 'DaiqRead-*.exe' -File) {
        if ($file.Name -match '^DaiqRead-(\d+)\.(\d+)(?:\.(\d+))?(beta)?\.exe$') {
            $versions += [pscustomobject]@{
                Major = [int]$Matches[1]
                Minor = [int]$Matches[2]
                Patch = if ($Matches[3]) { [int]$Matches[3] } else { 0 }
                HasPatch = [bool]$Matches[3]
                Beta = [bool]$Matches[4]
            }
        }
    }
}

$stableVersions = @($versions | Where-Object { -not $_.Beta } | Sort-Object Major, Minor)
if ($stableVersions.Count -eq 0) {
    if (@($versions | Where-Object { $_.Beta }).Count -gt 0) {
        $versionName = 'DaiqRead-1.0.exe'
    } else {
        $versionName = 'DaiqRead-0.1beta.exe'
    }
} else {
    $latest = $stableVersions[-1]
    if ($latest.HasPatch) {
        $versionName = 'DaiqRead-{0}.{1}.{2}.exe' -f $latest.Major, $latest.Minor, ($latest.Patch + 1)
    } else {
        $versionName = 'DaiqRead-{0}.{1}.1.exe' -f $latest.Major, ($latest.Minor + 1)
    }
}

$versionPath = Join-Path $Destination $versionName
if (Test-Path -LiteralPath $versionPath) {
    throw "Version file already exists and will not be overwritten: $versionPath"
}

Write-Output "Next version: $versionPath"
if (-not $WhatIf) {
    Copy-Item -LiteralPath $SourceExe -Destination $versionPath
}
