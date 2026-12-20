BeforeAll {
    $repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..' '..')).Path
    . (Join-Path $repoRoot 'make' 'package_win_bgfx.common.ps1')
}

Describe 'ConvertTo-NumericVersion' {
    It 'converts fork tag <DisplayVersion> to <Expected>' -TestCases @(
        @{ DisplayVersion = 'v10.9.0-nh.4';               Expected = '10.9.0.4' }
        @{ DisplayVersion = '10.9.0-nh.1';                Expected = '10.9.0.1' }
        @{ DisplayVersion = 'V10.9.0-rc.2';               Expected = '10.9.0.2' }
        @{ DisplayVersion = '10.9.0.123';                 Expected = '10.9.0.123' }
        @{ DisplayVersion = '10.9.0';                     Expected = '10.9.0.0' }
        @{ DisplayVersion = '10.9';                       Expected = '10.9.0.0' }
        @{ DisplayVersion = '10';                         Expected = '10.0.0.0' }
        @{ DisplayVersion = '10.9.0.4.99';                Expected = '10.9.0.4' }
        @{ DisplayVersion = '10.9.0-rc.2.build.7';        Expected = '10.9.0.2' }
        @{ DisplayVersion = 'v10.9.0-abc1234';            Expected = '10.9.0.1234' }
        @{ DisplayVersion = 'v10.9.0-abcdef';             Expected = '10.9.0.0' }
        @{ DisplayVersion = '0.0.0.0';                    Expected = '0.0.0.0' }
    ) {
        param($DisplayVersion, $Expected)
        ConvertTo-NumericVersion -DisplayVersion $DisplayVersion | Should -Be $Expected
    }

    It 'clamps segments exceeding 65535 to 65535 (<DisplayVersion> -> <Expected>)' -TestCases @(
        @{ DisplayVersion = '10.9.0.65535';               Expected = '10.9.0.65535' }
        @{ DisplayVersion = '10.9.0.65536';               Expected = '10.9.0.65535' }
        @{ DisplayVersion = '10.70000.99999.123456';      Expected = '10.65535.65535.65535' }
        @{ DisplayVersion = '10.9.0.99999999999999999999'; Expected = '10.9.0.65535' }
    ) {
        param($DisplayVersion, $Expected)
        ConvertTo-NumericVersion -DisplayVersion $DisplayVersion | Should -Be $Expected
    }

    It 'returns 0.0.0.0 for empty or non-numeric inputs (<DisplayVersion>)' -TestCases @(
        @{ DisplayVersion = '';               Expected = '0.0.0.0' }
        @{ DisplayVersion = '   ';            Expected = '0.0.0.0' }
        @{ DisplayVersion = 'no-digits-here'; Expected = '0.0.0.0' }
        @{ DisplayVersion = '---...___';      Expected = '0.0.0.0' }
    ) {
        param($DisplayVersion, $Expected)
        ConvertTo-NumericVersion -DisplayVersion $DisplayVersion | Should -Be $Expected
    }
}

Describe 'Get-DefaultVersion' {
    It 'reads version macros from the repository vpversion.h and appends a git sha or local suffix' {
        $ver = Get-DefaultVersion -RepoRoot $repoRoot
        $ver | Should -Match '^\d+\.\d+\.\d+-[0-9a-zA-Z]+$'
    }

    It 'parses custom VP_VERSION macros and falls back to -local outside a git repo' {
        $fakeRepo = Join-Path $TestDrive 'fake-repo-with-header'
        $headerDir = Join-Path $fakeRepo 'src' 'core'
        New-Item -ItemType Directory -Path $headerDir -Force | Out-Null
        @(
            '#define VP_VERSION_MAJOR    12'
            '#define VP_VERSION_MINOR    3'
            '#define VP_VERSION_REV      4'
        ) | Set-Content -LiteralPath (Join-Path $headerDir 'vpversion.h') -Encoding utf8

        Get-DefaultVersion -RepoRoot $fakeRepo | Should -Be '12.3.4-local'
    }

    It 'falls back to 10.9.0-local when vpversion.h is absent outside a git repo' {
        $emptyRepo = Join-Path $TestDrive 'fake-repo-empty'
        New-Item -ItemType Directory -Path $emptyRepo -Force | Out-Null

        Get-DefaultVersion -RepoRoot $emptyRepo | Should -Be '10.9.0-local'
    }
}

Describe 'Find-Iscc' {
    It 'returns the resolved path when -ExplicitPath exists' {
        $fakeIscc = Join-Path $TestDrive 'ISCC.exe'
        Set-Content -LiteralPath $fakeIscc -Value '' -Encoding ascii

        $resolved = Find-Iscc -ExplicitPath $fakeIscc
        $resolved | Should -Be (Resolve-Path -LiteralPath $fakeIscc).Path
    }

    It 'throws when -ExplicitPath does not exist' {
        $missing = Join-Path $TestDrive 'missing-ISCC.exe'
        { Find-Iscc -ExplicitPath $missing } | Should -Throw '*not found*'
    }
}

Describe 'Copy-DirectoryFiltered' {
    It 'copies runtime files recursively while excluding debug artifacts, logs, and VPinballX.ini' {
        $src = Join-Path $TestDrive 'stage-src'
        $dst = Join-Path $TestDrive 'stage-dst'
        $nested = Join-Path $src 'sub' 'dir'
        New-Item -ItemType Directory -Path $nested -Force | Out-Null

        Set-Content -LiteralPath (Join-Path $src 'plugin.dll') -Value 'dll' -Encoding ascii
        Set-Content -LiteralPath (Join-Path $src 'plugin.pdb') -Value 'pdb' -Encoding ascii
        Set-Content -LiteralPath (Join-Path $src 'upper.PDB') -Value 'pdb-upper' -Encoding ascii
        Set-Content -LiteralPath (Join-Path $src 'plugin.lib') -Value 'lib' -Encoding ascii
        Set-Content -LiteralPath (Join-Path $src 'plugin.exp') -Value 'exp' -Encoding ascii
        Set-Content -LiteralPath (Join-Path $src 'debug.log') -Value 'log' -Encoding ascii
        Set-Content -LiteralPath (Join-Path $src 'VPinballX.ini') -Value 'ini' -Encoding ascii
        Set-Content -LiteralPath (Join-Path $nested 'data.txt') -Value 'ok' -Encoding ascii
        Set-Content -LiteralPath (Join-Path $nested 'temp.ilk') -Value 'ilk' -Encoding ascii

        Copy-DirectoryFiltered -Source $src -Destination $dst

        Test-Path -LiteralPath (Join-Path $dst 'plugin.dll') | Should -BeTrue
        Test-Path -LiteralPath (Join-Path $dst 'sub' 'dir' 'data.txt') | Should -BeTrue

        Test-Path -LiteralPath (Join-Path $dst 'plugin.pdb') | Should -BeFalse
        Test-Path -LiteralPath (Join-Path $dst 'upper.PDB') | Should -BeFalse
        Test-Path -LiteralPath (Join-Path $dst 'plugin.lib') | Should -BeFalse
        Test-Path -LiteralPath (Join-Path $dst 'plugin.exp') | Should -BeFalse
        Test-Path -LiteralPath (Join-Path $dst 'debug.log') | Should -BeFalse
        Test-Path -LiteralPath (Join-Path $dst 'VPinballX.ini') | Should -BeFalse
        Test-Path -LiteralPath (Join-Path $dst 'sub' 'dir' 'temp.ilk') | Should -BeFalse
    }
}
