trait Source
  fun \noalloc\ size(s: String box): (U64 | None)

class Known is Source
  new create() => None

  // LLVM inlines this method into the one that makes the box when it optimizes
  // this package. That one is then too big for LLVM's default inline threshold.
  fun \noalloc\ size(s: String box): U64 =>
    var h: U64 = 7
    var i: USize = 0
    while i < s.size() do
      h = (h xor try s(i)?.u64() else 0 end) * 31
      if (h % 7) == 3 then
        h = h.rotl(5) + 1
      elseif (h % 5) == 2 then
        h = h.rotr(3) * 9
      end
      i = i + 1
    end
    (h / 3) + (h % 11) + (h >> 7)

class Unknown is Source
  new create() => None
  fun \noalloc\ size(s: String box): None => None

trait SourceDefault
  fun \noalloc\ size(s: String box): (U64 | None)

class KnownDefault is SourceDefault
  new create() => None

  fun \noalloc\ size(s: String box, salt: U64 = 7): U64 =>
    var h: U64 = salt
    var i: USize = 0
    while i < s.size() do
      h = (h xor try s(i)?.u64() else 0 end) * 31
      if (h % 7) == 3 then
        h = h.rotl(5) + 1
      elseif (h % 5) == 2 then
        h = h.rotr(3) * 9
      end
      i = i + 1
    end
    (h / 3) + (h % 11) + (h >> 7)

class UnknownDefault is SourceDefault
  new create() => None
  fun \noalloc\ size(s: String box): None => None
