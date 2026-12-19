<#
.SYNOPSIS
    Repeatable local Windows MSBuild helper for Visual Pinball (BGFX x64 by default).

.DESCRIPTION
    1. Verifies required prebuilt third-party libraries (and shaderc.exe for BGFX) are present,
       printing the exact `gh run download` command if anything is missing.
    2. Generates the Visual Studio solution in .build\vsproject non-interactively if needed.
    3. Builds vpx.vcxproj directly with MSBuild (`/m /nr:false`) so MSBuild worker nodes exit
       cleanly and vpx-test is not built/launched unintentionally.

.EXAMPLE
    .\make\build_win_bgfx.ps1

.EXAMPLE
    .\make\build_win_bgfx.ps1 -Configuration Debug_BGFX -Clean
#>

[CmdletBinding()]
param(
    [ValidateSet('Release_BGFX', 'Debug_BGFX', 'Release_GL', 'Debug_GL', 'Release', 'Debug')]
    [string]$Configuration = 'Release_BGFX',

    [ValidateSet('x64', 'Win32')]
    [string]$Platform = 'x64',

    [ValidateSet('2026', '2022', '2019')]
    [string]$VsVersion = '2026',

    [switch]$Clean,

    [switch]$RegenerateSolution
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$VsProjectDir = Join-Path $RepoRoot '.build\vsproject'
$VpxProj = Join-Path $VsProjectDir 'vpx.vcxproj'

$ArchDir = if ($Platform -eq 'x64') { 'windows-x64' } else { 'windows-x86' }
$LibSuffix = if ($Platform -eq 'x64') { '64' } else { '' }
$IsBgfx = $Configuration -like '*_BGFX'

# ---------------------------------------------------------------------------
# 1. Verify prebuilt third-party dependencies
# ---------------------------------------------------------------------------
$BuildLibsDir = Join-Path $RepoRoot "third-party\build-libs\$ArchDir"
$ToolsDir = Join-Path $RepoRoot "third-party\tools\$ArchDir"

$RequiredFiles = @(
    (Join-Path $BuildLibsDir "SDL3$LibSuffix.lib"),
    (Join-Path $BuildLibsDir "SDL3_ttf$LibSuffix.lib"),
    (Join-Path $BuildLibsDir "freeimage$LibSuffix.lib"),
    (Join-Path $BuildLibsDir 'opusfile.lib'),
    (Join-Path $BuildLibsDir 'zlibstatic.lib')
)

if ($IsBgfx) {
    $RequiredFiles += @(
        (Join-Path $BuildLibsDir "bgfx$LibSuffix.lib"),
        (Join-Path $BuildLibsDir "bx$LibSuffix.lib"),
        (Join-Path $BuildLibsDir "bimg$LibSuffix.lib"),
        (Join-Path $BuildLibsDir "bimg_encode$LibSuffix.lib"),
        (Join-Path $BuildLibsDir "openxr_loader$LibSuffix.lib"),
        (Join-Path $ToolsDir 'shaderc.exe')
    )
}

$MissingFiles = @($RequiredFiles | Where-Object { -not (Test-Path -LiteralPath $_) })
if ($MissingFiles.Count -gt 0) {
    Write-Host ''
    Write-Host "Missing prebuilt third-party dependencies for $Configuration|$Platform ($ArchDir):" -ForegroundColor Red
    foreach ($f in $MissingFiles) {
        $rel = $f.Substring($RepoRoot.Length).TrimStart('\', '/')
        Write-Host "  - $rel" -ForegroundColor Yellow
    }
    Write-Host ''
    Write-Host 'Download the latest prebuilt third-party archive from upstream GitHub Actions:' -ForegroundColor Cyan
    Write-Host ''
    Write-Host "  `$runId = gh run list -R vpinball/vpinball -w vpinball.yml --branch master --status success -L 1 --json databaseId -q '.[0].databaseId'"
    Write-Host "  `$art   = gh api `"repos/vpinball/vpinball/actions/runs/`$runId/artifacts`" --jq '.artifacts[].name | select(endswith(`"-dev-third-party-$ArchDir-Release.zip`"))' | Select-Object -First 1"
    Write-Host "  gh run download `$runId -R vpinball/vpinball -n `$art -D third-party"
    Write-Host ''
    Write-Host "Or build externals locally from MSYS2/git-bash via: ./platforms/$ArchDir/external.sh" -ForegroundColor DarkGray
    exit 1
}

# ---------------------------------------------------------------------------
# 2. Locate MSBuild (and CMake for BGFX shader generation)
# ---------------------------------------------------------------------------
function Find-MSBuild {
    $cmd = Get-Command msbuild.exe -ErrorAction SilentlyContinue
    if ($cmd) {
        return $cmd.Source
    }

    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (Test-Path -LiteralPath $vswhere) {
        $found = & $vswhere -all -prerelease -products * `
            -requires Microsoft.Component.MSBuild `
            -find 'MSBuild\**\Bin\MSBuild.exe' | Select-Object -First 1
        if ($found -and (Test-Path -LiteralPath $found)) {
            return $found
        }
    }

    throw 'MSBuild.exe was not found on PATH or via vswhere.exe. Install Visual Studio Build Tools or run from a Developer PowerShell.'
}

$MsBuildPath = Find-MSBuild
Write-Host "Using MSBuild: $MsBuildPath" -ForegroundColor DarkGray

if ($IsBgfx -and -not (Get-Command cmake.exe -ErrorAction SilentlyContinue)) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (Test-Path -LiteralPath $vswhere) {
        # -latest -products * can return another VS-based product (e.g. SQL Server
        # Management Studio 22) instead of Visual Studio, so search all installs and
        # prefer ones that ship the CMake component, falling back to any install that
        # actually contains the bundled cmake.exe.
        $vsInstalls = @(& $vswhere -all -prerelease -products * `
            -requires Microsoft.VisualStudio.Component.VC.CMake.Project `
            -sort -property installationPath | Where-Object { $_ })
        if ($vsInstalls.Count -eq 0) {
            $vsInstalls = @(& $vswhere -all -prerelease -products * -sort -property installationPath | Where-Object { $_ })
        }
        foreach ($vsInstall in $vsInstalls) {
            $vsCmakeDir = Join-Path $vsInstall.Trim() 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin'
            if (Test-Path -LiteralPath (Join-Path $vsCmakeDir 'cmake.exe')) {
                $env:PATH = "$vsCmakeDir;$env:PATH"
                break
            }
        }
    }
    if (-not (Get-Command cmake.exe -ErrorAction SilentlyContinue)) {
        throw 'cmake.exe is required for BGFX shader generation and was not found on PATH or in Visual Studio.'
    }
}

# ---------------------------------------------------------------------------
# 3. Generate Visual Studio solution non-interactively if needed
# ---------------------------------------------------------------------------
if ($RegenerateSolution -or -not (Test-Path -LiteralPath $VpxProj)) {
    Write-Host "Generating Visual Studio $VsVersion solution in .build\vsproject ..." -ForegroundColor Cyan
    $CreateBat = Join-Path $PSScriptRoot 'create_vs_solution.bat'
    & cmd.exe /c "`"$CreateBat`" $VsVersion"
    if ($LASTEXITCODE -ne 0) {
        throw "create_vs_solution.bat failed with exit code $LASTEXITCODE"
    }
}

# ---------------------------------------------------------------------------
# 4. Build vpx.vcxproj directly (with /m /nr:false)
# ---------------------------------------------------------------------------
$Target = if ($Clean) { 'Rebuild' } else { 'Build' }
# Preserve trailing backslash on SolutionDir even if the repo path contains spaces
$SolutionDirProp = if ($VsProjectDir -match '\s') { "/p:SolutionDir=$VsProjectDir\\" } else { "/p:SolutionDir=$VsProjectDir\" }

$MsBuildArgs = @(
    $VpxProj,
    "/t:$Target",
    '/m',
    '/nr:false',
    "/p:Configuration=$Configuration",
    "/p:Platform=$Platform",
    $SolutionDirProp
)

Write-Host "Building vpx.vcxproj ($Configuration|$Platform, target=$Target) ..." -ForegroundColor Cyan
& $MsBuildPath @MsBuildArgs
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}

$TargetName = switch ($Configuration) {
    'Release_BGFX' { "VPinballX_BGFX$LibSuffix.exe" }
    'Debug_BGFX'   { "VPinballX_BGFX$LibSuffix.exe" }
    'Release_GL'   { "VPinballX_GL$LibSuffix.exe" }
    'Debug_GL'     { "VPinballX_GL$LibSuffix.exe" }
    default        { "VPinballX$LibSuffix.exe" }
}
$OutputExe = Join-Path $RepoRoot ".build\bin\vpx\$Configuration-$Platform\$TargetName"
Write-Host ''
Write-Host "Build succeeded: $OutputExe" -ForegroundColor Green
