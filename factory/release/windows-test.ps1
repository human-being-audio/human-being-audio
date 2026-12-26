$ErrorActionPreference = 'Stop'
$installer = (Resolve-Path "dist/$env:WINDOWS_FILE").Path
# The product's plug-in (release.py plugins, or for a bundle the PLUGIN_LIST its release built).
if ($env:PLUGIN_LIST) {
    $rows = @(Get-Content -LiteralPath $env:PLUGIN_LIST)
} else {
    $rows = @(python factory/release/release.py plugins $env:PRODUCT)
    if ($LASTEXITCODE) { throw "release.py plugins $env:PRODUCT failed" }
}
$plugins = @($rows | ForEach-Object {
    $name, $formats = ($_ -split "`t")[1, 3]
    $plugin = "$env:CommonProgramFiles\VST3\$name.vst3"
    $clap = if (",$formats," -like '*,CLAP,*') { "$env:CommonProgramFiles\CLAP\$name.clap" } else { $null }
    $aax = if (",$formats," -like '*,AAX,*') { "$env:CommonProgramFiles\Avid\Audio\Plug-Ins\$name.aaxplugin" } else { $null }
    [pscustomobject]@{ Plugin = $plugin; PE = "$plugin\Contents\x86_64-win\$name.vst3"; Clap = $clap; Aax = $aax; Name = $name }
})
if (!$plugins) { throw "$env:PRODUCT lists no plug-ins" }
$claps = @($plugins | Where-Object { $_.Clap } | ForEach-Object { $_.Clap })
$aaxBundles = @($plugins | Where-Object Aax)
$app = Join-Path $env:ProgramFiles "$env:PUBLISHER\$env:NAME\$env:NAME.exe"
. "$PSScriptRoot/windows-common.ps1"
$publisher = Test-Signature $installer
$uninstaller = Join-Path (Split-Path $app) 'Uninstall.exe'
# A bundle deleted by hand leaves its receipt, which must stop neither the install nor the uninstall below.
foreach ($plugin in $aaxBundles) { New-Item -Force -Path "$($plugin.Aax).hba-installed" -Value 'stale' | Out-Null }
Invoke-Installer $installer '/S'
try {
    foreach ($file in @($plugins.PE) + $claps + @($app, $uninstaller)) {
        if ((Test-Signature $file) -ne $publisher) { throw "Publisher mismatch: $file" }
    }
    # A bundle (PLUGIN_LIST) installs each product's published release, which may predate the static runtime.
    if (!$env:PLUGIN_LIST) {
        foreach ($file in @($plugins.PE) + $claps + @($app)) { Test-StaticRuntime $file }
    }
    foreach ($plugin in $aaxBundles) {
        $binary = "$($plugin.Aax)\Contents\x64\$($plugin.Name).aaxplugin"
        if ((Test-Signature $binary) -ne $publisher) { throw "Publisher mismatch: $binary" }
        python factory/release/aax_payload.py compare "$env:PAYLOAD/AAX/$($plugin.Name).aaxplugin" $plugin.Aax
        if ($LASTEXITCODE) { throw "Installed AAX differs: $($plugin.Aax)" }
    }
    $registration = Get-ItemProperty "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\HumanBeingAudio-$env:PRODUCT"
    if ($registration.Publisher -ne $env:PUBLISHER -or $registration.DisplayVersion -ne $env:VERSION -or $registration.URLInfoAbout -ne $env:WEBSITE) {
        throw 'Installed product metadata does not match the studio catalog'
    }
    $validationStarted = Get-Date
    $standalone = Start-Process -FilePath $app -PassThru
    try {
        if (!$standalone.WaitForInputIdle(30000)) { throw 'Standalone did not initialize' }
        $limit = [DateTime]::UtcNow.AddSeconds(30)
        while (!$standalone.HasExited -and ($standalone.MainWindowHandle -eq [IntPtr]::Zero) -and [DateTime]::UtcNow -lt $limit) {
            Start-Sleep -Milliseconds 100
            $standalone.Refresh()
        }
        if ($standalone.HasExited -or ($standalone.MainWindowHandle -eq [IntPtr]::Zero)) { throw 'Standalone did not open its window' }
        if ($env:PRODUCT -eq 'afterbar') {
            & "$PSScriptRoot/afterbar-editor.ps1" $standalone.MainWindowHandle
        } else {
            python factory/release/verify_windows_editor.py $standalone.MainWindowHandle
            if ($LASTEXITCODE) { throw 'Standalone editor validation failed' }
        }
    } finally {
        if (!$standalone.HasExited) { $standalone.Kill(); $standalone.WaitForExit() }
    }
    foreach ($plugin in $plugins.Plugin) {
        python factory/release/verify_product.py $env:PRODUCT $plugin --version $env:VERSION
        if ($LASTEXITCODE) { throw "Installed VST3 identity changed: $plugin" }
        & "$env:ProgramFiles\Git\bin\bash.exe" factory/release/pluginval.sh "$plugin"
        if ($LASTEXITCODE) { throw "pluginval returned $LASTEXITCODE for $plugin" }
    }
    if ($claps) {
        & "$env:ProgramFiles\Git\bin\bash.exe" factory/release/clap-validator.sh @claps
        if ($LASTEXITCODE) { throw "clap-validator returned $LASTEXITCODE for $($claps -join ', ')" }
    }
    # A host may return zero even when Windows recorded an exception while unloading a plug-in.
    $filter = @{ LogName = 'Application'; ProviderName = 'Application Error'; Id = 1000; StartTime = $validationStarted }
    try {
        $faults = Get-WinEvent -FilterHashtable $filter -ErrorAction Stop |
            Where-Object { $_.Properties[0].Value -in @('pluginval.exe', 'clap-validator.exe', [IO.Path]::GetFileName($app)) }
    } catch {
        if ($_.FullyQualifiedErrorId -notlike 'NoMatchingEventsFound,*') { throw }
        $faults = @()
    }
    if ($faults) { throw "Windows recorded a validation crash: $($faults.Message -join [Environment]::NewLine)" }
} finally {
    Invoke-Installer $uninstaller '/S'
}
foreach ($file in @($plugins.PE) + $claps + @($app) + @($aaxBundles | ForEach-Object { $_.Aax; "$($_.Aax).hba-installed" })) {
    if (Test-Path -LiteralPath $file) { throw "Uninstall left $file behind" }
}
# A bundle the studio did not install stays as it is, with a stale receipt beside it or none.
if (!$env:PLUGIN_LIST) {
    foreach ($plugin in $aaxBundles) {
        New-Item -ItemType Directory -Path $plugin.Aax | Out-Null
        Set-Content -LiteralPath "$($plugin.Aax)\foreign.txt" -Value 'foreign'
        foreach ($stale in $false, $true) {
            if ($stale) { Set-Content -LiteralPath "$($plugin.Aax).hba-installed" -Value 'stale' }
            $refused = Start-Process -FilePath $installer -ArgumentList '/S' -Wait -PassThru
            if (!$refused.ExitCode -or (Get-Content -LiteralPath "$($plugin.Aax)\foreign.txt") -ne 'foreign') {
                throw "The installer took over $($plugin.Aax), which it did not install"
            }
        }
        Remove-Item -Recurse -LiteralPath $plugin.Aax, "$($plugin.Aax).hba-installed"
    }
}
