param(
  [string]$Directory,
  [string[]]$File
)

$ErrorActionPreference = "Stop"

$signTool = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin" `
  -Recurse -Filter signtool.exe -ErrorAction SilentlyContinue |
  Where-Object { $_.FullName -match '\\x64\\signtool\.exe$' } |
  Sort-Object FullName -Descending |
  Select-Object -First 1
if (!$signTool) {
  throw "signtool.exe was not found in the Windows SDK."
}

$pfx = (Resolve-Path (Join-Path $PSScriptRoot "..\..\..\..\.github\signing\windows\crossdesk-custom.pfx")).Path
$cer = (Resolve-Path (Join-Path $PSScriptRoot "..\..\..\..\.github\signing\windows\crossdesk-custom.cer")).Path
$password = "37d5ebf2e5cec4252bfebe01cd106e96"

# The certificate is self-signed, so trust it in the ephemeral runner before
# verifying the Authenticode policy. Client machines need the same certificate
# imported manually to avoid the unknown-publisher prompt.
$certificate = [System.Security.Cryptography.X509Certificates.X509Certificate2]::new($cer)
if (!(Get-ChildItem Cert:\LocalMachine\Root | Where-Object Thumbprint -eq $certificate.Thumbprint)) {
  Import-Certificate -FilePath $cer -CertStoreLocation Cert:\LocalMachine\Root | Out-Null
}

$targets = @()
if ($Directory) {
  $targets += Get-ChildItem -Path $Directory -Filter *.exe -File | ForEach-Object FullName
}
if ($File) {
  foreach ($item in $File) {
    $targets += (Resolve-Path $item).Path
  }
}
if (!$targets.Count) {
  throw "No files were provided for signing."
}

foreach ($target in $targets) {
  & $signTool.FullName sign /fd SHA256 /f $pfx /p $password `
    /tr http://timestamp.digicert.com /td SHA256 $target
  if ($LASTEXITCODE -ne 0) {
    throw "Signing failed: $target"
  }
  & $signTool.FullName verify /pa /v $target
  if ($LASTEXITCODE -ne 0) {
    throw "Signature verification failed: $target"
  }
}

Write-Host "Signed $($targets.Count) file(s) with the fixed CrossDesk Custom certificate."
