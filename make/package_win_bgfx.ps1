<#
.SYNOPSIS
    Packages a built Windows x64 Release_BGFX Visual Pinball X build into a portable .zip,
    a Windows Inno Setup installer (.exe), and SHA256SUMS.txt.

.DESCRIPTION
    Stages VPinballX_BGFX64.exe, its runtime DLLs, plugins/, assets/, scripts/, docs/, and LICENSE
    from a built output directory (default: .build\bin\vpx\Release_BGFX-x64), then produces:
      - VPinballX-BGFX-<version>-win-x64-portable.zip
      - VPinballX-BGFX-<version>-win-x64-Setup.exe
      - SHA256SUMS.txt

.EXAMPLE
    .\make\package_win_bgfx.ps1 -Version 10.9.0-nh.1

.EXAMPLE
    .\make\package_win_bgfx.ps1 -Version v10.9.0-nh.1 -OutputDir dist
#>

[CmdletBinding()]
param(
    [string]$Version,

    [string]$BuildDir,

    [string]$OutputDir,

    [switch]$SkipZip,

    [switch]$SkipInstaller,

    [string]$IsccPath
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path

if ([string]::IsNullOrWhiteSpace($BuildDir)) {
    $BuildDir = Join-Path $RepoRoot '.build\bin\vpx\Release_BGFX-x64'
}
elseif (-not [System.IO.Path]::IsPathRooted($BuildDir)) {
    $BuildDir = Join-Path $RepoRoot $BuildDir
}

if ([string]::IsNullOrWhiteSpace($OutputDir)) {
    $OutputDir = Join-Path $RepoRoot '.build\dist'
}
elseif (-not [System.IO.Path]::IsPathRooted($OutputDir)) {
    $OutputDir = Join-Path $RepoRoot $OutputDir
}

function Get-DefaultVersion {
    $vpVersionHeader = Join-Path $RepoRoot 'src\core\vpversion.h'
    $major = '10'
    $minor = '9'
    $rev = '0'
    if (Test-Path -LiteralPath $vpVersionHeader) {
        $content = Get-Content -LiteralPath $vpVersionHeader -Raw
        if ($content -match 'VP_VERSION_MAJOR\s+(\d+)') { $major = $Matches[1] }
        if ($content -match 'VP_VERSION_MINOR\s+(\d+)') { $minor = $Matches[1] }
        if ($content -match 'VP_VERSION_REV\s+(\d+)')   { $rev = $Matches[1] }
    }
    $sha = 'local'
    if (Get-Command git -ErrorAction SilentlyContinue) {
        $gitSha = (& git -C $RepoRoot rev-parse --short HEAD 2>$null)
        if ($LASTEXITCODE -eq 0 -and -not [string]::IsNullOrWhiteSpace($gitSha)) {
            $sha = $gitSha.Trim()
        }
    }
    return "$major.$minor.$rev-$sha"
}

function ConvertTo-NumericVersion {
    param([Parameter(Mandatory)][string]$DisplayVersion)

    $parts = @(0, 0, 0, 0)
    $numberMatches = [regex]::Matches($DisplayVersion, '\d+')
    for ($i = 0; $i -lt [Math]::Min(4, $numberMatches.Count); $i++) {
        $val = [int]$numberMatches[$i].Value
        if ($val -lt 0) { $val = 0 }
        if ($val -gt 65535) { $val = 65535 }
        $parts[$i] = $val
    }
    return ($parts -join '.')
}

function Find-Iscc {
    param([string]$ExplicitPath)

    if (-not [string]::IsNullOrWhiteSpace($ExplicitPath)) {
        if (Test-Path -LiteralPath $ExplicitPath) {
            return (Resolve-Path -LiteralPath $ExplicitPath).Path
        }
        throw "Specified ISCC.exe was not found: $ExplicitPath"
    }

    $cmd = Get-Command ISCC.exe -ErrorAction SilentlyContinue
    if ($cmd) {
        return $cmd.Source
    }

    $candidates = @(
        (Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 6\ISCC.exe'),
        (Join-Path $env:ProgramFiles 'Inno Setup 6\ISCC.exe'),
        (Join-Path $env:LOCALAPPDATA 'Programs\Inno Setup 6\ISCC.exe')
    )
    foreach ($candidate in $candidates) {
        if (-not [string]::IsNullOrWhiteSpace($candidate) -and (Test-Path -LiteralPath $candidate)) {
            return $candidate
        }
    }

    throw 'Inno Setup compiler (ISCC.exe) was not found on PATH or in standard install locations. Install Inno Setup 6 or pass -IsccPath / -SkipInstaller.'
}

function Copy-DirectoryFiltered {
    param(
        [Parameter(Mandatory)][string]$Source,
        [Parameter(Mandatory)][string]$Destination
    )

    $excludedExtensions = @('.pdb', '.exp', '.lib', '.ilk', '.iobj', '.ipdb', '.log')
    $excludedNames = @('VPinballX.ini')

    New-Item -ItemType Directory -Path $Destination -Force | Out-Null
    $sourceFull = (Resolve-Path -LiteralPath $Source).Path.TrimEnd('\', '/')

    Get-ChildItem -LiteralPath $sourceFull -Recurse -File | ForEach-Object {
        if ($excludedExtensions -contains $_.Extension.ToLowerInvariant()) {
            return
        }
        if ($excludedNames -contains $_.Name) {
            return
        }
        $rel = $_.FullName.Substring($sourceFull.Length).TrimStart('\', '/')
        $destFile = Join-Path $Destination $rel
        $destParent = Split-Path -Path $destFile -Parent
        if (-not (Test-Path -LiteralPath $destParent)) {
            New-Item -ItemType Directory -Path $destParent -Force | Out-Null
        }
        Copy-Item -LiteralPath $_.FullName -Destination $destFile -Force
    }
}

if ([string]::IsNullOrWhiteSpace($Version)) {
    $Version = Get-DefaultVersion
}
$Version = $Version.Trim()
if ($Version.StartsWith('v') -or $Version.StartsWith('V')) {
    $Version = $Version.Substring(1)
}
if ($Version -notmatch '^[0-9A-Za-z][0-9A-Za-z._-]*$') {
    throw "Invalid version string '$Version'. Use only letters, digits, '.', '-', and '_'."
}

$NumericVersion = ConvertTo-NumericVersion -DisplayVersion $Version
Write-Host "Packaging Visual Pinball X (BGFX x64) version $Version (numeric: $NumericVersion)" -ForegroundColor Cyan

# ---------------------------------------------------------------------------
# 1. Validate build output
# ---------------------------------------------------------------------------
if (-not (Test-Path -LiteralPath $BuildDir)) {
    throw "Build directory not found: $BuildDir. Run .\make\build_win_bgfx.ps1 first."
}
$BuildDir = (Resolve-Path -LiteralPath $BuildDir).Path

$ExePath = Join-Path $BuildDir 'VPinballX_BGFX64.exe'
if (-not (Test-Path -LiteralPath $ExePath)) {
    throw "VPinballX_BGFX64.exe was not found in $BuildDir"
}

foreach ($requiredSubdir in @('assets', 'plugins', 'scripts')) {
    $subPath = Join-Path $BuildDir $requiredSubdir
    if (-not (Test-Path -LiteralPath $subPath)) {
        throw "Required runtime directory '$requiredSubdir' was not found in $BuildDir"
    }
}

# ---------------------------------------------------------------------------
# 2. Stage clean release layout
# ---------------------------------------------------------------------------
$StageRoot = Join-Path $RepoRoot '.build\stage'
$StageDir = Join-Path $StageRoot "VPinballX-BGFX-$Version-win-x64"
if (Test-Path -LiteralPath $StageDir) {
    Remove-Item -LiteralPath $StageDir -Recurse -Force
}
New-Item -ItemType Directory -Path $StageDir -Force | Out-Null

Write-Host "Staging files into $StageDir ..." -ForegroundColor Cyan
Copy-Item -LiteralPath $ExePath -Destination $StageDir -Force

$DllFiles = @(Get-ChildItem -LiteralPath $BuildDir -Filter '*.dll' -File)
if ($DllFiles.Count -eq 0) {
    throw "No runtime DLLs were found in $BuildDir"
}
foreach ($dll in $DllFiles) {
    Copy-Item -LiteralPath $dll.FullName -Destination $StageDir -Force
}

foreach ($dirName in @('assets', 'plugins', 'scripts')) {
    Copy-DirectoryFiltered -Source (Join-Path $BuildDir $dirName) -Destination (Join-Path $StageDir $dirName)
}

$DocsSource = if (Test-Path -LiteralPath (Join-Path $BuildDir 'docs')) {
    Join-Path $BuildDir 'docs'
} else {
    Join-Path $RepoRoot 'docs'
}
if (Test-Path -LiteralPath $DocsSource) {
    Copy-DirectoryFiltered -Source $DocsSource -Destination (Join-Path $StageDir 'docs')
}

$LicensePath = Join-Path $RepoRoot 'LICENSE'
if (Test-Path -LiteralPath $LicensePath) {
    Copy-Item -LiteralPath $LicensePath -Destination (Join-Path $StageDir 'LICENSE') -Force
}

# ---------------------------------------------------------------------------
# 3. Produce release artifacts
# ---------------------------------------------------------------------------
New-Item -ItemType Directory -Path $OutputDir -Force | Out-Null
$OutputDir = (Resolve-Path -LiteralPath $OutputDir).Path

$ProducedFiles = New-Object System.Collections.Generic.List[string]

if (-not $SkipZip) {
    $ZipName = "VPinballX-BGFX-$Version-win-x64-portable.zip"
    $ZipPath = Join-Path $OutputDir $ZipName
    if (Test-Path -LiteralPath $ZipPath) {
        Remove-Item -LiteralPath $ZipPath -Force
    }

    Write-Host "Creating portable archive: $ZipName ..." -ForegroundColor Cyan
    $SevenZip = Get-Command 7z.exe -ErrorAction SilentlyContinue
    if ($SevenZip) {
        Push-Location $StageDir
        try {
            & $SevenZip.Source a -tzip -mx=9 -r $ZipPath '.' | Out-Null
            if ($LASTEXITCODE -ne 0) {
                throw "7z.exe failed with exit code $LASTEXITCODE"
            }
        }
        finally {
            Pop-Location
        }
    }
    else {
        Compress-Archive -Path (Join-Path $StageDir '*') -DestinationPath $ZipPath -CompressionLevel Optimal
    }

    $ProducedFiles.Add($ZipPath)
}

if (-not $SkipInstaller) {
    $Iscc = Find-Iscc -ExplicitPath $IsccPath
    $IssPath = Join-Path $PSScriptRoot 'installer\VPinballX_BGFX64.iss'
    if (-not (Test-Path -LiteralPath $IssPath)) {
        throw "Inno Setup script not found: $IssPath"
    }

    $SetupBaseName = "VPinballX-BGFX-$Version-win-x64-Setup"
    $SetupPath = Join-Path $OutputDir "$SetupBaseName.exe"
    if (Test-Path -LiteralPath $SetupPath) {
        Remove-Item -LiteralPath $SetupPath -Force
    }

    Write-Host "Building Windows installer with $Iscc ..." -ForegroundColor Cyan
    $IsccArgs = @(
        "/DAppVersion=$Version",
        "/DAppNumericVersion=$NumericVersion",
        "/DSourceDir=$StageDir",
        "/DOutputDir=$OutputDir",
        "/DOutputBaseFilename=$SetupBaseName",
        "/DRepoRoot=$RepoRoot",
        $IssPath
    )
    & $Iscc @IsccArgs
    if ($LASTEXITCODE -ne 0) {
        throw "ISCC.exe failed with exit code $LASTEXITCODE"
    }

    $ProducedFiles.Add($SetupPath)
}

# ---------------------------------------------------------------------------
# 4. Generate SHA256SUMS.txt
# ---------------------------------------------------------------------------
if ($ProducedFiles.Count -gt 0) {
    $ChecksumsPath = Join-Path $OutputDir 'SHA256SUMS.txt'
    $ChecksumLines = foreach ($file in $ProducedFiles) {
        $hash = (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash.ToLowerInvariant()
        $name = [System.IO.Path]::GetFileName($file)
        "$hash  $name"
    }
    $Utf8NoBom = New-Object System.Text.UTF8Encoding($false)
    [System.IO.File]::WriteAllText($ChecksumsPath, ($ChecksumLines -join "`n") + "`n", $Utf8NoBom)
    $ProducedFiles.Add($ChecksumsPath)
}

Write-Host ''
Write-Host 'Packaging complete:' -ForegroundColor Green
foreach ($file in $ProducedFiles) {
    $item = Get-Item -LiteralPath $file
    $sizeMb = [Math]::Round($item.Length / 1MB, 2)
    Write-Host ("  - {0} ({1} MB)" -f $item.FullName, $sizeMb)
}
