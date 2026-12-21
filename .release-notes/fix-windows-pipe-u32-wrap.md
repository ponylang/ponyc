## Fix `ProcessMonitor` pipe reads and writes of 4 GiB or more on Windows

On 64-bit Windows, the pipes behind `ProcessMonitor` cut byte counts down to 32 bits without clamping them. If a pending read or write was an exact multiple of 4 GiB, the count wrapped to 0. A read of 0 bytes looked like end of output and closed the child's stdout. A write of 0 bytes made no progress and kept retrying. For example, `ProcessMonitor.expect(1 << 32)` with the default notifier could trigger the read case. The counts are now clamped before they are cut down.
