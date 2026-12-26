## Fix false errors for inherited methods with a viewpoint in the signature

This program didn't compile. The error was "clashing definitions for method 'f' provided", although both traits have the same `f` once `B` is `U8`:

```pony
class Foo

trait T1[B: Any val]
  fun f[D: B](x: D->Foo): U8

trait T2[B: Any #read]
  fun f[D: B](x: D->Foo): U8

trait Both is (T1[U8] & T2[U8])
```

This one had the error "type parameter constraint has no valid capability". Nothing can call `f` on a `C`, because no type fits both `String ref` and `Any val`. But that isn't a reason to reject `C`, and it was fine with `x: A`, or without the second `f`:

```pony
trait T[B: Any #any]
  fun f[A: (B & Any val)](x: box->A): U8 => 1
  fun f[A: (B & Any val)](x: box->A): U8 iftype A <: Any val => 2

class C is T[String ref]
```

Both programs compile now.
