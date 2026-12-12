## Remove unsafe `Array.unchop` and `String.unchop`

`Array.unchop` and `String.unchop` are gone. They weren't memory safe.

`unchop` merged two `iso` values when one had no spare capacity and its data ended at the address where the other's data began. Two values that came from separate allocations can sit next to each other in memory and pass that check. The merged value then covered memory that belonged to a different allocation. The garbage collector could free that memory and reuse it for another object, so writes through the merged value could change the other object.

A safe zero-copy merge needs a change to how the runtime tracks allocations, and that change isn't designed yet. Until then, join two values by appending one to the other. This copies the second value's data. If the first value doesn't have enough spare capacity for that data, `append` also copies the first value's data into a new allocation.

Before:

```pony
match (consume a).unchop(consume b)
| let merged: Array[U8] iso => process(consume merged)
| (let a': Array[U8] iso, let b': Array[U8] iso) =>
  a'.append(consume b')
  process(consume a')
end
```

After:

```pony
a.append(consume b)
process(consume a)
```

The same change applies to `String`.

`append` doesn't accept an `Array` of `iso` elements. Reverse the second array and pop its elements onto the first, so they keep their order:

```pony
b.reverse_in_place()
a.reserve(a.size() + b.size())
try
  while b.size() > 0 do a.push(b.pop()?) end
end
```
