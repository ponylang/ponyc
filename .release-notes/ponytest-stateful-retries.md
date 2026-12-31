## Keep rejected PonyTest samples separate from retries

A stateful property could call `complete(true)` and then return `StepReject`. PonyTest could use that completion to pass the next sample while it still had work to do. A rejected sample could also make the next sample fail or time out.

If a check fails before a step returns `StepReject` during generation, PonyTest reports the failure on that attempt and stops. This includes failed assertions and invariants from earlier steps. In async mode, it also includes failed actions and calls to `complete(false)`. PonyTest skips shrinking and saving the rejected sample.

Otherwise, each retry starts without actions, completions, coverage or target scores from the rejected sample.

PonyTest keeps the log and the property timeout. If a rejected step calls `long_test`, PonyTest now processes that request before it starts the next sample. A slow retry can now time out.
