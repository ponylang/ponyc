## Count each expected action in a PonyTest property

A property could register two actions with the same name and pass after only one finished. PonyTest now counts each call to `PropertyHelper.expect_action`, as it already does for unit tests.

```pony
h.long_test(5_000_000_000)
h.expect_action("reply")
h.expect_action("reply")
h.complete_action("reply")
```

This sample now waits for a second `h.complete_action("reply")`. If several actions with the same name are still pending when the test times out, the report includes the count.

PonyTest matches actions by name. Use distinct names if you need to tell which callback finished. Call `h.complete(true)` to finish the sample without waiting for pending actions.
