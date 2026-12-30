use "collections"

// The type of an alias of an `A`. As `_Alias[A!]`, it's the type of an alias of
// an `A!`, which has no other notation. For an `iso^`, that is a `tag`.
type _Alias[A: #any*] is A!

class Iter[A: #any*] is Iterator[A]
  """
  Wrapper class containing methods to modify iterators.
  """
  let _iter: Iterator[A]

  new create(iter: Iterator[A]) =>
    _iter = iter

  fun ref has_next(): Bool =>
    _iter.has_next()

  fun ref next(): A ? =>
    _iter.next()?

  new empty() =>
    """
    Create an iterator without items.

    #### Example

    ```pony
    Iter[I64].empty().count()
    ```
    `0`
    """
    _iter = _EmptyIter[A]

  new once(value: _Alias[A^]) =>
    """
    Create an iterator with `value` as its only item.

    If `A` is an `iso^` or a `trn^`, `value` is an `iso` or a `trn`. For every
    other `A`, it's an `A`.

    #### Example

    ```pony
    Iter[I64].once(7)
    ```
    `7`
    """
    _iter = _OnceIter[A](consume value)

  new maybe[B: (A & #share) = A](value: (B | None)) =>
    """
    Create an iterator with `value` as its only item. If `value` is `None` and
    `None` isn't a `B`, the iterator has no items. `None` is a `B` if `B` is a
    union with `None`, or an interface that `None` implements, such as
    `Stringable val`.

    `B` is `A` unless you write it. It has to be a `val` or a `tag`, and it has
    to be a valid type argument for a type parameter with the constraint `A`. An
    `Iter[Stringable]` doesn't accept `maybe[U8]`, because `Stringable` is a
    `box` and `U8` is a `val`. Where you can't use `maybe`, use `once` or
    `empty`.

    #### Example

    ```pony
    let x: (I64 | None) = 7
    Iter[I64].maybe(x)
    ```
    `7`
    """
    _iter =
      match value
      | let b: B => _OnceIter[B](b)
      else
        _EmptyIter[A]
      end

  new chain(outer_iterator: Iterator[Iterator[A]]) =>
    """
    Take an iterator of iterators and return an Iter containing the
    items of the first one, then the second one, and so on.

    #### Example
    ```pony
    let xs = [as I64: 1; 2].values()
    let ys = [as I64: 3; 4].values()

    Iter[I64].chain([xs; ys].values())
    ```
    `1 2 3 4`
    """
    _iter =
      object
        var inner_iterator: (Iterator[A] | None) = None

        fun ref has_next(): Bool =>
          while true do
            if inner_iterator isnt None then
              try
                let iter = inner_iterator as Iterator[A]
                if iter.has_next() then
                  return true
                end
              end
            end

            if outer_iterator.has_next() then
              try
                inner_iterator = outer_iterator.next()?
              else
                return false
              end
            else
              return false
            end
          end
          false

        fun ref next(): A ? =>
          while true do
            if inner_iterator isnt None then
              let iter = inner_iterator as Iterator[A]

              if iter.has_next() then
                return iter.next()?
              end
            end

            if outer_iterator.has_next() then
              inner_iterator = outer_iterator.next()?
            else
              error
            end
          end
          error
      end

  new repeat_value[B: (A & #alias) = A](value: B) =>
    """
    Create an iterator that returns the given value forever. The type `B` of the
    value can't be `iso` or `trn`.

    #### Example

    ```pony
    Iter[U32].repeat_value(7)
    ```
    `7 7 7 7 7 7 7 7 7 ...`
    """
    _iter =
      object
        let _v: B = value

        fun ref has_next(): Bool => true

        fun ref next(): A => _v
      end

  fun ref next_or(default: A!): (A | A!) =>
    """
    Return the next value, or the given default. If `A` is an `iso^`, the
    default is an `iso`, so you can use the result only as a `tag`.

    #### Example

    ```pony
    let x: (U64 | None) = 42
    Iter[U64].maybe(x).next_or(0)
    ```
    `42`
    """
    if has_next() then
      try next()? else consume default end
    else
      consume default
    end

  fun ref map_stateful[B: #any*](f: {ref(A!): B ?}): Iter[B]^ =>
    """
    Allows stateful transformation of each element from the iterator, similar
    to `map`.
    """
    Iter[B](
      object is Iterator[B]
        fun ref has_next(): Bool =>
          _iter.has_next()

        fun ref next(): B ? =>
          f(_iter.next()?)?
      end)

  fun ref filter_stateful(f: {ref(_Alias[A!]): Bool ?}): Iter[A!]^ =>
    """
    Allows filtering of elements based on a stateful adapter, similar to
    `filter`. `f` gets an `iso^` item as a `tag`, as with `filter`.
    """
    Iter[A!](
      object
        var _next: (A! | _None) = _None

        fun ref _find_next() =>
          match _next
          | _None =>
            try
              while _iter.has_next() do
                let a = _iter.next()?
                if try f(a)? else false end then
                  _next = consume a
                  return
                end
              end
            end
          end

        fun ref has_next(): Bool =>
          match _next
          | _None =>
            if _iter.has_next() then
              _find_next()
              has_next()
            else
              false
            end
          else
            true
          end

        fun ref next(): A! ? =>
          if not has_next() then error end
          match _next = _None
          | let a: A! => consume a
          else error
          end
      end)

  fun ref filter_map_stateful[B: #any*](f: {ref(A!): B^ ?}): Iter[B]^ =>
    """
    Allows stateful modification to the stream of elements from an iterator,
    similar to `filter_map`. If `f` raises an error for an element, the iterator
    skips that element.
    """
    Iter[B](
      object is Iterator[B]
        var _next: (_Alias[B^] | _None) = _None

        fun ref _find_next() =>
          match _next
          | _None =>
            try
              while _iter.has_next() do
                let a: A! = _iter.next()?
                try
                  _next = f(consume a)?
                  return
                end
              end
            end
          end

        fun ref has_next(): Bool =>
          match _next
          | _None =>
            if _iter.has_next() then
              _find_next()
              has_next()
            else
              false
            end
          else
            true
          end

        fun ref next(): B ? =>
          if not has_next() then error end
          match _next = _None
          | let b: _Alias[B^] => consume b
          else error
          end
      end)

  fun ref all(f: {(A!): Bool ?} box): Bool =>
    """
    Return false if at least one value of the iterator fails to match the
    predicate `f`. This method short-circuits at the first value where the
    predicate returns false, otherwise true is returned.

    #### Examples

    ```pony
    Iter[I64]([2; 4; 6].values())
      .all({(x) => (x % 2) == 0 })
    ```
    `true`

    ```pony
    Iter[I64]([2; 3; 4].values())
      .all({(x) => (x % 2) == 0 })
    ```
    `false`
    """
    for x in _iter do
      if not (try f(consume x)? else false end) then
        return false
      end
    end
    true

  fun ref any(f: {(A!): Bool ?} box): Bool =>
    """
    Return true if at least one value of the iterator matches the predicate
    `f`. This method short-circuits at the first value where the predicate
    returns true, otherwise false is returned.

    #### Examples

    ```pony
    Iter[I64]([2; 4; 6].values())
      .any({(x) => (x % 2) == 1 })
    ```
    `false`

    ```pony
    Iter[I64]([2; 3; 4].values())
      .any({(x) => (x % 2) == 1 })
    ```
    `true`
    """
    for x in _iter do
      if try f(consume x)? else false end then
        return true
      end
    end
    false

  fun ref collect[B: ResizableSeq[A!] ref = Array[A!]](coll: B): B^ =>
    """
    Push each value from the iterator into the collection `coll`.

    #### Example

    ```pony
    Iter[I64]([1; 2; 3].values())
      .collect(Array[I64](3))
    ```
    `[1, 2, 3]`
    """
    for x in _iter do
      coll.push(consume x)
    end
    coll

  fun ref count(): USize =>
    """
    Return the number of values in the iterator.

    #### Example

    ```pony
    Iter[I64]([1; 2; 3].values())
      .count()
    ```
    `3`
    """
    var sum: USize = 0
    for _ in _iter do
      sum = sum + 1
    end
    sum

  fun ref cycle(): Iter[A!]^ =>
    """
    Repeatedly cycle through the values from the iterator.

    WARNING: The values returned by the original iterator are cached, so
    the input iterator should be finite.

    #### Example

    ```pony
    Iter[I64]([1; 2; 3].values())
      .cycle()
    ```
    `1 2 3 1 2 3 1 2 3 ...`
    """
    let store = Array[A!]
    Iter[A!](
      object is Iterator[A!]
        let _store: Array[A!] = store
        var _store_iter: ArrayValues[A!, Array[A!]] = store.values()
        var _first_time_through: Bool = true

        fun ref has_next(): Bool =>
          (_first_time_through and _iter.has_next()) or (_store.size() > 0)

        fun ref next(): A! ? =>
          if _first_time_through then
            if _iter.has_next() then
              _store.push(_iter.next()?)
              return _store(_store.size() - 1)?
            end

            _first_time_through = false
          end

          if not _store_iter.has_next() then
            _store_iter.rewind()
          end

          _store_iter.next()?
      end)

  fun ref dedup[H: HashFunction[A!] val = HashIs[A!]](): Iter[A!]^ =>
    """
    Return an iterator that removes duplicates from consecutive identical
    elements. Equality is determined by the HashFunction `H`.

    #### Example

    ```pony
    Iter[USize]([as USize: 1; 1; 2; 3; 3; 2; 2].values())
      .dedup()
    ```
    `1 2 3 2`
    """
    Iter[A!](
      object is Iterator[A!]
        var _prev_value: (_Alias[A!] | _None) = _None
        var _prev_hash: USize = 0
        var _next: (A! | _None) = _None

        fun ref _find_next() =>
          match _next
          | _None =>
            try
              while _iter.has_next() do
                let cur_value: A! = _iter.next()?
                let cur_hash: USize = H.hash(cur_value)
                match \exhaustive\ _prev_value
                | _None =>
                  _prev_value = cur_value
                  _prev_hash = cur_hash
                  _next = consume cur_value
                  return
                | let prev_value: _Alias[A!] =>
                  if (_prev_hash == cur_hash) and
                    H.eq(prev_value, cur_value)
                  then
                    None
                  else
                    _prev_value = cur_value
                    _prev_hash = cur_hash
                    _next = consume cur_value
                    return
                  end
                end
              end
            end
          end

        fun ref has_next(): Bool =>
          match _next
          | _None =>
            if _iter.has_next() then
              _find_next()
              has_next()
            else
              false
            end
          else
            true
          end

        fun ref next(): A! ? =>
          if not has_next() then error end
          match _next = _None
          | let a: A! => consume a
          else error
          end
      end)

  fun ref enum[B: (Real[B] val & Number) = USize](): Iter[(B, A)]^ =>
    """
    An iterator which yields the current iteration count as well as the next
    value from the iterator.

    #### Example

    ```pony
    Iter[I64]([1; 2; 3].values())
      .enum()
    ```
    `(0, 1) (1, 2) (2, 3)`
    """
    Iter[(B, A)](
      object
        var _i: B = 0

        fun ref has_next(): Bool => _iter.has_next()

        fun ref next(): (B, A) ? =>
          (_i = _i + 1, _iter.next()?)
      end)

  fun ref filter(f: {(_Alias[A!]): Bool ?} box): Iter[A!]^ =>
    """
    Return an iterator that only returns items that match the predicate `f`.

    `_Alias[A!]` is the same type as `A!`, except that it's a `tag` if `A` is an
    `iso^`, and a `box` if `A` is a `trn^`. The items of the returned iterator
    can only be used as a `tag` or a `box` then too. To test the contents of the
    items of an `Iterator[String iso^]`, create an `Iter[String]` from it, or
    use `map` to make them `val` first.

    #### Example

    ```pony
    Iter[I64]([1; 2; 3; 4; 5; 6].values())
      .filter({(x) => (x % 2) == 0 })
    ```
    `2 4 6`
    """
    filter_stateful({(a: _Alias[A!]): Bool ? => f(a)? })

  fun ref find(f: {(_Alias[A!]): Bool ?} box, n: USize = 1): A! ? =>
    """
    Return the nth value in the iterator that satisfies the predicate `f`,
    counting from 1. Errors if `n` is 0 or if fewer than `n` values
    satisfy `f`. `f` gets an `iso^` value as a `tag`, as with `filter`.

    #### Examples

    ```pony
    Iter[I64]([1; 2; 3].values())
      .find({(x) => (x % 2) == 0 })
    ```
    `2`

    ```pony
    Iter[I64]([1; 2; 3; 4].values())
      .find({(x) => (x % 2) == 0 }, 2)
    ```
    `4`
    """
    if n == 0 then error end
    var c = n
    for x in _iter do
      if try f(x)? else false end then
        if c == 1 then
          return x
        else
          c = c - 1
        end
      end
    end
    error

  fun ref filter_map[B: #any*](f: {(A!): B^ ?} box): Iter[B]^ =>
    """
    Return an iterator over the results of `f` for each element. If `f` raises
    an error for an element, the iterator skips that element.

    #### Example
    ```pony
    Iter[I64]([as I64: 1; -2; 4; 7; -5].values())
      .filter_map[USize](
        {(i: I64): USize ? => if i >= 0 then i.usize() else error end })
    ```
    `1 4 7`
    """
    filter_map_stateful[B]({(a: A!): B^ ? => f(consume a)? })

  fun ref flat_map[B: #any*](f: {(A!): Iterator[B] ?} box): Iter[B]^ =>
    """
    Return an iterator over the values of the iterators produced from the
    application of the given function.

    #### Example

    ```pony
    Iter[String](["alpha"; "beta"; "gamma"].values())
      .flat_map[U8]({(s: String): Iterator[U8] => s.values() })
    ```
    `a l p h a b e t a g a m m a`
    """
    Iter[B](
      object is Iterator[B]
        var _iterb: Iterator[B] =
          try f(_iter.next()?)? else _EmptyIter[B] end

        fun ref has_next(): Bool =>
          while true do
            if _iterb.has_next() then return true end
            if _iter.has_next() then
              try
                _iterb = f(_iter.next()?)?
              else
                return false
              end
            else
              return false
            end
          end
          false

        fun ref next(): B ? =>
          while true do
            if _iterb.has_next() then
              return _iterb.next()?
            end
            _iterb = f(_iter.next()?)?
          end
          error
      end)

  fun ref fold[B](acc: B, f: {(B, A!): B^} box): B^ =>
    """
    Apply a function to every element, producing an accumulated value.

    #### Example

    ```pony
    Iter[I64]([1; 2; 3].values())
      .fold[I64](0, {(sum, x) => sum + x })
    ```
    `6`
    """
    var acc' = consume acc
    for a in _iter do
      acc' = f(consume acc', consume a)
    end
    acc'

  fun ref fold_partial[B](acc: B, f: {(B, A!): B^ ?} box): B^ ? =>
    """
    A partial version of `fold`.
    """
    var acc' = consume acc
    for a in _iter do
      acc' = f(consume acc', consume a)?
    end
    acc'

  fun ref interleave(other: Iterator[A]): Iter[A!] =>
    """
    Return an iterator that alternates the values of the original iterator and
    the other until both run out.

    #### Example

    ```pony
    Iter[USize](Range[USize].till(0, 4))
      .interleave(Range[USize].till(4, 6))
    ```
    `0 4 1 5 2 3`
    """
    Iter[A!](
      object is Iterator[A!]
        var _use_original: Bool = true

        fun ref has_next(): Bool =>
          _iter.has_next() or other.has_next()

        fun ref next(): A! ? =>
          // Oscillate between iterators
          if _use_original then
            _use_original = not _use_original

            // _iter might be empty, get next value from other
            if _iter.has_next() then
              _iter.next()?
            else
              other.next()?
            end
          else
            _use_original = not _use_original

            // other might be empty, get next value from _iter
            if other.has_next() then
              other.next()?
            else
              _iter.next()?
            end
          end
      end)

  fun ref interleave_shortest(other: Iterator[A]): Iter[A!] =>
    """
    Return an iterator that alternates the values of the original iterator and
    the other until one of them runs out.

    #### Example

    ```pony
    Iter[USize](Range[USize].till(0, 4))
      .interleave_shortest(Range[USize].till(4, 6))
    ```
    `0 4 1 5 2`
    """
    Iter[A!](
      object is Iterator[A!]
        var _use_original: Bool = true

        fun ref has_next(): Bool =>
          if _use_original then
            _iter.has_next()
          else
            other.has_next()
          end

        fun ref next(): A! ? =>
          if this.has_next() then
            if _use_original then
              _use_original = not _use_original
              _iter.next()?
            else
              _use_original = not _use_original
              other.next()?
            end
          else
            error
          end
      end)

  fun ref intersperse[B: (A! & #alias) = A!](value: B, n: USize = 1)
    : Iter[A!]
  =>
    """
    Return an iterator that yields the value after every `n` elements of the
    original iterator. `n == 0` is treated as `n == 1`. The type `B` of the
    value can't be `iso` or `trn`.

    #### Example
    ```pony
    Iter[USize](Range[USize].till(0, 3))
      .intersperse(8)
    ```
    `0 8 1 8 2`
    """
    Iter[A!](
      object is Iterator[A!]
        var _count: USize = 0
        let _n: USize = if n == 0 then 1 else n end
        let _v: B = value

        fun ref has_next(): Bool =>
          _iter.has_next()

        fun ref next(): A! ? =>
          if (_count == _n) then
            _count = 0
            _v
          else
            _count = _count + 1
            _iter.next()?
          end
      end)

  fun ref last(): A! ? =>
    """
    Return the last value of the iterator.

    The value's type is aliased (`A!`), because the iterator can move the
    object into a `val` before `last` returns. For `iso` values the result is a
    `tag`, and for `trn` values it is a `box`.

    #### Example

    ```pony
    Iter[I64]([1; 2; 3].values())
      .last()
    ```
    `3`
    """
    while _iter.has_next() do _iter.next()?
    else error
    end

  fun ref map[B: #any*](f: {(A!): B ?} box): Iter[B]^ =>
    """
    Return an iterator where each item's value is the application of the given
    function to the value in the original iterator.

    #### Example

    ```pony
    Iter[I64]([1; 2; 3].values())
      .map[I64]({(x) => x * x })
    ```
    `1 4 9`
    """
    map_stateful[B]({(a: A!): B ? => f(consume a)? })

  fun ref nth(n: USize): A ? =>
    """
    Return the nth value of the iterator, counting from 1. Errors if `n`
    is 0 or if the iterator has fewer than `n` values.

    #### Example

    ```pony
    Iter[I64]([1; 2; 3].values())
      .nth(2)
    ```
    `2`
    """
    if n == 0 then error end
    var c = n
    while _iter.has_next() and (c > 1) do
      _iter.next()?
      c = c - 1
    end
    if not _iter.has_next() then
      error
    else
      _iter.next()?
    end

  fun ref run(on_error: {ref()} = {() => None } ref) =>
    """
    Iterate through the values of the iterator without a for loop. The
    function `on_error` will be called if the iterator's `has_next` method
    returns true but its `next` method throws an error.

    #### Example

    ```pony
    Iter[I64]([1; 2; 3].values())
      .map[None]({(x) => env.out.print(x.string()) })
      .run()
    ```
    ```
    1
    2
    3
    ```
    """
    while _iter.has_next() do
      try
        _iter.next()?
      else
        on_error()
        return
      end
    end

  fun ref skip(n: USize): Iter[A]^ =>
    """
    Skip the first n values of the iterator.

    #### Example

    ```pony
    Iter[I64]([1; 2; 3; 4; 5; 6].values())
      .skip(3)
    ```
    `4 5 6`

    ```pony
    Iter[I64]([1; 2; 3].values())
      .skip(3)
      .has_next()
    ```
    `false`
    """
    var c = n
    try
      while _iter.has_next() and (c > 0) do
        _iter.next()?
        c = c - 1
      end
    end
    this

  fun ref skip_while(f: {(_Alias[A!]): Bool ?} box): Iter[A!]^ =>
    """
    Skip values of the iterator while the predicate `f` returns true. `f` gets
    an `iso^` value as a `tag`, as with `filter`.

    #### Example

    ```pony
    Iter[I64]([1; 2; 3; 4; 5; 6].values())
      .skip_while({(x) => x < 4 })
    ```
    `4 5 6`
    """
    filter_stateful(
      object
        var _done: Bool = false

        fun ref apply(a: _Alias[A!]): Bool =>
          if _done then return true end
          if try f(a)? else false end then
            false
          else
            _done = true
            true
          end
      end)

  fun ref step_by(n: USize = 1): Iter[A!] =>
    """
    Return an iterator that yields every `n`th element of the
    original iterator, starting with the first element.
    n == 0 is treated like n == 1 rather than an error.

    #### Example
    ```pony
    Iter[USize](Range[USize].till(0, 10))
      .step_by(2)
    ```
    `0 2 4 6 8`
    """
    Iter[A!](
      object is Iterator[A!]
        let _step: USize = if n == 0 then 1 else n end
        var _next: (A! | _None) = _None

        fun ref _find_next() =>
          match _next
          | _None =>
            try
              if _iter.has_next() then
                _next = _iter.next()?
              end
              var steps_to_burn: USize = _step - 1
              while steps_to_burn != 0 do
                if not _iter.has_next() then return end
                _iter.next()?
                steps_to_burn = steps_to_burn - 1
              end
            end
          end

        fun ref has_next(): Bool =>
          match _next
          | _None =>
            if _iter.has_next() then
              _find_next()
              has_next()
            else
              false
            end
          else
            true
          end

        fun ref next(): A! ? =>
          if not has_next() then error end
          match _next = _None
          | let a: A! => consume a
          else error
          end
      end)

  fun ref take(n: USize): Iter[A]^ =>
    """
    Return an iterator for the first n elements.

    #### Example

    ```pony
    Iter[I64]([1; 2; 3; 4; 5; 6].values())
      .take(3)
    ```
    `1 2 3`
    """
    Iter[A](
      object
        var _countdown: USize = n

        fun ref has_next(): Bool =>
          (_countdown > 0) and _iter.has_next()

        fun ref next(): A ? =>
          if _countdown > 0 then
            _countdown = _countdown - 1
            _iter.next()?
          else
            error
          end
      end)

  fun ref take_while(f: {(_Alias[A!]): Bool ?} box): Iter[A!]^ =>
    """
    Return an iterator that returns values while the predicate `f` returns
    true. This iterator short-circuits the first time that `f` returns false or
    raises an error. `f` gets an `iso^` value as a `tag`, as with `filter`.

    #### Example

    ```pony
    Iter[I64]([1; 2; 3; 4; 5; 6].values())
      .take_while({(x) => x < 4 })
    ```
    `1 2 3`
    """
    Iter[A!](
      object
        var _done: Bool = false
        var _next: (A! | _None) = _None

        fun ref has_next(): Bool =>
          match _next
          | _None => _try_next()
          else true
          end

        fun ref next(): A! ? =>
          if not has_next() then error end
          match _next = _None
          | let a: A! => consume a
          else error
          end

        fun ref _try_next(): Bool =>
          if _done then false
          elseif not _iter.has_next() then
            _done = true
            false
          else
            _next =
              try _iter.next()?
              else
                _done = true
                return false
              end
            match _next
            | let a: _Alias[A!] =>
              _done = try not f(a)? else true end
            end
            if _done then _next = _None end
            not _done
          end
      end)

  fun ref unique[H: HashFunction[A!] val = HashIs[A!]](): Iter[A!]^ =>
    """
    Return an iterator that filters out elements that have already been
    produced. Uniqueness is determined by the HashFunction `H`.

    #### Example

    ```pony
    Iter[USize]([as USize: 1; 2; 1; 1; 3; 4; 1].values())
        .unique()
    ```
    `1 2 3 4`
    """
    Iter[A!](
      object
        let _set: HashSet[_Alias[A!], H] = HashSet[_Alias[A!], H]()
        var _next: (A! | _None) = _None

        fun ref _find_next() =>
          match _next
          | _None =>
            try
              while _iter.has_next() do
                let v = _iter.next()?
                if not _set.contains(v) then
                  _set.set(v)
                  _next = consume v
                  return
                end
              end
            end
          end

        fun ref has_next(): Bool =>
          match _next
          | _None =>
            if _iter.has_next() then
              _find_next()
              has_next()
            else
              false
            end
          else
            true
          end

        fun ref next(): A! ? =>
          if not has_next() then error end
          match _next = _None
          | let a: A! => consume a
          else error
          end
      end)

  fun ref zip[B: #any*](i2: Iterator[B]): Iter[(A!, B)]^ =>
    """
    Zip two iterators together so that each call to next() results in
    a tuple with the next value of the first iterator and the next value
    of the second iterator. The number of items returned is the minimum of
    the number of items returned by the two iterators.

    The first element's type is aliased (`A!`) because the second iterator
    advances while the first element is live; the last element keeps its
    type (`B`).

    #### Example

    ```pony
    Iter[I64]([1; 2].values())
      .zip[I64]([3; 4].values())
    ```
    `(1, 3) (2, 4)`
    """
    Iter[(A!, B)](
      object is Iterator[(A!, B)]
        let _i1: Iterator[A] = _iter
        let _i2: Iterator[B] = i2

        fun ref has_next(): Bool =>
          _i1.has_next() and _i2.has_next()

        fun ref next(): (A!, B) ? =>
          (_i1.next()?, _i2.next()?)
      end)

  fun ref zip2[B: #any*, C: #any*](i2: Iterator[B], i3: Iterator[C])
    : Iter[(A!, B!, C)]^
  =>
    """
    Zip three iterators together so that each call to next() results in
    a tuple with the next value of the first iterator, the next value
    of the second iterator, and the value of the third iterator. The
    number of items returned is the minimum of the number of items
    returned by the three iterators.

    All element types before the last are aliased (`!`) because later
    iterators advance while earlier elements are live; the last element
    keeps its type (`C`).
    """
    Iter[(A!, B!, C)](
      object is Iterator[(A!, B!, C)]
        let _i1: Iterator[A] = _iter
        let _i2: Iterator[B] = i2
        let _i3: Iterator[C] = i3

        fun ref has_next(): Bool =>
          _i1.has_next() and _i2.has_next() and _i3.has_next()

        fun ref next(): (A!, B!, C) ? =>
          (_i1.next()?, _i2.next()?, _i3.next()?)
      end)

  fun ref zip3[B: #any*, C: #any*, D: #any*](
    i2: Iterator[B],
    i3: Iterator[C],
    i4: Iterator[D])
    : Iter[(A!, B!, C!, D)]^
  =>
    """
    Zip four iterators together so that each call to next() results in
    a tuple with the next value of each of the iterators. The number of
    items returned is the minimum of the number of items returned by the
    iterators.

    All element types before the last are aliased (`!`) because later
    iterators advance while earlier elements are live; the last element
    keeps its type (`D`).
    """
    Iter[(A!, B!, C!, D)](
      object is Iterator[(A!, B!, C!, D)]
        let _i1: Iterator[A] = _iter
        let _i2: Iterator[B] = i2
        let _i3: Iterator[C] = i3
        let _i4: Iterator[D] = i4

        fun ref has_next(): Bool =>
          _i1.has_next() and
            _i2.has_next() and
            _i3.has_next() and
            _i4.has_next()

        fun ref next(): (A!, B!, C!, D) ? =>
          (_i1.next()?, _i2.next()?, _i3.next()?, _i4.next()?)
      end)

  fun ref zip4[B: #any*, C: #any*, D: #any*, E: #any*](
    i2: Iterator[B],
    i3: Iterator[C],
    i4: Iterator[D],
    i5: Iterator[E])
    : Iter[(A!, B!, C!, D!, E)]^
  =>
    """
    Zip five iterators together so that each call to next() results in
    a tuple with the next value of each of the iterators. The number of
    items returned is the minimum of the number of items returned by the
    iterators.

    All element types before the last are aliased (`!`) because later
    iterators advance while earlier elements are live; the last element
    keeps its type (`E`).
    """
    Iter[(A!, B!, C!, D!, E)](
      object is Iterator[(A!, B!, C!, D!, E)]
        let _i1: Iterator[A] = _iter
        let _i2: Iterator[B] = i2
        let _i3: Iterator[C] = i3
        let _i4: Iterator[D] = i4
        let _i5: Iterator[E] = i5

        fun ref has_next(): Bool =>
          _i1.has_next() and
            _i2.has_next() and
            _i3.has_next() and
            _i4.has_next() and
            _i5.has_next()

        fun ref next(): (A!, B!, C!, D!, E) ? =>
          (_i1.next()?, _i2.next()?, _i3.next()?, _i4.next()?, _i5.next()?)
      end)

primitive \nosupertype\ _None
  """
  Marks a field that holds no element. `_None` has no supertypes, so it is never
  an element, whatever the element type is. A match on the element type fails
  only if the field holds no element.
  """

class _EmptyIter[A: #any*]
  fun ref has_next(): Bool => false
  fun ref next(): A ? => error

class _OnceIter[A: #any*]
  var _value: (_Alias[A^] | _None)

  new create(value: _Alias[A^]) => _value = consume value

  fun ref has_next(): Bool => _value isnt _None

  fun ref next(): A ? =>
    match _value = _None
    | let a: _Alias[A^] => consume a
    else error
    end
