## Fix equal `iftype` guards rejected for a viewpoint with no effect

When a type inherited `iftype` specializations of the same method from two traits or interfaces, `ponyc` could reject it although the two guards were the same. This happened if one of them had a viewpoint that changes nothing, such as `val->A` for a type parameter `A` that is always a `val`:

```pony
trait Named[A: Any val]
  fun kind[B: Any #any](): String
  fun kind[B: Any #any](): String iftype B <: Array[A]

trait Tagged[A: Any val]
  fun kind[B: Any #any](): String
  fun kind[B: Any #any](): String iftype B <: Array[val->A]

trait Both[A: Any val] is (Named[A] & Tagged[A])
```

`ponyc` now compares `val->A` and `A` as the same type here, so `Both` compiles. The same applies to other viewpoints that change nothing, such as `box->A`, or `T->A` for a type parameter `T` that can be a viewpoint. It also applies if `A` is always a `tag`, or if it can be a `val` or a `tag`.
