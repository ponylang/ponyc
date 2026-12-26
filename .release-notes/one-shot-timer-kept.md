## Fix `Timers` keeping timers that have finished

If a `Timer` had no interval and its notifier returned `true`, which is the default, `Timers` often kept it after it fired. The timer and its notifier stayed in memory until you cancelled the timer or disposed of the `Timers` actor. A program that kept using one `Timers` actor for such timers used more and more memory. A late call to `Timers.cancel` also still called `cancel` on the notifier of a timer that had finished. And because `Timers` still had timers, it could keep a program from exiting for a while after you cancelled the last one.

`Timers` now drops a timer without an interval as soon as it has fired.
