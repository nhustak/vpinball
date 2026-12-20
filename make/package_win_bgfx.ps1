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

function Find-MsvcCrtRedistDir {
    # 1. Explicit VCToolsRedistDir (set in Visual Studio Developer shells / some CI setups)
    if (-not [string]::IsNullOrWhiteSpace($env:VCToolsRedistDir) -and (Test-Path -LiteralPath $env:VCToolsRedistDir)) {
        $x64Dir = Join-Path $env:VCToolsRedistDir 'x64'
        if (Test-Path -LiteralPath $x64Dir) {
            $crtDir = Get-ChildItem -LiteralPath $x64Dir -Directory -Filter 'Microsoft.VC*.CRT' -ErrorAction SilentlyContinue |
                Sort-Object Name -Descending |
                Select-Object -First 1
            if ($crtDir) {
                return $crtDir.FullName
            }
        }
    }

    # 2. Discover Visual Studio installations via vswhere.exe (-all, matching build_win_bgfx.ps1)
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (Test-Path -LiteralPath $vswhere) {
        $vsInstalls = @(& $vswhere -all -prerelease -products * `
            -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 `
            -sort -property installationPath | Where-Object { $_ })
        if ($vsInstalls.Count -eq 0) {
            $vsInstalls = @(& $vswhere -all -prerelease -products * -sort -property installationPath | Where-Object { $_ })
        }

        foreach ($vsInstall in $vsInstalls) {
            $redistRoot = Join-Path $vsInstall.Trim() 'VC\Redist\MSVC'
            if (-not (Test-Path -LiteralPath $redistRoot)) {
                continue
            }

            $versionDirs = @(Get-ChildItem -LiteralPath $redistRoot -Directory -ErrorAction SilentlyContinue |
                Where-Object { $_.Name -match '^\d+\.' } |
                Sort-Object {
                    try { [version]$_.Name } catch { [version]'0.0' }
                } -Descending)

            foreach ($verDir in $versionDirs) {
                $x64Dir = Join-Path $verDir.FullName 'x64'
                if (-not (Test-Path -LiteralPath $x64Dir)) {
                    continue
                }
                $crtDir = Get-ChildItem -LiteralPath $x64Dir -Directory -Filter 'Microsoft.VC*.CRT' -ErrorAction SilentlyContinue |
                    Sort-Object Name -Descending |
                    Select-Object -First 1
                if ($crtDir -and (Test-Path -LiteralPath (Join-Path $crtDir.FullName 'vcruntime140.dll'))) {
                    return $crtDir.FullName
                }
            }
        }
    }

    return $null
}

function Copy-MsvcCrtDlls {
    param([Parameter(Mandatory)][string]$DestinationDir)

    $coreRequired = @('vcruntime140.dll', 'vcruntime140_1.dll', 'msvcp140.dll')
    $knownCrtDlls = @(
        'vcruntime140.dll',
        'vcruntime140_1.dll',
        'vcruntime140_threads.dll',
        'msvcp140.dll',
        'msvcp140_1.dll',
        'msvcp140_2.dll',
        'msvcp140_atomic_wait.dll',
        'msvcp140_codecvt_ids.dll',
        'concrt140.dll'
    )

    $copied = New-Object System.Collections.Generic.List[string]
    $redistDir = Find-MsvcCrtRedistDir

    if ($redistDir) {
        Write-Host "Bundling MSVC x64 CRT DLLs from $redistDir ..." -ForegroundColor Cyan
        foreach ($dll in @(Get-ChildItem -LiteralPath $redistDir -Filter '*.dll' -File)) {
            Copy-Item -LiteralPath $dll.FullName -Destination (Join-Path $DestinationDir $dll.Name) -Force
            $copied.Add($dll.Name)
        }
    }
    else {
        $sys32 = Join-Path $env:SystemRoot 'System32'
        Write-Warning "Visual Studio MSVC x64 CRT redistributable directory was not found; falling back to $sys32."
        foreach ($name in $knownCrtDlls) {
            $src = Join-Path $sys32 $name
            if (Test-Path -LiteralPath $src) {
                Copy-Item -LiteralPath $src -Destination (Join-Path $DestinationDir $name) -Force
                $copied.Add($name)
            }
        }
    }

    $missingCore = @($coreRequired | Where-Object { -not (Test-Path -LiteralPath (Join-Path $DestinationDir $_)) })
    if ($missingCore.Count -gt 0) {
        throw "Required MSVC x64 CRT runtime DLL(s) could not be staged: $($missingCore -join ', '). Ensure the Visual Studio C++ x64 redistributable component is installed."
    }

    Write-Host ("  Staged {0} MSVC CRT DLL(s): {1}" -f $copied.Count, ($copied -join ', ')) -ForegroundColor DarkGray
}

function Get-PeImportedDlls {
    param([Parameter(Mandatory)][string]$FilePath)

    $bytes = [System.IO.File]::ReadAllBytes($FilePath)
    if ($bytes.Length -lt 64 -or $bytes[0] -ne 0x4D -or $bytes[1] -ne 0x5A) {
        return @()
    }

    $peOffset = [BitConverter]::ToInt32($bytes, 0x3C)
    if ($peOffset -lt 0 -or ($peOffset + 24) -gt $bytes.Length) {
        return @()
    }
    if ($bytes[$peOffset] -ne 0x50 -or $bytes[$peOffset + 1] -ne 0x45 -or $bytes[$peOffset + 2] -ne 0 -or $bytes[$peOffset + 3] -ne 0) {
        return @()
    }

    $numSections = [BitConverter]::ToUInt16($bytes, $peOffset + 6)
    $sizeOfOptHeader = [BitConverter]::ToUInt16($bytes, $peOffset + 20)
    $optOffset = $peOffset + 24
    if (($optOffset + $sizeOfOptHeader) -gt $bytes.Length) {
        return @()
    }

    $magic = [BitConverter]::ToUInt16($bytes, $optOffset)
    $dataDirOffset = switch ($magic) {
        0x20B { $optOffset + 112 } # PE32+ (x64)
        0x10B { $optOffset + 96 }  # PE32 (x86)
        default { return @() }
    }
    if (($dataDirOffset + 16) -gt $bytes.Length) {
        return @()
    }

    $importRva = [BitConverter]::ToUInt32($bytes, $dataDirOffset + 8)
    if ($importRva -eq 0) {
        return @()
    }

    $sections = New-Object System.Collections.Generic.List[object]
    $secTableOffset = $optOffset + $sizeOfOptHeader
    for ($i = 0; $i -lt $numSections; $i++) {
        $s = $secTableOffset + ($i * 40)
        if (($s + 40) -gt $bytes.Length) { break }
        $vSize = [BitConverter]::ToUInt32($bytes, $s + 8)
        $vAddr = [BitConverter]::ToUInt32($bytes, $s + 12)
        $rawSize = [BitConverter]::ToUInt32($bytes, $s + 16)
        $rawPtr = [BitConverter]::ToUInt32($bytes, $s + 20)
        $sections.Add([pscustomobject]@{
            VirtualAddress   = $vAddr
            Span             = [Math]::Max($vSize, $rawSize)
            PointerToRawData = $rawPtr
        })
    }

    $resolveRva = {
        param([uint32]$rva)
        foreach ($sec in $sections) {
            if ($rva -ge $sec.VirtualAddress -and $rva -lt ($sec.VirtualAddress + $sec.Span)) {
                return [int]($sec.PointerToRawData + ($rva - $sec.VirtualAddress))
            }
        }
        return -1
    }

    $descOffset = & $resolveRva $importRva
    if ($descOffset -lt 0) {
        return @()
    }

    $imports = New-Object System.Collections.Generic.List[string]
    while (($descOffset + 20) -le $bytes.Length) {
        $origFirstThunk = [BitConverter]::ToUInt32($bytes, $descOffset)
        $nameRva = [BitConverter]::ToUInt32($bytes, $descOffset + 12)
        $firstThunk = [BitConverter]::ToUInt32($bytes, $descOffset + 16)
        if ($origFirstThunk -eq 0 -and $nameRva -eq 0 -and $firstThunk -eq 0) {
            break
        }
        if ($nameRva -ne 0) {
            $nameOffset = & $resolveRva $nameRva
            if ($nameOffset -ge 0 -and $nameOffset -lt $bytes.Length) {
                $end = $nameOffset
                while ($end -lt $bytes.Length -and $bytes[$end] -ne 0) {
                    $end++
                }
                if ($end -gt $nameOffset) {
                    $imports.Add([System.Text.Encoding]::ASCII.GetString($bytes, $nameOffset, $end - $nameOffset))
                }
            }
        }
        $descOffset += 20
    }

    return $imports.ToArray()
}

function Test-StagedRuntimeDependencies {
    param([Parameter(Mandatory)][string]$StageDir)

    Write-Host 'Verifying PE runtime DLL dependencies in staged directory ...' -ForegroundColor Cyan

    $stagedRootDlls = @{}
    foreach ($f in @(Get-ChildItem -LiteralPath $StageDir -Filter '*.dll' -File)) {
        $stagedRootDlls[$f.Name.ToLowerInvariant()] = $true
    }

    $sys32 = Join-Path $env:SystemRoot 'System32'
    $mustBundlePatterns = @(
        '^vcruntime140.*\.dll$',
        '^msvcp140.*\.dll$',
        '^concrt140.*\.dll$',
        '^vcomp140.*\.dll$',
        '^mfc140.*\.dll$',
        '^libgcc_.*\.dll$',
        '^libstdc\+\+.*\.dll$',
        '^libwinpthread.*\.dll$'
    )

    $targets = New-Object System.Collections.Generic.List[System.IO.FileInfo]
    $targets.Add((Get-Item -LiteralPath (Join-Path $StageDir 'VPinballX_BGFX64.exe')))
    foreach ($f in @(Get-ChildItem -LiteralPath $StageDir -Filter '*.dll' -File)) {
        $targets.Add($f)
    }
    $pluginsDir = Join-Path $StageDir 'plugins'
    if (Test-Path -LiteralPath $pluginsDir) {
        foreach ($f in @(Get-ChildItem -LiteralPath $pluginsDir -Filter '*.dll' -File -Recurse)) {
            $targets.Add($f)
        }
    }

    $missing = New-Object System.Collections.Generic.List[string]
    foreach ($target in $targets) {
        $localDir = $target.DirectoryName
        $imports = Get-PeImportedDlls -FilePath $target.FullName
        foreach ($dllName in $imports) {
            $lower = $dllName.ToLowerInvariant()
            if ($stagedRootDlls.ContainsKey($lower)) {
                continue
            }
            if (Test-Path -LiteralPath (Join-Path $localDir $dllName)) {
                continue
            }

            $mustBeBundled = $false
            foreach ($pattern in $mustBundlePatterns) {
                if ($lower -match $pattern) {
                    $mustBeBundled = $true
                    break
                }
            }
            if ($mustBeBundled) {
                $rel = $target.FullName.Substring($StageDir.Length).TrimStart('\', '/')
                $missing.Add("$rel -> $dllName (must be bundled in stage root)")
                continue
            }

            # Windows API sets and standard OS DLLs present in System32 are provided by Windows.
            if ($lower -like 'api-ms-win-*' -or $lower -like 'ext-ms-win-*' -or $lower -eq 'ucrtbase.dll') {
                continue
            }
            if (Test-Path -LiteralPath (Join-Path $sys32 $dllName)) {
                continue
            }

            $rel = $target.FullName.Substring($StageDir.Length).TrimStart('\', '/')
            $missing.Add("$rel -> $dllName")
        }
    }

    if ($missing.Count -gt 0) {
        $details = ($missing | Sort-Object -Unique) -join "`n  - "
        throw "Missing runtime DLL dependencies in staged package:`n  - $details"
    }

    Write-Host ("  Verified {0} PE binaries with no missing runtime DLL dependencies." -f $targets.Count) -ForegroundColor Green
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

Copy-MsvcCrtDlls -DestinationDir $StageDir
Test-StagedRuntimeDependencies -StageDir $StageDir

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
