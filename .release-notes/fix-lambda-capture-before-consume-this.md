## Fix a lambda capture of a field being rejected when a later capture value consumes `this`

A lambda capture without a value that names a field was rejected if a later capture value consumed `this`, although the capture reads the field before the consume:

```pony
class C
  var x: U8 = 3
  fun iso f(): U8 =>
    let l = {()(x, a: C iso = consume this): U8 => x + a.x}
    l()
```

This was rejected with "can't use a consumed 'this' in an expression". It now compiles, as the same lambda written with a capture value (`y: U8 = x`) already did. A capture that comes after the consume, and a use of the field in the lambda's body, are still rejected.
