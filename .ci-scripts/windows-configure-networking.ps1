$ErrorActionPreference = 'Stop'

# netsh updates the live TCP dynamic port range without a reboot.
# Tcpip\Parameters registry keys (TcpTimedWaitDelay, MaxUserPort) apply only
# after a reboot, so Windows keeps its default 120s TIME_WAIT. Starting at
# 10000 leaves lower registered ports free (ports 10000-65534).
foreach ($family in @('ipv4', 'ipv6')) {
  & netsh int $family set dynamicport tcp start=10000 num=55535
  if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
  }
  & netsh int $family show dynamicport tcp
  if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
  }
}
