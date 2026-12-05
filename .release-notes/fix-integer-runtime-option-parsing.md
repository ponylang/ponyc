## Fix integer runtime options accepting malformed values

The integer runtime options, such as `--ponymaxthreads`, `--ponyminthreads`, and `--ponygcinitial`, ignored trailing characters and read a value that wasn't a number as 0. `--ponymaxthreads=4x` ran with 4 threads, and `--ponyminthreads=abc` ran with 0. A value above 2147483647 was read as a different number, depending on the platform.

The runtime now rejects malformed values. For a value that isn't a whole number, it prints "must be a whole number" and exits. For a value larger than the option's type holds, it prints "is too large" and exits. Values below an option's minimum get the same messages as before. Values above 2147483647 that fit the option's type are now read exactly.

`--ponytracingflightrecorderbuffer`, and `ponytracingflightrecorderbuffer` in `runtime_override_defaults`, now have an upper limit of 2^60 events on 64-bit and 2^29 on 32-bit. A larger size is rejected with "is too large". Before, in flight recorder mode, such a size could overflow the calculation of the buffer's size, and the flight recorder then wrote past the end of the buffer.

An error for `--ponytracingflightrecorderbuffer` named the wrong option: `--ponytracingflightrecorderbuffer=0` reported "--ponytracingmode can't be less than 1". Errors now name the option that was given.
