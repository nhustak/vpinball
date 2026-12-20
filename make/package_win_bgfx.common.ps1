<#
.SYNOPSIS
    Shared helper functions for Windows x64 BGFX packaging (`make/package_win_bgfx.ps1`).
#>

function Get-DefaultVersion {
    param(
        [string]$RepoRoot
    )

    if ([string]::IsNullOrWhiteSpace($RepoRoot)) {
        $RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
    }

    $vpVersionHeader = [System.IO.Path]::Combine($RepoRoot, 'src', 'core', 'vpversion.h')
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
    param(
        [Parameter(Mandatory)]
        [AllowEmptyString()]
        [string]$DisplayVersion
    )

    $parts = @(0, 0, 0, 0)
    $numberMatches = [regex]::Matches($DisplayVersion, '\d+')
    for ($i = 0; $i -lt [Math]::Min(4, $numberMatches.Count); $i++) {
        [long]$parsed = 0
        if ([long]::TryParse($numberMatches[$i].Value, [ref]$parsed)) {
            if ($parsed -lt 0) { $parsed = 0 }
            if ($parsed -gt 65535) { $parsed = 65535 }
            $parts[$i] = [int]$parsed
        }
        else {
            $parts[$i] = 65535
        }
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

    $candidates = New-Object System.Collections.Generic.List[string]
    if (-not [string]::IsNullOrWhiteSpace(${env:ProgramFiles(x86)})) {
        $candidates.Add((Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 6\ISCC.exe'))
    }
    if (-not [string]::IsNullOrWhiteSpace($env:ProgramFiles)) {
        $candidates.Add((Join-Path $env:ProgramFiles 'Inno Setup 6\ISCC.exe'))
    }
    if (-not [string]::IsNullOrWhiteSpace($env:LOCALAPPDATA)) {
        $candidates.Add((Join-Path $env:LOCALAPPDATA 'Programs\Inno Setup 6\ISCC.exe'))
    }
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
