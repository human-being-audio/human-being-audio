param([Parameter(Mandatory)][string]$Manifest)
$ErrorActionPreference = 'Stop'
# Qualifies the signed All Plugins installer, from the repository root with the bundle.py env variables.
# Choosing the last plug-in installs only it, a rerun leaves it alone once a newer version is registered, and its
# own uninstaller removes it. Then
# windows-test.ps1, the product installer's test, installs everything silently and runs the first plug-in end
# to end before uninstalling it. Every other plug-in gets the same signature, Installed apps and VST3 identity
# checks, and its own uninstaller must remove it, leaving no Human Being Audio folder behind. A plug-in's CLAP is
# checked wherever its release built one.
$bundle = Get-Content -Raw -LiteralPath $Manifest | ConvertFrom-Json
$products = @($bundle.products)
$installer = (Resolve-Path "dist/$env:WINDOWS_FILE").Path
$root = Join-Path $env:ProgramFiles $bundle.publisher

# Plugins and PEs: the product's VST3, and its binary and its CLAP's.
function Get-Installed($product) {
    $folder = Join-Path $root $product.name
    $names = @($product.plugins | ForEach-Object { $_.name })
    $claps = @($product.plugins | Where-Object { $_.formats -contains 'CLAP' } | ForEach-Object { $_.name })
    $aax = @($product.plugins | Where-Object { $_.formats -contains 'AAX' } | ForEach-Object { $_.name })
    return [pscustomobject]@{
        Aax = @($aax | ForEach-Object { "$env:CommonProgramFiles\Avid\Audio\Plug-Ins\$_.aaxplugin" })
        Plugins = @($names | ForEach-Object { "$env:CommonProgramFiles\VST3\$_.vst3" })
        PEs = @($names | ForEach-Object { "$env:CommonProgramFiles\VST3\$_.vst3\Contents\x86_64-win\$_.vst3" }) +
              @($claps | ForEach-Object { "$env:CommonProgramFiles\CLAP\$_.clap" }) +
              @($aax | ForEach-Object { "$env:CommonProgramFiles\Avid\Audio\Plug-Ins\$_.aaxplugin\Contents\x64\$_.aaxplugin" })
        App = Join-Path $folder "$($product.name).exe"
        Uninstaller = Join-Path $folder 'Uninstall.exe'
        Key = "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\HumanBeingAudio-$($product.slug)"
    }
}
function Test-Present($product) {
    $installed = Get-Installed $product
    $missing = @($installed.PEs + $installed.App + $installed.Key | Where-Object { !(Test-Path -LiteralPath $_) })
    return $missing.Count -eq 0
}
function Test-Gone($product) {
    $installed = Get-Installed $product
    $aaxReceipts = @($installed.Aax | ForEach-Object { "$_.hba-installed" })
    $left = @($installed.PEs + $installed.App + $installed.Key + $installed.Aax + $aaxReceipts | Where-Object { Test-Path -LiteralPath $_ })
    return $left.Count -eq 0
}
. "$PSScriptRoot/windows-common.ps1"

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
    # Registered as a newer version, with its app gone: a rerun must neither bring the app back nor re-register it.
    $installed = Get-Installed $chosen
    $newer = "$([int]$chosen.version.Split('.')[0] + 1).0.0"
    Set-ItemProperty -LiteralPath $installed.Key -Name DisplayVersion -Value $newer
    Remove-Item -LiteralPath $installed.App
    Invoke-Installer $installer "/S /PLUGINS=$($chosen.slug)"
    if ((Test-Path -LiteralPath $installed.App) -or (Get-ItemProperty $installed.Key).DisplayVersion -ne $newer) {
        throw "The bundle replaced $($chosen.name) $newer with its older $($chosen.version)"
    }
    Invoke-Installer $installed.Uninstaller '/S'
    if (!(Test-Gone $chosen)) { throw "The uninstaller left $($chosen.name) behind" }
}

$first = $products[0]
$env:PRODUCT = $first.slug
$env:NAME = $first.name
$env:VERSION = $first.version
$env:PAYLOAD = Join-Path $env:PAYLOADS $first.slug
# What the first product's release built, not what this checkout would.
$env:PLUGIN_LIST = [IO.Path]::GetTempFileName()
python factory/release/bundle.py product-plugins $Manifest $first.slug | Set-Content -LiteralPath $env:PLUGIN_LIST
if ($LASTEXITCODE) { throw "bundle.py product-plugins $($first.slug) failed" }
& "$PSScriptRoot/windows-test.ps1"
if (!(Test-Gone $first)) { throw "The uninstaller left $($first.name) behind" }

$rest = @($products | Select-Object -Skip 1)
try {
    foreach ($product in $rest) {
        $installed = Get-Installed $product
        foreach ($file in $installed.PEs + @($installed.App, $installed.Uninstaller)) {
            if ((Test-Signature $file) -ne $publisher) { throw "Publisher mismatch: $file" }
        }
        foreach ($aax in $installed.Aax) {
            $name = Split-Path -Leaf $aax
            python factory/release/aax_payload.py compare "$env:PAYLOADS/$($product.slug)/AAX/$name" $aax
            if ($LASTEXITCODE) { throw "Installed AAX differs: $aax" }
        }
        $registration = Get-ItemProperty $installed.Key
        if ($registration.Publisher -ne $bundle.publisher -or $registration.DisplayVersion -ne $product.version -or $registration.URLInfoAbout -ne $bundle.website) {
            throw "The Installed apps entry of $($product.name) does not match the bundle"
        }
        foreach ($plugin in $installed.Plugins) {
            python factory/release/verify_product.py $product.slug $plugin --version $product.version
            if ($LASTEXITCODE) { throw "Installed VST3 identity changed: $plugin" }
        }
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
