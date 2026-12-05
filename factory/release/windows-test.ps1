$ErrorActionPreference = 'Stop'
$installer = (Resolve-Path "dist/$env:WINDOWS_FILE").Path
# Each of the product's plug-ins (release.py plugins): its own, then its companions, which have no app.
$plugins = @(python factory/release/release.py plugins $env:PRODUCT | ForEach-Object {
    $name = ($_ -split "`t")[1]
    $plugin = "$env:CommonProgramFiles\VST3\$name.vst3"
    [pscustomobject]@{ Plugin = $plugin; PE = "$plugin\Contents\x86_64-win\$name.vst3" }
})
if ($LASTEXITCODE -or !$plugins) { throw "release.py plugins $env:PRODUCT failed" }
$app = Join-Path $env:ProgramFiles "$env:PUBLISHER\$env:NAME\$env:NAME.exe"
. "$PSScriptRoot/windows-common.ps1"
$publisher = Test-Signature $installer
$uninstaller = Join-Path (Split-Path $app) 'Uninstall.exe'
Invoke-Installer $installer '/S'
try {
    foreach ($file in @($plugins.PE) + @($app, $uninstaller)) {
        if ((Test-Signature $file) -ne $publisher) { throw "Publisher mismatch: $file" }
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
        while (!$standalone.HasExited -and !$standalone.MainWindowHandle -and [DateTime]::UtcNow -lt $limit) {
            Start-Sleep -Milliseconds 100
            $standalone.Refresh()
        }
        if ($standalone.HasExited -or !$standalone.MainWindowHandle) { throw 'Standalone did not open its window' }
        python factory/release/verify_windows_editor.py $standalone.MainWindowHandle
        if ($LASTEXITCODE) { throw 'The instrument covered the standalone controls' }
    } finally {
        if (!$standalone.HasExited) { $standalone.Kill(); $standalone.WaitForExit() }
    }
    foreach ($plugin in $plugins.Plugin) {
        python factory/release/verify_product.py $env:PRODUCT $plugin --version $env:VERSION
        if ($LASTEXITCODE) { throw "Installed VST3 identity changed: $plugin" }
        & "$env:ProgramFiles\Git\bin\bash.exe" factory/release/pluginval.sh "$plugin"
        if ($LASTEXITCODE) { throw "pluginval returned $LASTEXITCODE for $plugin" }
    }
    # A host may return zero even when Windows recorded an exception while unloading the VST3.
    $filter = @{ LogName = 'Application'; ProviderName = 'Application Error'; Id = 1000; StartTime = $validationStarted }
    try {
        $faults = Get-WinEvent -FilterHashtable $filter -ErrorAction Stop |
            Where-Object { $_.Properties[0].Value -in @('pluginval.exe', [IO.Path]::GetFileName($app)) }
    } catch {
        if ($_.FullyQualifiedErrorId -notlike 'NoMatchingEventsFound,*') { throw }
        $faults = @()
    }
    if ($faults) { throw "Windows recorded a validation crash: $($faults.Message -join [Environment]::NewLine)" }
} finally {
    Invoke-Installer $uninstaller '/S'
}
foreach ($file in @($plugins.PE) + @($app)) {
    if (Test-Path -LiteralPath $file) { throw "Uninstall left $file behind" }
}
