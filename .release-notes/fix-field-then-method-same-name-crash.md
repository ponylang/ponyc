## Fix a crash when a method has the same name as a field declared before it

`ponyc` crashed when a type declared a field and then a method with the same name:

```pony
class C
  let f: U8 = 0
  fun f(): U8 => 1
```

It now reports "can't reuse name 'f'", the same error it gives when the method comes first. A method with the same name as a package alias from `use f = "..."` crashed the same way and now gets the same error.
