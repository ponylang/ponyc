## Fix timers with an interval firing too often

`Timers` works with times that are rounded to about a millisecond. It rounded the interval of a `Timer` down as well, and that error added up. A timer with an interval of 2 milliseconds fired almost twice as often as it should, one with 10 milliseconds 6% too often, and one with a second about one time too many every 24 minutes. With an interval of less than a millisecond, the opposite happened, and `count` was too low.

A single expiration is still rounded, but the interval isn't. Over time, the sum of `count` is now the number of intervals that have passed. If the interval is less than about a millisecond, `count` is often more than 1.
