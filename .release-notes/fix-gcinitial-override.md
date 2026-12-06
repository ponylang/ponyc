## Reject an out-of-range ponygcinitial set through RuntimeOptions

`--ponygcinitial` on the command line already rejected an exponent at least the machine's pointer width in bits, but the same value set in `@runtime_override_defaults` was accepted. The program then ran with an undefined initial garbage collection threshold. On x86-64, `rto.ponygcinitial = 64` gave a 1-byte threshold, so an actor that had allocated any memory ran garbage collection at every opportunity instead of deferring it. Such a value is now rejected at startup with "ponygcinitial is too large".
