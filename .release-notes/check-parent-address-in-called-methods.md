## Reject methods that give C the address of a field that a consumed field was reached through

While a field is consumed, you can't give C the address of a field that the consumed field was reached through. C could put another object there, and then the field of the first object would never get a new value. That includes an address that C gets in a method that you call while the field is consumed:

```pony
use @change[None](p: Pointer[Holder])

class Holder
  var r: String iso = "a".clone()

class Owner
  var holder: Holder = Holder

  fun ref change() => @change(addressof holder)

  fun ref replace() =>
    holder.r = (consume holder.r; change(); "b".clone())
```

This was accepted and is now a compile error. The same goes for a bare lambda that you pass to C while the field is consumed. Call the method before or after the assignment instead:

```pony
  fun ref replace() =>
    change()
    holder.r = (consume holder.r; "b".clone())
```
