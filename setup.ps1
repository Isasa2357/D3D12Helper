[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release', 'RelWithDebInfo', 'MinSizeRel')]
    [string]$Configuration = 'Release',
    [switch]$Test
)

$ErrorActionPreference = 'Stop'
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path -LiteralPath $vswhere)) {
    throw 'Install Visual Studio or Build Tools with Desktop development with C++ and a Windows SDK.'
}

# Include Build Tools and preview installations as well as the full IDE.
$vsOptions = @('-products', '*', '-prerelease', '-requires', 'Microsoft.VisualStudio.Component.VC.Tools.x86.x64')
$cmakeCandidates = @(
    (Get-Command cmake.exe -ErrorAction SilentlyContinue | Select-Object -First 1).Source
    & $vswhere @vsOptions -find 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
)
$cmake = $null
foreach ($candidate in ($cmakeCandidates | Where-Object { $_ } | Select-Object -Unique)) {
    $capsJson = & $candidate -E capabilities
    if ($LASTEXITCODE -ne 0) { continue }
    $caps = $capsJson | ConvertFrom-Json
    if ([version]::new($caps.version.major, $caps.version.minor) -lt [version]'3.20') { continue }
    $generators = $caps.generators.name | Where-Object { $_ -match '^Visual Studio (\d+) \d{4}$' } |
        Sort-Object { [int]($_.Split(' ')[2]) } -Descending
    foreach ($generator in $generators) {
        $major = [int]$generator.Split(' ')[2]
        $instance = & $vswhere @vsOptions -latest -version "[$major.0,$($major + 1).0)" -property installationPath
        if ($instance) {
            $cmake = $candidate
            break
        }
    }
    if ($cmake) { break }
}
if (-not $cmake) {
    throw 'No compatible CMake/Visual Studio pair found. Install CMake 3.20+ with support for your Visual Studio version, x64/x86 MSVC tools, and a Windows SDK.'
}

$build = Join-Path $PSScriptRoot "out/build/vs$major-x64"
$enableTests = if ($Test) { 'ON' } else { 'OFF' }
Write-Host "Building with $generator ($instance) using $cmake"
& $cmake -S $PSScriptRoot -B $build -G $generator -A x64 "-DCMAKE_GENERATOR_INSTANCE=$instance" `
    "-DD3D12HELPER_BUILD_TESTS=$enableTests" -DD3D12HELPER_BUILD_SAMPLES=OFF
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

& $cmake --build $build --config $Configuration
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
if ($Test) {
    $ctest = Join-Path (Split-Path -Parent $cmake) 'ctest.exe'
    & $ctest --test-dir $build -C $Configuration --output-on-failure
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
