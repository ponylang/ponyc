## Keep rejected PonyTest samples separate from retries

A stateful property could call `complete(true)` and then return `StepReject`. PonyTest could use that completion to pass the next sample while it still had work to do. A rejected sample could also make the next sample fail or time out.

When a step returns `StepReject` during generation, PonyTest now discards the results of the entire sample, including assertions from earlier steps, pending actions, coverage and target scores. To report a failed step, return `StepFail`.

PonyTest keeps the log and the property timeout. If a rejected step calls `long_test`, PonyTest now processes that request before it starts the next sample. A slow retry can now time out.
