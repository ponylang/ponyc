## Fix `Timer.abs` never firing for some times in the past

A timer that you create with `Timer.abs` for a time in the past fires at once. But if that time was before the computer started, the timer usually never fired. On some systems, time that the computer spent asleep counts as time before the start. A program that stored a deadline and set a timer for it after a reboot could miss the deadline.

These timers now fire at once too.

Times very far in the future had the opposite problem. A timer with an expiration of `U64.max_value()` nanoseconds fired at once, and a `Timer.abs` for a time centuries away could fire at once or much too early. Both now wait. The longest that a timer can wait is about 292 years after the computer started, and a later time is taken for that one.
