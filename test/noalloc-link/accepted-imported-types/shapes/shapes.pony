trait Marked
  fun mark(): U64

trait Adds
  fun add(b: Box box, k: U64): U64

class Box
  let n: U64

  new create(n': U64) =>
    n = n'

class MarkedBox is Marked
  let n: U64

  new create(n': U64) =>
    n = n'

  fun mark(): U64 => n

class AddsField is Adds
  let n: U64

  new create(n': U64) =>
    n = n'

  fun add(b: Box box, k: U64): U64 => b.n + n + k

class AddsKept is Adds
  let _list: Array[Box box] = Array[Box box]

  fun \noinline\ add(b: Box box, k: U64): U64 =>
    Keeper(b) + k

primitive NoShape

primitive Keeper
  fun \noinline\ apply(b: Box box): U64 =>
    let list = Array[Box box]
    list.push(b)
    list.size().u64() + 100
