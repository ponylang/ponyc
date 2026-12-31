## Keep failures when PonyTest cannot replay a saved input

If you added a random draw to a stateful property, PonyTest could tell you that a saved input still failed even though the step used a value missing from the file. If a step returned `StepReject`, PonyTest could report both a skip and a failure.

PonyTest now stops replay when a step rejects the input or needs a choice that is missing or has the wrong type. If a check failed, PonyTest reports the failure during incomplete replay and keeps the file. Otherwise it skips the input. It drops pending actions but keeps the log and the property timeout. It cannot undo a draw or other effects of the step.

During shrinking, PonyTest keeps the last failure it could replay. The shrinker no longer gets stuck when two floating-point values are adjacent.

Targeted generation now saves choices in the order the property drew them. This fixes replay when a new branch draws a fresh value before using another saved choice.
