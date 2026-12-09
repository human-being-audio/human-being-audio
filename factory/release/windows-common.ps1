# Helpers for the Windows installer tests, which dot-source this file.

# The signer of a file with a trusted, timestamped Authenticode signature; any other file throws.
function Test-Signature($path) {
    $signature = Get-AuthenticodeSignature -LiteralPath $path
    if ($signature.Status -ne 'Valid' -or !$signature.TimeStamperCertificate) {
        throw "Missing trusted, timestamped Authenticode signature: $path"
    }
    return $signature.SignerCertificate.Subject
}

# Throws when a binary imports the Visual C++ runtime, which hba_product_setup (cmake/StudioProject.cmake) links
# statically so that nothing needs the Visual C++ Redistributable. Reads the imports with Visual Studio's dumpbin.
function Test-StaticRuntime($path) {
    if (!$script:DumpbinPath) {
        $vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
        $tools = (Get-Content -LiteralPath "$vs\VC\Auxiliary\Build\Microsoft.VCToolsVersion.default.txt").Trim()
        $candidate = "$vs\VC\Tools\MSVC\$tools\bin\HostX64\x64\dumpbin.exe"
        if (!(Test-Path -LiteralPath $candidate)) { throw "Visual Studio has no $candidate to read the imports with" }
        $script:DumpbinPath = $candidate
    }
    $listed = & $script:DumpbinPath /nologo /dependents $path
    if ($LASTEXITCODE) { throw "dumpbin /dependents returned $LASTEXITCODE for $path" }
    $imports = @($listed | ForEach-Object { if ($_ -match '^\s+(\S+\.dll)\s*$') { $Matches[1] } })
    if (!$imports) { throw "dumpbin listed no imports for $path" }
    $runtime = @($imports | Where-Object { $_ -match '^(vcruntime|msvcp|concrt|vcomp|vccorlib)' })
    if ($runtime) { throw "$path imports the Visual C++ runtime ($($runtime -join ', ')): link it statically" }
}

# Runs an installer or uninstaller to the end; a non-zero exit code throws.
function Invoke-Installer($file, $arguments) {
    $process = Start-Process -FilePath $file -ArgumentList $arguments -Wait -PassThru
    if ($process.ExitCode) { throw "$file $arguments returned $($process.ExitCode)" }
}
