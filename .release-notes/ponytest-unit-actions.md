## Wait for pending unit actions after PonyTest properties pass

A unit test could register an action with `TestHelper.expect_action` and pass without completing it. This happened when all its properties passed. It could also happen when `UnitTest.apply` completed one action and registered another before returning.

When you call `TestHelper.long_test`, PonyTest now waits for all expected unit actions and registered properties before it reports automatic success. In a callback, register the next action before you complete the last pending action. Otherwise the test can finish before PonyTest receives the new expectation.

Call `TestHelper.complete(true)` to stop waiting for unit actions. PonyTest ignores later calls to `TestHelper.expect_action`. All registered properties must still pass before the test can pass. A timeout report lists only the actions still pending.
