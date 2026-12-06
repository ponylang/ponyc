## Reject out-of-range runtime options set through RuntimeOptions

Several runtime options set in `@runtime_override_defaults` were accepted outside the range the command line allows, and the runtime adjusted them where it used them. A program with one of these values now prints the same message the command line gives, without the leading `--`, and exits with code 255 before `Main` runs:

- `ponysuspendthreshold` above 1000 was treated as 1000. Now: "ponysuspendthreshold can't be more than 1000". 0 is still accepted; it is the value when the field isn't set, and it means the default of 1 ms.
- `ponycdinterval` outside 10 to 1000 was moved into that range. Now: "ponycdinterval can't be less than 10" or "ponycdinterval can't be more than 1000".
- `ponygcfactor` below 1.0 was treated as 1.0. NaN or infinity left the next collection threshold undefined, and on x86-64 an actor stopped collecting garbage after its first collection. Now: "ponygcfactor must be a finite number of at least 1.0".
- `ponyprintstatsinterval` of 0 printed scheduler stats continuously, with no delay between prints, in a build with runtime stats. Now: "ponyprintstatsinterval can't be less than 1 second".
- `ponytracingflightrecorderbuffer` of 0 was treated as 1. Now: "ponytracingflightrecorderbuffer can't be less than 1".

To keep the old behavior, set the value the runtime used to substitute:

```pony
// Before: started with a cycle detection interval of 1000 ms
fun @runtime_override_defaults(rto: RuntimeOptions) =>
  rto.ponycdinterval = 5000

// After
fun @runtime_override_defaults(rto: RuntimeOptions) =>
  rto.ponycdinterval = 1000
```
