$ErrorActionPreference = "Stop"

$version = "4.3.5"

# LibreSSL does not publish checksums for Windows zips.
$packages = @{
  X64 = @{
    ZipArch = "x64"
    Sha256 = "9f81a99a62977b363ef90eceaec4528aa073a40389405bbf317bf0c2f798b94c"
  }
  Arm64 = @{
    ZipArch = "ARM64"
    Sha256 = "19d42a4518a1527b61a38eb8e0a3c37e35d780efabf1a652f218cddfd821c221"
  }
}

$arch = [System.Runtime.InteropServices.RuntimeInformation]::OSArchitecture.ToString()
if (-not $packages.ContainsKey($arch)) {
  throw "Unsupported architecture: $arch"
}

$pkg = $packages[$arch]
$zipName = "libressl_v${version}_windows_$($pkg.ZipArch).zip"
$url = "https://github.com/libressl/portable/releases/download/v${version}/${zipName}"
$expectedSha256 = $pkg.Sha256

$installDir = "C:\libressl"
$tempZip = Join-Path $env:TEMP ("{0}.{1}.zip" -f [System.IO.Path]::GetFileNameWithoutExtension($zipName), [guid]::NewGuid().ToString("N"))

$maxAttempts = 5
$delaySeconds = 2

# Retry in a loop instead of using -MaximumRetryCount because that flag does
# not retry non-standard CDN errors (such as HTTP 618) or SHA256 mismatches.
for ($attempt = 1; $attempt -le $maxAttempts; $attempt++) {
  Remove-Item -LiteralPath $tempZip -Force -ErrorAction SilentlyContinue
  try {
    Invoke-WebRequest -Uri $url -OutFile $tempZip -TimeoutSec 120 -ErrorAction Stop
    $actualSha256 = (Get-FileHash -LiteralPath $tempZip -Algorithm SHA256 -ErrorAction Stop).Hash
    if ($actualSha256 -ine $expectedSha256) {
      throw "SHA256 mismatch for ${zipName}: expected $expectedSha256, got $actualSha256"
    }
    break
  } catch {
    Remove-Item -LiteralPath $tempZip -Force -ErrorAction SilentlyContinue
    $messages = [System.Collections.Generic.List[string]]::new()
    for ($ex = $_.Exception; $null -ne $ex; $ex = $ex.InnerException) {
      if (-not [string]::IsNullOrWhiteSpace($ex.Message)) {
        $messages.Add($ex.Message)
      }
    }
    $errDetail = $messages -join " -> "
    if ($attempt -eq $maxAttempts) {
      throw [System.Exception]::new("Failed to download and verify $url after $maxAttempts attempts: $errDetail", $_.Exception)
    }
    Write-Warning "Attempt $attempt/$maxAttempts failed for ${url}: ${errDetail}. Retrying in ${delaySeconds}s."
    Start-Sleep -Seconds $delaySeconds
    $delaySeconds *= 2
  }
}

try {
  Remove-Item -LiteralPath $installDir -Recurse -Force -ErrorAction SilentlyContinue
  Expand-Archive -Force -LiteralPath $tempZip -DestinationPath $installDir
} finally {
  Remove-Item -LiteralPath $tempZip -Force -ErrorAction SilentlyContinue
}

Add-Content -LiteralPath $env:GITHUB_ENV -Value "LIB=$installDir\lib;$env:LIB"
Add-Content -LiteralPath $env:GITHUB_ENV -Value "OPENSSL_ROOT_DIR=$installDir"
