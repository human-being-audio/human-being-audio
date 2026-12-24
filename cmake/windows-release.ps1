param(
    [Parameter(Mandatory, ParameterSetName = 'Build')][string]$Product,
    [Parameter(ParameterSetName = 'Build')][ValidateSet('release', 'ci', 'dev', 'windows-editor')][string]$Preset = 'release',
    [Parameter(ParameterSetName = 'Build')][switch]$Aax,
    [Parameter(Mandatory, ParameterSetName = 'Modules')][switch]$Modules,
    [Parameter(ParameterSetName = 'Build')][Parameter(ParameterSetName = 'Modules')][switch]$NoTests,
    # Print the pinned versions as step outputs: the workflows name their LLVM and ccache caches by them.
    [Parameter(Mandatory, ParameterSetName = 'Pins')][switch]$Pins
)
$ErrorActionPreference = 'Stop'

# Each digest is the SHA-256 that GitHub's release metadata gives for the asset.
$llvmVersion = '23.1.7'
$llvmSha256 = 'cd0b22824b56c238f1049d87d62e849469b1cc8e8101b594e1d96d66d12ddbac'
$ccacheVersion = '4.14.4'
$ccacheSha256 = 'e3084bd3660319dd27d561edb95e33a926b11ca1617985ea50ed8a2ec24fe80e'
if ($Pins) {
    "llvm=$llvmVersion"
    "ccache=$ccacheVersion"
    exit 0
}

if (!$Modules) {
    $catalogue = Get-Content -Raw "$PSScriptRoot/../studio.json" | ConvertFrom-Json -AsHashtable
    if (!$catalogue.products.ContainsKey($Product)) { throw "Unknown studio product: $Product" }
    Set-Location -LiteralPath "$PSScriptRoot/../products/$Product"
} else {
    Set-Location -LiteralPath "$PSScriptRoot/.."
}
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
Import-Module "$vs\Common7\Tools\Microsoft.VisualStudio.DevShell.dll"
Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64'

$tempDir = if ($env:RUNNER_TEMP) { $env:RUNNER_TEMP } else { $env:TEMP }

# Optional ccache setup (used in CI when HBA_TOOLS_DIR is configured; also respects any ccache already on PATH).
if ($env:HBA_TOOLS_DIR) {
    $ccacheDir = Join-Path $env:HBA_TOOLS_DIR "ccache-$ccacheVersion-windows-x86_64"
    $ccacheExe = Join-Path $ccacheDir 'ccache.exe'
    if (!(Test-Path $ccacheExe)) {
        New-Item -ItemType Directory -Force -Path $env:HBA_TOOLS_DIR | Out-Null
        $ccacheZip = Join-Path $tempDir "ccache-$ccacheVersion-windows-x86_64.zip"
        Invoke-WebRequest "https://github.com/ccache/ccache/releases/download/v$ccacheVersion/ccache-$ccacheVersion-windows-x86_64.zip" -OutFile $ccacheZip
        if ((Get-FileHash $ccacheZip).Hash -ne $ccacheSha256) {
            throw 'ccache archive digest does not match the upstream release.'
        }
        Expand-Archive -Path $ccacheZip -DestinationPath $env:HBA_TOOLS_DIR -Force
    }
    $env:PATH = "$ccacheDir;$env:PATH"
}

$llvmBin = "${env:ProgramFiles}\LLVM\bin"
$clangExe = Join-Path $llvmBin 'clang++.exe'
$hasLlvm = $false
if (Test-Path $clangExe) {
    $ver = (& $clangExe --version 2>$null | Out-String)
    $hasLlvm = $ver -match [regex]::Escape($llvmVersion)
}
if (!$hasLlvm) {
    $msi = Join-Path $tempDir "LLVM-$llvmVersion-win64.msi"
    Invoke-WebRequest "https://github.com/llvm/llvm-project/releases/download/llvmorg-$llvmVersion/LLVM-$llvmVersion-win64.msi" -OutFile $msi
    if ((Get-FileHash $msi).Hash -ne $llvmSha256) {
        throw 'LLVM installer digest does not match the upstream release.'
    }
    $install = Start-Process msiexec.exe -ArgumentList "/i `"$msi`" /qn /norestart" -Wait -PassThru
    if ($install.ExitCode) { exit $install.ExitCode }
}
$env:CC = 'clang'
$env:CXX = 'clang++'
# Use upstream LLVM's GNU-style driver with the MSVC SDK and runtime.
$env:PATH = "$llvmBin;$env:PATH"

if ($Modules) {
    cmake -S modules -B modules/build -G Ninja -DCMAKE_BUILD_TYPE=Release
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    cmake --build modules/build
    if ($LASTEXITCODE -or $NoTests) { exit $LASTEXITCODE }
    ctest --test-dir modules/build -j 4 --output-on-failure --no-tests=error --timeout 60 --output-junit junit.xml
    exit $LASTEXITCODE
}

if ($Aax) {
    cmake --preset ci -B build/aax -DHBA_AAX=ON
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    cmake --build build/aax --target hba_aax
    exit $LASTEXITCODE
}

cmake --preset $Preset
if ($LASTEXITCODE) { exit $LASTEXITCODE }
cmake --build --preset $Preset
if ($LASTEXITCODE -or $NoTests) { exit $LASTEXITCODE }
ctest --preset $Preset
exit $LASTEXITCODE
