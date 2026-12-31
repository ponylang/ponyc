## Check fixed inputs in PonyTest properties

You can now give PonyTest specific inputs to check on every run. For example, to check both ends of the byte range before running the random samples, register your property with `fixed_inputs`.

```pony
test.property(_ByteProperty where fixed_inputs = recover iso [as U8: 0; 255] end)
```

For inline properties, pass `fixed_inputs` with the function. Use a tuple for each call that takes more than one argument.

```pony
let bytes = recover val Generators.u8() end
h.for_all2[U8, U8](bytes, bytes)(
  {(x, y, ph) => ph.assert_eq[U8](x.min(y), y.min(x)) }
  where fixed_inputs = recover iso [as (U8, U8): (0, 255); (42, 42)] end)?
```

PonyTest replays saved failures first, then checks the fixed inputs in order, then runs the full set of random samples. Even with zero random samples, PonyTest checks the fixed inputs. The first fixed input that fails stops the test. PonyTest reports its position and shows the value when possible. Otherwise it shows the input's identity. PonyTest does not shrink or save fixed inputs.
