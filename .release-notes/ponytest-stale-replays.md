## Keep saved PonyTest inputs when a later replay fails

If one saved input went stale, PonyTest deleted every saved input for that property. It could still report a failure on the second input, then pass on the next run because it had deleted the input that failed.

PonyTest now skips stale inputs and keeps the entire set if any replay fails. It clears the saved inputs only after all replays finish without a failure. This applies to both ordinary and stateful properties.
