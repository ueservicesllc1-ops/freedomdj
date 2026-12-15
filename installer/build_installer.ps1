param(
  [string]$PfxPath = "d:\freedomdj\installer\cert\FreedomLabs_CodeSign.pfx",
  [string]$PfxPassword = "FreedomLabs2027!"
)
$ErrorActionPreference = 'Stop'

$root = 'd:\freedomdj'
$dist = Join-Path $root 'dist'
$seed = Join-Path $dist 'seed'
$certDir = Join-Path $root 'installer\cert'
$outDir = Join-Path $root 'installer\output'
New-Item -ItemType Directory -Force -Path $dist, $seed, $certDir, $outDir | Out-Null

# 1. Stage binaries, DLLs, web UI, backgrounds, and portable seed JSONs
Write-Host "Staging dist\ ..."
Copy-Item "$root\build\src\ui_web\Release\freedomdj_pro.exe" $dist -Force
Copy-Item "$root\build\src\ui_web\Release\*.dll" $dist -Force
if (Test-Path "$dist\web") { Remove-Item "$dist\web" -Recurse -Force }
Copy-Item "$root\web" "$dist\web" -Recurse -Force
if (Test-Path "$dist\backgrounds") { Remove-Item "$dist\backgrounds" -Recurse -Force }
Copy-Item "$root\backgrounds" "$dist\backgrounds" -Recurse -Force
if (Test-Path "$dist\bibles") { Remove-Item "$dist\bibles" -Recurse -Force }
if (Test-Path "$root\bibles") { Copy-Item "$root\bibles" "$dist\bibles" -Recurse -Force }

Copy-Item "$root\freedomdj_songs.json" "$seed\freedomdj_songs.json" -Force
# Rewrite background collection paths to portable relative paths (backgrounds\...)
$bgJson = Get-Content "$root\freedomdj_bg_collections.json" -Raw
$bgPortable = $bgJson -replace 'd:\\\\freedomdj\\\\backgrounds\\\\', 'backgrounds\\'
[System.IO.File]::WriteAllText("$seed\freedomdj_bg_collections.json", $bgPortable, [System.Text.UTF8Encoding]::new($false))

# 2. Ensure Freedom Labs Code Signing Certificate exists
$signtool = 'C:\Program Files (x86)\Windows Kits\10\bin\10.0.26100.0\x64\signtool.exe'
if (-not (Test-Path $PfxPath)) {
  Write-Host "Creating Freedom Labs Code Signing Certificate..."
  $cert = New-SelfSignedCertificate -Type CodeSigningCert `
    -Subject "CN=Freedom Labs, O=Freedom Labs, OU=Freedom DJ Pro" `
    -FriendlyName "Freedom Labs Code Signing 2027" `
    -CertStoreLocation "Cert:\CurrentUser\My" `
    -NotAfter (Get-Date).AddYears(5) `
    -KeyAlgorithm RSA -KeyLength 2048 -HashAlgorithm SHA256
  $secPwd = ConvertTo-SecureString -String $PfxPassword -Force -AsPlainText
  Export-PfxCertificate -Cert $cert -FilePath $PfxPath -Password $secPwd | Out-Null
  Export-Certificate -Cert $cert -FilePath (Join-Path $certDir 'FreedomLabs_CodeSign.cer') | Out-Null
  Write-Host "Created $PfxPath and public FreedomLabs_CodeSign.cer"
}

function Sign-Binary([string]$file) {
  Write-Host "Signing $file ..."
  & $signtool sign /fd SHA256 /f $PfxPath /p $PfxPassword /tr http://timestamp.digicert.com /td SHA256 /d "Freedom Studios" /du "https://github.com/ueservicesllc1-ops/freedomdj" $file
  if ($LASTEXITCODE -ne 0) {
    # Fallback without online timestamp if offline
    & $signtool sign /fd SHA256 /f $PfxPath /p $PfxPassword /d "Freedom Studios" $file
  }
}

# 3. Sign freedomdj_pro.exe BEFORE Inno Setup packages it
Sign-Binary "$dist\freedomdj_pro.exe"

# 4. Build Windows Installer with Inno Setup 6
$iscc = "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe"
Write-Host "Compiling installer with Inno Setup 6..."
& $iscc "$root\installer\freedomdj.iss"
if ($LASTEXITCODE -ne 0) { throw "ISCC failed" }

# 5. Sign the final Windows Installer
$setupExe = "$outDir\FreedomStudios_Setup_v1.1.0.exe"
Sign-Binary $setupExe

$sig = Get-AuthenticodeSignature $setupExe
Write-Host "========================================"
Write-Host "INSTALLER READY: $setupExe"
Write-Host "Size: $([math]::Round((Get-Item $setupExe).Length / 1MB, 2)) MB"
Write-Host "Signer: $($sig.SignerCertificate.Subject)"
Write-Host "Status: $($sig.Status)"
Write-Host "========================================"
