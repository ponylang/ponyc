## Show the commands when a stateful PonyTest assertion fails

If a step called `h.fail()` and returned a command, PonyTest could leave the sample blank in the failure report. If PonyTest saved the input, replaying it showed the command.

PonyTest now shows the seed and commands in the first report. This also works when an action fails or the property calls `complete(false)` in async mode.
