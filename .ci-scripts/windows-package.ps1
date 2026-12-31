param(
  [Parameter(Mandatory)][string]$Root,
  [Parameter(Mandatory)][string]$DestinationPath
)

$ErrorActionPreference = "Stop"

# A wildcard would let an incomplete installation pass without an error.
$paths = @(
  "$Root\bin"
  "$Root\include"
  "$Root\lib"
  "$Root\packages"
  "$Root\LICENSE"
  "$Root\licenses"
)
Compress-Archive -Path $paths -DestinationPath $DestinationPath -Force
