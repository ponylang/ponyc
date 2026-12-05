## Fix sending a union of tuples to a behaviour that takes a tuple

ponyc failed with "Module verification failed: Invalid operand types for ICmp instruction" when a program sent a value whose type is a union of tuples to a behaviour whose parameter is a tuple. The same happened when such a value was an element of a tuple argument. These programs now compile and run.

```pony
primitive Make
  fun apply(): ((U8, String val) | (U8, Array[U8] val)) =>
    (1, "a")

actor Receiver
  be take(t: (U8, Any val)) => None

actor Main
  new create(env: Env) =>
    Receiver.take(Make())
```
