## Fix ProcessMonitor dropping stdout reads shorter than expect

After calling `ProcessMonitor.expect(qty)`, any stdout read that returned fewer than `qty` bytes was discarded instead of held until `qty` bytes arrived.

`ProcessMonitor` now buffers partial stdout reads until `qty` bytes are available and delivers `qty`-byte chunks to `ProcessNotify.stdout`. `ProcessMonitor` preserves buffered stdout data across interleaved stderr output, and lowering `expect` (or setting it to `0`) delivers buffered bytes that satisfy the new size.
