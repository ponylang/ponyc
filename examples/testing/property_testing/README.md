# property_testing

A program showing example property-based tests using the PonyTest package.

The `list/reverse` property checks that reversing a list twice gives back the original list. The registration in `main.pony` uses `fixed_inputs` to check an empty list, a single element and a list with a repeated value on every run. PonyTest then runs the full set of random samples.

## How to compile

With a minimal Pony installation, in the same directory as this README file, run `ponyc`. You should see content building the necessary packages, which ends with:

```console
...
Generating
 Reachability
 Selector painting
 Data prototypes
 Data types
 Function prototypes
 Functions
 Descriptors
Optimising
Writing ./property_testing.o
Linking ./property_testing
```

## How to Run

Once `property_testing` has been compiled, in the same directory as this README file, run `./property_testing`. You should see a PonyTest runner output showing the tests run and their results.

```console
1 test started, 0 complete: list/reverse/one started
...
---- Passed: list/reverse
---- Passed: list/reverse/one
---- Passed: list/properties
---- Passed: custom_class/flat_map
---- Passed: custom_class/map
---- Passed: custom_class/custom_generator
---- Passed: async/tcp_sender
---- Passed: async/round_trip
---- Passed: collections/operation_on_random_collection_elements
---- Passed: health_check/narrow_filter
**** FAILED: multi_failure/two_bugs
...
----
---- 11 tests ran.
---- Passed: 10
**** FAILED: 1 test, listed below:
**** FAILED: multi_failure/two_bugs
```

The `async/round_trip` property sends two to six decimal strings to an actor. It calls `expect_action("round trip")` once per string. The actor checks that each string gives back the original number. The sample waits for one `complete_action("round trip")` per string before it can pass.

The `multi_failure/two_bugs` test deliberately fails — it demonstrates
multi-failure mode, where sampling continues after a failure to find
additional distinct bugs in a single run.

Run `health_check/narrow_filter` with `--verbose` to see health check
warnings about filter discard rate and slow samples.
