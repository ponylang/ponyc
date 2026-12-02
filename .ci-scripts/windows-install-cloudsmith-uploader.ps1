$ErrorActionPreference = "Stop"

$version = "0.3.0"

# SHA-512 digests from the ponylang/cloudsmith-uploader release .sha512 assets.
$packages = @{
  X64 = @{
    Triple = "x86-64-pc-windows-msvc"
    Sha512 = "33c8177b845ea00f5595bf1fcf54da09ccc31c883a9777f5c3ad3b38740b7700c1517f14906d07a71b2c73265e3c5e0692f5801cd0cb83f036277244dda2f88a"
  }
  Arm64 = @{
    Triple = "arm64-pc-windows-msvc"
    Sha512 = "16207ce2468556ac9f1e70b2eabcdc3e76ae5f4ef99b9bdef903fe934a4f3ebac9deff2d6f21d67b5480df4eca1b27524bd3cba8abd7386ca9a48d158541d963"
  }
}

$arch = [System.Runtime.InteropServices.RuntimeInformation]::OSArchitecture.ToString()
if (-not $packages.ContainsKey($arch)) {
  throw "Unsupported architecture: $arch"
}

$pkg = $packages[$arch]
$zipName = "cloudsmith-uploader-$($pkg.Triple).zip"
$url = "https://github.com/ponylang/cloudsmith-uploader/releases/download/${version}/${zipName}"
$expectedSha512 = $pkg.Sha512

$installDir = "C:\cloudsmith-uploader"
$tempZip = Join-Path $env:TEMP ("{0}.{1}.zip" -f [System.IO.Path]::GetFileNameWithoutExtension($zipName), [guid]::NewGuid().ToString("N"))

$maxAttempts = 5
$delaySeconds = 2

# Retry in a loop instead of using -MaximumRetryCount so non-standard CDN
# errors and SHA-512 mismatches are retried with backoff.
for ($attempt = 1; $attempt -le $maxAttempts; $attempt++) {
  Remove-Item -LiteralPath $tempZip -Force -ErrorAction SilentlyContinue
  try {
    Invoke-WebRequest -Uri $url -OutFile $tempZip -TimeoutSec 120 -ErrorAction Stop
    $actualSha512 = (Get-FileHash -LiteralPath $tempZip -Algorithm SHA512 -ErrorAction Stop).Hash
    if ($actualSha512 -ine $expectedSha512) {
      throw "SHA512 mismatch for ${zipName}: expected $expectedSha512, got $actualSha512"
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

$stagingDir = "${installDir}.staging.$([guid]::NewGuid().ToString('N'))"
try {
  Expand-Archive -Force -LiteralPath $tempZip -DestinationPath $stagingDir
  $stagedBin = Join-Path $stagingDir "bin\cloudsmith-uploader.exe"
  if (-not (Test-Path -LiteralPath $stagedBin -PathType Leaf)) {
    throw "Expected binary not found after extraction: $stagedBin"
  }
  if (Test-Path -LiteralPath $installDir) {
    Remove-Item -LiteralPath $installDir -Recurse -Force -ErrorAction Stop
  }
  Move-Item -LiteralPath $stagingDir -Destination $installDir -ErrorAction Stop
} finally {
  Remove-Item -LiteralPath $tempZip -Force -ErrorAction SilentlyContinue
  Remove-Item -LiteralPath $stagingDir -Recurse -Force -ErrorAction SilentlyContinue
}

Add-Content -LiteralPath $env:GITHUB_PATH -Value (Join-Path $installDir "bin")
