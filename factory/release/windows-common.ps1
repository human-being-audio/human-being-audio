# The helpers windows-test.ps1 and windows-bundle-test.ps1 share: each dot-sources this file.

# The signer of a file with a trusted, timestamped Authenticode signature; any other file throws.
function Test-Signature($path) {
    $signature = Get-AuthenticodeSignature -LiteralPath $path
    if ($signature.Status -ne 'Valid' -or !$signature.TimeStamperCertificate) {
        throw "Missing trusted, timestamped Authenticode signature: $path"
    }
    return $signature.SignerCertificate.Subject
}

# Runs an installer or uninstaller to the end; a non-zero exit code throws.
function Invoke-Installer($file, $arguments) {
    $process = Start-Process -FilePath $file -ArgumentList $arguments -Wait -PassThru
    if ($process.ExitCode) { throw "$file $arguments returned $($process.ExitCode)" }
}
