param([Parameter(Mandatory)][string]$Manifest)
$ErrorActionPreference = 'Stop'
# Qualifies the signed All Plugins installer, from the repository root with the bundle.py env variables.
# Choosing the last plug-in installs only it, and its own uninstaller removes it. Then windows-test.ps1,
# the product installer's test, installs everything silently and runs the first plug-in end to end
# before uninstalling it. Every other plug-in gets the same signature, Installed apps and VST3 identity
# checks, and its own uninstaller must remove it, leaving no Human Being Audio folder behind.
$bundle = Get-Content -Raw -LiteralPath $Manifest | ConvertFrom-Json
$products = @($bundle.products)
$installer = (Resolve-Path "dist/$env:WINDOWS_FILE").Path
$root = Join-Path $env:ProgramFiles $bundle.publisher

function Get-Installed($product) {
    $folder = Join-Path $root $product.name
    $plugin = "$env:CommonProgramFiles\VST3\$($product.name).vst3"
    return [pscustomobject]@{
        Plugin = $plugin
        PE = "$plugin\Contents\x86_64-win\$($product.name).vst3"
        App = Join-Path $folder "$($product.name).exe"
        Uninstaller = Join-Path $folder 'Uninstall.exe'
        Key = "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\HumanBeingAudio-$($product.slug)"
    }
}
function Test-Present($product) {
    $installed = Get-Installed $product
    return (Test-Path -LiteralPath $installed.PE) -and (Test-Path -LiteralPath $installed.App) -and (Test-Path -LiteralPath $installed.Key)
}
function Test-Gone($product) {
    $installed = Get-Installed $product
    return !(Test-Path -LiteralPath $installed.PE) -and !(Test-Path -LiteralPath $installed.App) -and !(Test-Path -LiteralPath $installed.Key)
}
function Test-Signature($path) {
    $signature = Get-AuthenticodeSignature -LiteralPath $path
    if ($signature.Status -ne 'Valid' -or !$signature.TimeStamperCertificate) {
        throw "Missing trusted, timestamped Authenticode signature: $path"
    }
    return $signature.SignerCertificate.Subject
}
function Invoke-Installer($file, $arguments) {
    $process = Start-Process -FilePath $file -ArgumentList $arguments -Wait -PassThru
    if ($process.ExitCode) { throw "$file $arguments returned $($process.ExitCode)" }
}

$publisher = Test-Signature $installer

if ($products.Count -gt 1) {
    $chosen = $products[-1]
    Invoke-Installer $installer "/S /PLUGINS=$($chosen.slug)"
    foreach ($product in $products) {
        if ($product.slug -eq $chosen.slug) {
            if (!(Test-Present $product)) { throw "Choosing $($product.name) did not install it" }
        } elseif (!(Test-Gone $product)) {
            throw "$($product.name) was installed without being chosen"
        }
    }
    Invoke-Installer (Get-Installed $chosen).Uninstaller '/S'
    if (!(Test-Gone $chosen)) { throw "The uninstaller left $($chosen.name) behind" }
}

$first = $products[0]
$env:PRODUCT = $first.slug
$env:NAME = $first.name
$env:VERSION = $first.version
& "$PSScriptRoot/windows-test.ps1"
if (!(Test-Gone $first)) { throw "The uninstaller left $($first.name) behind" }

$rest = @($products | Select-Object -Skip 1)
try {
    foreach ($product in $rest) {
        $installed = Get-Installed $product
        foreach ($file in $installed.PE, $installed.App, $installed.Uninstaller) {
            if ((Test-Signature $file) -ne $publisher) { throw "Publisher mismatch: $file" }
        }
        $registration = Get-ItemProperty $installed.Key
        if ($registration.Publisher -ne $bundle.publisher -or $registration.DisplayVersion -ne $product.version -or $registration.URLInfoAbout -ne $bundle.website) {
            throw "The Installed apps entry of $($product.name) does not match the bundle"
        }
        python factory/release/verify_product.py $product.slug $installed.Plugin --version $product.version
        if ($LASTEXITCODE) { throw "Installed VST3 identity changed: $($product.name)" }
    }
} finally {
    foreach ($product in $rest) {
        $uninstaller = (Get-Installed $product).Uninstaller
        if (Test-Path -LiteralPath $uninstaller) { Invoke-Installer $uninstaller '/S' }
    }
}
foreach ($product in $products) {
    if (!(Test-Gone $product)) { throw "Uninstall left $($product.name) behind" }
}
if (Test-Path -LiteralPath $root) { throw "Uninstall left $root behind" }
