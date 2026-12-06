## Fix rejection of a default method declared after two or more `iftype` specializations

`ponyc` rejected a method with two or more `iftype` specializations declared before its default, with "overloaded 'f' has no default method (without a guard)", even though the default came later:

```pony
class C[A: Any val]
  fun f(): U8 iftype A <: U8 => 1
  fun f(): U8 iftype A <: U16 => 2
  fun f(): U8 => 0
```

The default can now come anywhere among its specializations. Two or more specializations with no default at all are still rejected with that error.
