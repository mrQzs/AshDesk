<#
.SYNOPSIS
  Build AshDesk single-file 2-in-1 portable/installer EXE and Enterprise GPO MSI.
.DESCRIPTION
  Runs `cmake --install` into a temporary stage directory (unless -StageDir is provided)
  and invokes ashdesk_pack.exe and ashdesk_mkmsi.exe to produce:
    - AshDesk-<version>-win64-setup.exe
    - AshDesk-<version>-win64.msi
#>
[CmdletBinding()]
param(
    [string]$BuildDir = '',
    [string]$StageDir = '',
    [string]$OutDir = '',
    [string]$Version = ''
)

$ErrorActionPreference = 'Stop'
if (-not $BuildDir) {
    $BuildDir = Join-Path (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)) 'build'
}

function Resolve-BuildTool([string]$Name) {
    $direct = Join-Path $BuildDir $Name
    if (Test-Path -LiteralPath $direct) { return (Resolve-Path -LiteralPath $direct).Path }
    $relWithDebInfo = Join-Path $BuildDir "RelWithDebInfo\$Name"
    if (Test-Path -LiteralPath $relWithDebInfo) { return (Resolve-Path -LiteralPath $relWithDebInfo).Path }
    $release = Join-Path $BuildDir "Release\$Name"
    if (Test-Path -LiteralPath $release) { return (Resolve-Path -LiteralPath $release).Path }
    throw "Required build tool not found in ${BuildDir}: $Name"
}

$BuildDir = (Resolve-Path -LiteralPath $BuildDir).Path
if (-not $OutDir) { $OutDir = Join-Path $BuildDir 'packages' }

if (-not $Version) {
    $verHeader = Join-Path $BuildDir 'version\ashdesk_version.h'
    if (Test-Path -LiteralPath $verHeader) {
        $text = Get-Content -LiteralPath $verHeader -Raw
        if ($text -match '#define\s+ASHDESK_VERSION_STRING\s+"([^"]+)"') {
            $Version = $Matches[1]
        }
    }
    if (-not $Version) { $Version = '0.1.0' }
}

$stubExe = Resolve-BuildTool 'ashdesk_bundle_stub.exe'
$packExe = Resolve-BuildTool 'ashdesk_pack.exe'
$caDll = Resolve-BuildTool 'ashdesk_msica.dll'
$mkmsiExe = Resolve-BuildTool 'ashdesk_mkmsi.exe'

$tempStage = ''
$effectiveStage = $StageDir
$oldPath = $env:PATH

try {
    $cacheFile = Join-Path $BuildDir 'CMakeCache.txt'
    if (Test-Path -LiteralPath $cacheFile) {
        $qtLine = Select-String -Path $cacheFile -Pattern '^CMAKE_PREFIX_PATH:[^=]*=(.+)$' | Select-Object -First 1
        if ($qtLine) {
            foreach ($p in ($qtLine.Matches[0].Groups[1].Value -split ';')) {
                $binCandidate = Join-Path $p 'bin'
                if (Test-Path -LiteralPath $binCandidate) {
                    $env:PATH = "$binCandidate;$env:PATH"
                }
            }
        }
    }

    if (-not $effectiveStage) {
        $tempStage = Join-Path ([IO.Path]::GetTempPath()) ("ashdesk-stage-" + [Guid]::NewGuid().ToString('N'))
        New-Item -ItemType Directory -Force $tempStage | Out-Null
        & cmake --install $BuildDir --prefix $tempStage
        if ($LASTEXITCODE -ne 0) { throw "cmake --install failed with exit code $LASTEXITCODE" }
        $effectiveStage = $tempStage
    } else {
        $effectiveStage = (Resolve-Path -LiteralPath $effectiveStage).Path
    }

    New-Item -ItemType Directory -Force $OutDir | Out-Null
    $OutDir = (Resolve-Path -LiteralPath $OutDir).Path

    $setupExe = Join-Path $OutDir "AshDesk-$Version-win64-setup.exe"
    $msiFile = Join-Path $OutDir "AshDesk-$Version-win64.msi"

    & $packExe --stub $stubExe --stage $effectiveStage --out $setupExe
    if ($LASTEXITCODE -ne 0) { throw "ashdesk_pack failed with exit code $LASTEXITCODE" }

    & $mkmsiExe --stage $effectiveStage --ca-dll $caDll --version $Version --out $msiFile
    if ($LASTEXITCODE -ne 0) { throw "ashdesk_mkmsi failed with exit code $LASTEXITCODE" }

    Write-Host "Generated:"
    Write-Host "  $setupExe"
    Write-Host "  $msiFile"
} finally {
    $env:PATH = $oldPath
    if ($tempStage -and (Test-Path -LiteralPath $tempStage)) {
        Remove-Item -LiteralPath $tempStage -Recurse -Force -ErrorAction SilentlyContinue
    }
}
