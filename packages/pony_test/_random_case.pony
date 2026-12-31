use "collections"
use persistent = "collections/persistent"
use "files"
use "random"
use "time"

class \nodoc\ iso _SeedZeroNonDegenerateTest is UnitTest
  """
  Seed 0 must produce non-degenerate output. (0, 0) is a fixed point
  of xorshift-family generators; the constructor remaps (0, 0) through
  SplitMix64 to avoid the fixed point.
  """
  fun name(): String => "randomness/seed_zero_non_degenerate"

  fun apply(h: TestHelper) =>
    let rnd = Randomness(0)
    var nonzero: Bool = false
    var i: USize = 0
    while i < 10 do
      if rnd.u64() != 0 then nonzero = true end
      i = i + 1
    end
    h.assert_true(nonzero, "Randomness(0) produced 10 consecutive zeros")

class \nodoc\ iso _SeedTwoIgnoredTest is UnitTest
  """
  `seed2` is accepted for backward compatibility but ignored. Different
  `seed2` values with the same `seed1` produce identical sequences.
  """
  fun name(): String => "randomness/seed2_ignored"

  fun apply(h: TestHelper) =>
    let a = Randomness(42, 0)
    let b = Randomness(42, 99)
    var i: USize = 0
    while i < 10 do
      h.assert_eq[U64](a.u64(), b.u64())
      i = i + 1
    end

class \nodoc\ iso _StringifyTest is UnitTest
  fun name(): String => "stringify"

  fun apply(h: TestHelper) =>
    (let _, var s) = _Stringify.apply[(U8, U8)]((0, 1))
    h.assert_eq[String](s, "(0, 1)")
    (let _, s) = _Stringify.apply[(U8, U32, U128)]((0, 1, 2))
    h.assert_eq[String](s, "(0, 1, 2)")
    (let _, s) = _Stringify.apply[(U8, (U32, U128))]((0, (1, 2)))
    h.assert_eq[String](s, "(0, (1, 2))")
    (let _, s) = _Stringify.apply[((U8, U32), U128)](((0, 1), 2))
    h.assert_eq[String](s, "((0, 1), 2)")
    let a: Array[U8] = [ U8(0); U8(42) ]
    (let _, s) = _Stringify.apply[Array[U8]](a)
    h.assert_eq[String](s, "[0 42]")
    (let _, s) = _Stringify.apply[(String | None)](None)
    h.assert_eq[String](s, "None")
    // An iso, and a value that can be a tag, can't be read.
    (let _, s) = _Stringify.apply[String iso]("a".clone())
    h.assert_true(s.at("<identity:"))
    (let _, s) = _Stringify.apply[(String | Env tag)]("a")
    h.assert_true(s.at("<identity:"))

class \nodoc\ iso _SuccessfulProperty is Property[U8]
  fun name(): String => "as_unit_test/successful/property"

  fun gen(): Generator[U8] => Generators.u8(0, 10)

  fun ref property(arg1: U8, h: PropertyHelper) =>
    h.assert_true(arg1 <= U8(10))

class \nodoc\ iso _SuccessfulProperty2 is Property2[U8, U8]
  fun name(): String => "as_unit_test/successful2/property"
  fun gen1(): Generator[U8] => Generators.u8(0, 1)
  fun gen2(): Generator[U8] => Generators.u8(2, 3)

  fun ref property2(arg1: U8, arg2: U8, h: PropertyHelper) =>
    h.assert_ne[U8](arg1, arg2)

class \nodoc\ iso _SuccessfulProperty3 is Property3[U8, U8, U8]
  fun name(): String => "as_unit_test/successful3/property"
  fun gen1(): Generator[U8] => Generators.u8(0, 1)
  fun gen2(): Generator[U8] => Generators.u8(2, 3)
  fun gen3(): Generator[U8] => Generators.u8(4, 5)

  fun ref property3(arg1: U8, arg2: U8, arg3: U8, h: PropertyHelper) =>
    h.assert_ne[U8](arg1, arg2)
    h.assert_ne[U8](arg2, arg3)
    h.assert_ne[U8](arg1, arg3)

class \nodoc\ iso _SuccessfulProperty4 is Property4[U8, U8, U8, U8]
  fun name(): String => "as_unit_test/successful4/property"
  fun gen1(): Generator[U8] => Generators.u8(0, 1)
  fun gen2(): Generator[U8] => Generators.u8(2, 3)
  fun gen3(): Generator[U8] => Generators.u8(4, 5)
  fun gen4(): Generator[U8] => Generators.u8(6, 7)

  fun ref property4(
    arg1: U8, arg2: U8, arg3: U8, arg4: U8, h: PropertyHelper)
  =>
    h.assert_ne[U8](arg1, arg2)
    h.assert_ne[U8](arg1, arg3)
    h.assert_ne[U8](arg1, arg4)
    h.assert_ne[U8](arg2, arg3)
    h.assert_ne[U8](arg2, arg4)
    h.assert_ne[U8](arg3, arg4)

class \nodoc\ iso _ErroringProperty is Property[U8]
  fun name(): String => "as_unit_test/erroring/property"

  fun params(): PropertyParams =>
    PropertyParams(where regression_db' = false)

  fun gen(): Generator[U8] => Generators.u8(0, 1)

  fun ref property(arg1: U8, h: PropertyHelper) ? =>
    if arg1 < 2 then
      error
    end

class \nodoc\ iso _ForAllTest is UnitTest
  fun name(): String => "pony_test/for_all"

  fun apply(h: TestHelper) ? =>
    h.for_all[U8](recover Generators.unit[U8](0) end)(
      {(u, h) => h.assert_eq[U8](u, 0, u.string() + " == 0") })?

class \nodoc\ iso _ForAll2Test is UnitTest
  fun name(): String => "pony_test/for_all2"

  fun apply(h: TestHelper) ? =>
    h.for_all2[U8, U8](
      recover Generators.unit[U8](0) end,
      recover Generators.unit[U8](255) end)(
        {(a, b, h) =>
          h.assert_eq[U8](a, 0)
          h.assert_eq[U8](b, 255)
        })?

class \nodoc\ iso _ForAll3Test is UnitTest
  fun name(): String => "pony_test/for_all3"

  fun apply(h: TestHelper) ? =>
    h.for_all3[U8, U8, U8](
      recover Generators.unit[U8](0) end,
      recover Generators.unit[U8](128) end,
      recover Generators.unit[U8](255) end)(
        {(a, b, c, h) =>
          h.assert_eq[U8](a, 0)
          h.assert_eq[U8](b, 128)
          h.assert_eq[U8](c, 255)
        })?

class \nodoc\ iso _ForAll4Test is UnitTest
  fun name(): String => "pony_test/for_all4"

  fun apply(h: TestHelper) ? =>
    h.for_all4[U8, U8, U8, U8](
      recover Generators.unit[U8](0) end,
      recover Generators.unit[U8](1) end,
      recover Generators.unit[U8](2) end,
      recover Generators.unit[U8](3) end)(
        {(a, b, c, d, h) =>
          h.assert_eq[U8](a, 0)
          h.assert_eq[U8](b, 1)
          h.assert_eq[U8](c, 2)
          h.assert_eq[U8](d, 3)
        })?

class \nodoc\ iso _GenRndTest is UnitTest
  fun name(): String => "Gen/random_behaviour"

  fun apply(h: TestHelper) ? =>
    let gen = Generators.u32()
    let rnd1 = Randomness(0)
    let rnd2 = Randomness(0)
    let rnd3 = Randomness(1)
    var same: U32 = 0
    for x in Range[USize].till(0, 100) do
      let g1 = gen.generate(rnd1)?
      let g2 = gen.generate(rnd2)?
      let g3 = gen.generate(rnd3)?
      h.assert_eq[U32](g1, g2)
      if g1 == g3 then
        same = same + 1
      end
    end
    h.assert_ne[U32](same, 100)

class \nodoc\ iso _GenFilterTest is UnitTest
  fun name(): String => "Gen/filter"

  fun apply(h: TestHelper) ? =>
    let gen =
      Generators.u32().filter({
        (u: U32^): (U32^, Bool) =>
          (u, (u % 2) == 0)
      })
    let rnd = Randomness(Time.millis())
    for x in Range[USize].till(0, 100) do
      let v = gen.generate(rnd)?
      h.assert_true((v % 2) == 0)
    end

class \nodoc\ iso _GenUnionTest is UnitTest
  fun name(): String => "Gen/union"

  fun apply(h: TestHelper) ? =>
    let gen = Generators.ascii().union[U8](Generators.u8())
    let rnd = Randomness(Time.millis())
    var got_string: Bool = false
    var got_u8: Bool = false
    for x in Range[USize].till(0, 100) do
      match \exhaustive\ gen.generate(rnd)?
      | let vs: String => got_string = true
      | let vs: U8 => got_u8 = true
      end
    end
    h.assert_true(got_string, "union never generated String")
    h.assert_true(got_u8, "union never generated U8")

class \nodoc\ iso _GenFrequencyTest is UnitTest
  fun name(): String => "Gen/frequency"

  fun apply(h: TestHelper) ? =>
    // Weights (1, 0, 2): entry 0 gets 1/3, entry 42 gets 0, entry 1 gets 2/3.
    let gen =
      Generators.frequency[U8](
        [ as WeightedGenerator[U8]:
          (1, Generators.unit[U8](0))
          (0, Generators.unit[U8](42))
          (2, Generators.unit[U8](1))
        ])
    let rnd = Randomness(12345)

    var count_0: USize = 0
    var count_42: USize = 0
    var count_1: USize = 0
    let n: USize = 30_000
    for i in Range[USize].till(0, n) do
      match gen.generate(rnd)?
      | 0 => count_0 = count_0 + 1
      | 42 => count_42 = count_42 + 1
      | 1 => count_1 = count_1 + 1
      end
    end

    h.assert_eq[USize](
      count_42, 0, "zero-weight entry was chosen")
    h.assert_eq[USize](
      count_0 + count_1, n, "draws did not sum to n")

    // Expected: count_0 ~ n/3, count_1 ~ 2n/3. Allow 5% tolerance.
    let lo_0 = (n * 28) / 100
    let hi_0 = (n * 38) / 100
    h.assert_true(
      (count_0 >= lo_0) and (count_0 <= hi_0),
      "weight-1 entry count " + count_0.string() +
        " outside [" + lo_0.string() + ", " + hi_0.string() + "]")

class \nodoc\ iso _GenFrequencyZeroWeightFirstTest is UnitTest
  fun name(): String => "Gen/frequency_zero_weight_first"

  fun apply(h: TestHelper) ? =>
    let gen =
      Generators.frequency[U8](
        [ as WeightedGenerator[U8]:
          (0, Generators.unit[U8](0))
          (1, Generators.unit[U8](1))
        ])
    let rnd = Randomness(12345)

    for i in Range[USize].till(0, 10_000) do
      h.assert_eq[U8](
        gen.generate(rnd)?,
        1,
        "zero-weight first entry was chosen")
    end

class \nodoc\ iso _GenFrequencyZeroWeightLastTest is UnitTest
  fun name(): String => "Gen/frequency_zero_weight_last"

  fun apply(h: TestHelper) ? =>
    let gen =
      Generators.frequency[U8](
        [ as WeightedGenerator[U8]:
          (1, Generators.unit[U8](0))
          (0, Generators.unit[U8](1))
        ])
    let rnd = Randomness(12345)

    for i in Range[USize].till(0, 10_000) do
      h.assert_eq[U8](
        gen.generate(rnd)?,
        0,
        "zero-weight last entry was chosen")
    end

class \nodoc\ iso _GenFrequencyAllZeroTest is UnitTest
  fun name(): String => "Gen/frequency_all_zero"

  fun apply(h: TestHelper) =>
    let gen =
      Generators.frequency[U8](
        [ as WeightedGenerator[U8]:
          (0, Generators.unit[U8](0))
          (0, Generators.unit[U8](1))
        ])
    h.assert_error({() ? =>
      gen.generate(Randomness(12345))?
    })

class \nodoc\ iso _GenFrequencyEmptyTest is UnitTest
  fun name(): String => "Gen/frequency_empty"

  fun apply(h: TestHelper) =>
    let gen = Generators.frequency[U8](Array[WeightedGenerator[U8]](0))
    h.assert_error({() ? =>
      gen.generate(Randomness(12345))?
    })

class \nodoc\ iso _GenFrequencySingleEntryTest is UnitTest
  fun name(): String => "Gen/frequency_single_entry"

  fun apply(h: TestHelper) ? =>
    let gen =
      Generators.frequency[U8](
        [ as WeightedGenerator[U8]:
          (3, Generators.unit[U8](99))
        ])
    let rnd = Randomness(12345)

    for i in Range[USize].till(0, 1_000) do
      h.assert_eq[U8](
        gen.generate(rnd)?,
        99,
        "single-entry frequency produced wrong value")
    end

class \nodoc\ iso _GenFrequencySafeTest is UnitTest
  fun name(): String => "Gen/frequency_safe"

  fun apply(h: TestHelper) =>
    h.assert_error({() ? =>
      Generators.frequency_safe[U8](Array[WeightedGenerator[U8]](0))?
    })

class \nodoc\ iso _GenFrequencySafeAllZeroTest is UnitTest
  fun name(): String => "Gen/frequency_safe_all_zero"

  fun apply(h: TestHelper) ? =>
    let gen =
      Generators.frequency_safe[U8](
        [ as WeightedGenerator[U8]:
          (0, Generators.unit[U8](0))
          (0, Generators.unit[U8](1))
        ])?
    h.assert_error({() ? =>
      gen.generate(Randomness(12345))?
    })

class \nodoc\ iso _GenOneOfTest is UnitTest
  fun name(): String => "Gen/one_of"

  fun apply(h: TestHelper) ? =>
    let gen = Generators.one_of[U8]([as U8: 0; 1])
    let rnd = Randomness(Time.millis())
    for x in Range[USize].till(0, 100) do
      let v = gen.generate(rnd)?
      h.assert_true(
        (v == 0) or (v == 1),
        "one_of generator generated illegal value")
    end
    let empty_gen = Generators.one_of[U8](Array[U8](0))

    h.assert_error({() ? =>
      empty_gen.generate(Randomness(Time.millis()))?
    })

class \nodoc\ iso _GenOneOfSafeTest is UnitTest
  fun name(): String => "Gen/one_of_safe"

  fun apply(h: TestHelper) =>
    h.assert_error({() ? =>
      Generators.one_of_safe[U8](Array[U8](0))?
    })

class \nodoc\ iso _SeqOfTest is UnitTest
  fun name(): String => "Gen/seq_of"

  fun apply(h: TestHelper) ? =>
    let seq_gen =
      Generators.seq_of[U8, Array[U8]](
        Generators.u8(),
        0,
        10)
    let rnd = Randomness(Time.millis())
    for i in Range[USize].till(0, 100) do
      let sample = seq_gen.generate(rnd)?
      h.assert_true(
        (sample.size() >= 0) and (sample.size() <= 10),
        "Seqs generated with Generators.seq_of are out of bounds")
    end

class \nodoc\ iso _SetOfTest is UnitTest
  fun name(): String => "Gen/set_of"

  fun apply(h: TestHelper) ? =>
    let set_gen =
      Generators.set_of[U8](
        Generators.u8()
        where to = 1024)
    let rnd = Randomness(Time.millis())
    for i in Range[USize].till(0, 100) do
      let sample: Set[U8] = set_gen.generate(rnd)?
      h.assert_true(sample.size() <= 256, "something about U8 is not right")
    end

class \nodoc\ iso _SetOfMaxTest is UnitTest
  fun name(): String => "Gen/set_of_max"

  fun apply(h: TestHelper) ? =>
    let rnd = Randomness(Time.millis())
    for size in Range[USize].till(1, U8.max_value().usize()) do
      let set_gen =
        Generators.set_of[U8](
          Generators.u8()
          where to = size)
      let sample: Set[U8] = set_gen.generate(rnd)?
      h.assert_true(sample.size() <= size, "generated set is too big.")
    end

class \nodoc\ iso _SetOfEmptyTest is UnitTest
  fun name(): String => "Gen/set_of_empty"

  fun apply(h: TestHelper) ? =>
    let set_gen =
      Generators.set_of[U8](
        Generators.u8()
        where to = 0)
    let rnd = Randomness(Time.millis())
    for i in Range[USize].till(0, 100) do
      let sample: Set[U8] = set_gen.generate(rnd)?
      h.assert_true(sample.size() == 0, "non-empty set created.")
    end

class \nodoc\ iso _SetIsOfIdentityTest is UnitTest
  fun name(): String => "Gen/set_is_of_identity"

  fun apply(h: TestHelper) ? =>
    let set_is_gen_same =
      Generators.set_is_of[String](
        Generators.unit[String]("the highlander")
        where to = 100)
    let rnd = Randomness(Time.millis())
    let sample: SetIs[String] = set_is_gen_same.generate(rnd)?
    h.assert_true(
      sample.size() <= 1,
      "invalid SetIs instances generated: size " + sample.size().string())

class \nodoc\ iso _MapOfEmptyTest is UnitTest
  fun name(): String => "Gen/map_of_empty"

  fun apply(h: TestHelper) ? =>
    let map_gen =
      Generators.map_of[String, I64](
        Generators.zip2[String, I64](
          Generators.u8().map[String](
            {(u: U8): String^ =>
              let s = u.string()
              consume s
            }),
          Generators.i64(-10, 10))
        where to = 0)
    let rnd = Randomness(Time.millis())
    let sample = map_gen.generate(rnd)?
    h.assert_eq[USize](sample.size(), 0, "non-empty map created")

class \nodoc\ iso _MapOfMaxTest is UnitTest
  fun name(): String => "Gen/map_of_max"

  fun apply(h: TestHelper) ? =>
    let rnd = Randomness(Time.millis())

    for size in Range[USize].till(1, U8.max_value().usize()) do
      let map_gen =
        Generators.map_of[String, I64](
          Generators.zip2[String, I64](
            Generators.u16().map[String^]({(u: U16): String^ =>
              u.string()
            }),
            Generators.i64(-10, 10))
          where to = size)
      let sample = map_gen.generate(rnd)?
      h.assert_true(sample.size() <= size, "generated map is too big.")
    end

class \nodoc\ iso _MapOfIdentityTest is UnitTest
  fun name(): String => "Gen/map_of_identity"

  fun apply(h: TestHelper) ? =>
    let rnd = Randomness(Time.millis())
    let map_gen =
      Generators.map_of[String, I64](
        Generators.zip2[String, I64](
          Generators.repeatedly[String](
            {(): String^ =>
              let s = recover String.create(14) end
              s.add("the highlander")
              consume s
            }),
          Generators.i64(-10, 10))
        where to = 100)
    let sample = map_gen.generate(rnd)?
    h.assert_true(sample.size() <= 1)

class \nodoc\ iso _MapIsOfEmptyTest is UnitTest
  fun name(): String => "Gen/map_is_of_empty"

  fun apply(h: TestHelper) ? =>
    let map_is_gen =
      Generators.map_is_of[String, I64](
        Generators.zip2[String, I64](
          Generators.u8().map[String](
            {(u: U8): String^ =>
              let s = u.string()
              consume s
            }),
          Generators.i64(-10, 10))
        where to = 0)
    let rnd = Randomness(Time.millis())
    let sample = map_is_gen.generate(rnd)?
    h.assert_eq[USize](sample.size(), 0, "non-empty map created")

class \nodoc\ iso _MapIsOfMaxTest is UnitTest
  fun name(): String => "Gen/map_is_of_max"

  fun apply(h: TestHelper) ? =>
    let rnd = Randomness(Time.millis())

    for size in Range[USize].till(1, U8.max_value().usize()) do
      let map_is_gen =
        Generators.map_is_of[String, I64](
          Generators.zip2[String, I64](
            Generators.u16().map[String](
              {(u: U16): String^ =>
                let s = u.string()
                consume s
              }),
            Generators.i64(-10, 10))
          where to = size)
      let sample = map_is_gen.generate(rnd)?
      h.assert_true(sample.size() <= size, "generated map is too big.")
    end

class \nodoc\ iso _MapIsOfIdentityTest is UnitTest
  fun name(): String => "Gen/map_is_of_identity"

  fun apply(h: TestHelper) ? =>
    let rnd = Randomness(Time.millis())
    let map_gen =
      Generators.map_is_of[String, I64](
        Generators.zip2[String, I64](
          Generators.unit[String]("the highlander"),
          Generators.i64(-10, 10))
        where to = 100)
    let sample = map_gen.generate(rnd)?
    h.assert_true(sample.size() <= 1)

class \nodoc\ iso _SetOfMinTest is UnitTest
  fun name(): String => "Gen/set_of_min"

  fun apply(h: TestHelper) ? =>
    let set_gen =
      Generators.set_of[U8](
        Generators.u8()
        where from = 1)
    let rnd = Randomness(Time.millis())
    for i in Range[USize].till(0, 100) do
      let sample: Set[U8] = set_gen.generate(rnd)?
      h.assert_true(
        sample.size() >= 1,
        "empty set created with min = 1")
    end

class \nodoc\ iso _SetIsOfMinTest is UnitTest
  fun name(): String => "Gen/set_is_of_min"

  fun apply(h: TestHelper) ? =>
    let set_is_gen =
      Generators.set_is_of[String](
        Generators.ascii(where from = 1, to = 10)
        where from = 1)
    let rnd = Randomness(Time.millis())
    for i in Range[USize].till(0, 100) do
      let sample: SetIs[String] = set_is_gen.generate(rnd)?
      h.assert_true(
        sample.size() >= 1,
        "empty SetIs created with min = 1")
    end

class \nodoc\ iso _MapOfMinTest is UnitTest
  fun name(): String => "Gen/map_of_min"

  fun apply(h: TestHelper) ? =>
    let map_gen =
      Generators.map_of[String, I64](
        Generators.zip2[String, I64](
          Generators.u16().map[String^]({(u: U16): String^ =>
            u.string()
          }),
          Generators.i64(-10, 10))
        where from = 1)
    let rnd = Randomness(Time.millis())
    for i in Range[USize].till(0, 100) do
      let sample = map_gen.generate(rnd)?
      h.assert_true(
        sample.size() >= 1,
        "empty map created with min = 1")
    end

class \nodoc\ iso _MapIsOfMinTest is UnitTest
  fun name(): String => "Gen/map_is_of_min"

  fun apply(h: TestHelper) ? =>
    let map_is_gen =
      Generators.map_is_of[String, I64](
        Generators.zip2[String, I64](
          Generators.u16().map[String^]({(u: U16): String^ =>
            u.string()
          }),
          Generators.i64(-10, 10))
        where from = 1)
    let rnd = Randomness(Time.millis())
    for i in Range[USize].till(0, 100) do
      let sample = map_is_gen.generate(rnd)?
      h.assert_true(
        sample.size() >= 1,
        "empty MapIs created with min = 1")
    end

class \nodoc\ iso _SetOfStallBelowFromTest is UnitTest
  fun name(): String => "Gen/set_of_stall_below_from"

  fun apply(h: TestHelper) =>
    let gen =
      Generators.set_of[String](
        Generators.unit[String]("only")
        where from = 5, to = 10)
    let rnd = Randomness(Time.millis())
    try
      gen.generate(rnd)?
      h.fail("expected error when element generator can't reach from")
    end

class \nodoc\ iso _SetIsOfStallBelowFromTest is UnitTest
  fun name(): String => "Gen/set_is_of_stall_below_from"

  fun apply(h: TestHelper) =>
    let gen =
      Generators.set_is_of[String](
        Generators.unit[String]("only")
        where from = 5, to = 10)
    let rnd = Randomness(Time.millis())
    try
      gen.generate(rnd)?
      h.fail("expected error when element generator can't reach from")
    end

class \nodoc\ iso _MapOfStallBelowFromTest is UnitTest
  fun name(): String => "Gen/map_of_stall_below_from"

  fun apply(h: TestHelper) =>
    let gen =
      Generators.map_of[String, U8](
        Generators.zip2[String, U8](
          Generators.unit[String]("only"),
          Generators.u8())
        where from = 5, to = 10)
    let rnd = Randomness(Time.millis())
    try
      gen.generate(rnd)?
      h.fail("expected error when element generator can't reach from")
    end

class \nodoc\ iso _MapIsOfStallBelowFromTest is UnitTest
  fun name(): String => "Gen/map_is_of_stall_below_from"

  fun apply(h: TestHelper) =>
    let gen =
      Generators.map_is_of[String, U8](
        Generators.zip2[String, U8](
          Generators.unit[String]("only"),
          Generators.u8())
        where from = 5, to = 10)
    let rnd = Randomness(Time.millis())
    try
      gen.generate(rnd)?
      h.fail("expected error when element generator can't reach from")
    end

class \nodoc\ iso _PersistentSetOfStallBelowFromTest is UnitTest
  fun name(): String => "Gen/persistent_set_of_stall_below_from"

  fun apply(h: TestHelper) =>
    let gen =
      Generators.persistent_set_of[String](
        Generators.unit[String]("only")
        where from = 5, to = 10)
    let rnd = Randomness(Time.millis())
    try
      gen.generate(rnd)?
      h.fail("expected error when element generator can't reach from")
    end

class \nodoc\ iso _PersistentSetIsOfStallBelowFromTest is UnitTest
  fun name(): String => "Gen/persistent_set_is_of_stall_below_from"

  fun apply(h: TestHelper) =>
    let gen =
      Generators.persistent_set_is_of[String](
        Generators.unit[String]("only")
        where from = 5, to = 10)
    let rnd = Randomness(Time.millis())
    try
      gen.generate(rnd)?
      h.fail("expected error when element generator can't reach from")
    end

class \nodoc\ iso _PersistentMapOfStallBelowFromTest is UnitTest
  fun name(): String => "Gen/persistent_map_of_stall_below_from"

  fun apply(h: TestHelper) =>
    let gen =
      Generators.persistent_map_of[String, U8](
        Generators.zip2[String, U8](
          Generators.unit[String]("only"),
          Generators.u8())
        where from = 5, to = 10)
    let rnd = Randomness(Time.millis())
    try
      gen.generate(rnd)?
      h.fail("expected error when element generator can't reach from")
    end

class \nodoc\ iso _PersistentMapIsOfStallBelowFromTest is UnitTest
  fun name(): String => "Gen/persistent_map_is_of_stall_below_from"

  fun apply(h: TestHelper) =>
    let gen =
      Generators.persistent_map_is_of[String, U8](
        Generators.zip2[String, U8](
          Generators.unit[String]("only"),
          Generators.u8())
        where from = 5, to = 10)
    let rnd = Randomness(Time.millis())
    try
      gen.generate(rnd)?
      h.fail("expected error when element generator can't reach from")
    end

class \nodoc\ iso _ASCIIRangeTest is UnitTest
  fun name(): String => "Gen/ascii_range"

  fun apply(h: TestHelper) ? =>
    h.assert_eq[USize](27, ASCIINonPrintable().size())
    h.assert_eq[USize](127, ASCIIAll().size())
    h.assert_eq[USize](128, ASCIIAllWithNUL().size())
    h.assert_true(
      ASCIINonPrintable().contains("\x7f"),
      "ASCIINonPrintable missing DEL (0x7F)")
    h.assert_true(
      ASCIIAll().contains("\x7f"),
      "ASCIIAll missing DEL (0x7F)")
    h.assert_true(
      ASCIIAllWithNUL().contains("\x7f"),
      "ASCIIAllWithNUL missing DEL (0x7F)")
    h.assert_false(
      ASCIIAll().contains("\x00"),
      "ASCIIAll should not contain NUL")
    h.assert_true(
      ASCIIAllWithNUL().contains("\x00"),
      "ASCIIAllWithNUL missing NUL (0x00)")

    let rnd = Randomness(Time.millis())
    let ascii_gen =
      Generators.ascii(where from = 1, to = 1, range = ASCIIAll)

    for i in Range[USize].till(0, 100) do
      let sample = ascii_gen.generate(rnd)?
      h.assert_true(
        ASCIIAll().contains(sample),
        "\"" + sample + "\" not valid ascii")
    end

class \nodoc\ iso _GenF32Test is UnitTest
  fun name(): String => "Gen/f32"

  fun apply(h: TestHelper) ? =>
    let rnd = Randomness(Time.millis())
    let gen = Generators.f32(where from = 5.0, to = 10.0)
    for i in Range[USize].till(0, 100) do
      let sample = gen.generate(rnd)?
      h.assert_true(sample >= 5.0, "f32 below min")
      h.assert_true(sample <= 10.0, "f32 above max")
    end

class \nodoc\ iso _GenF32ReversedTest is UnitTest
  fun name(): String => "Gen/f32_from_to_reversed"

  fun apply(h: TestHelper) ? =>
    let rnd = Randomness(Time.millis())
    let gen = Generators.f32(where from = 10.0, to = 5.0)
    for i in Range[USize].till(0, 100) do
      let sample = gen.generate(rnd)?
      h.assert_true(sample >= 5.0, "f32 below min when from > to")
      h.assert_true(sample <= 10.0, "f32 above max when from > to")
    end

class \nodoc\ iso _GenF32FullRangeTest is UnitTest
  fun name(): String => "Gen/f32_full_range"

  fun apply(h: TestHelper) ? =>
    let rnd = Randomness(Time.millis())
    let gen =
      Generators.f32(where from = -F32.max_value(), to = F32.max_value())
    for i in Range[USize].till(0, 100) do
      let sample = gen.generate(rnd)?
      h.assert_true(sample.finite(), "f32 full range produced non-finite")
    end

class \nodoc\ iso _GenF32NaNTest is UnitTest
  fun name(): String => "Gen/f32_nan_errors"

  fun apply(h: TestHelper) =>
    let rnd = Randomness(Time.millis())
    let nan = F32(0) / F32(0)
    let gen = Generators.f32(where from = nan, to = 1.0)
    try
      gen.generate(rnd)?
      h.fail("f32 NaN input should error")
    end

class \nodoc\ iso _GenF64Test is UnitTest
  fun name(): String => "Gen/f64"

  fun apply(h: TestHelper) ? =>
    let rnd = Randomness(Time.millis())
    let gen = Generators.f64(where from = 50.0, to = 100.0)
    for i in Range[USize].till(0, 100) do
      let sample = gen.generate(rnd)?
      h.assert_true(sample >= 50.0, "f64 below min")
      h.assert_true(sample <= 100.0, "f64 above max")
    end

class \nodoc\ iso _GenF64ReversedTest is UnitTest
  fun name(): String => "Gen/f64_from_to_reversed"

  fun apply(h: TestHelper) ? =>
    let rnd = Randomness(Time.millis())
    let gen = Generators.f64(where from = 100.0, to = 50.0)
    for i in Range[USize].till(0, 100) do
      let sample = gen.generate(rnd)?
      h.assert_true(sample >= 50.0, "f64 below min when from > to")
      h.assert_true(sample <= 100.0, "f64 above max when from > to")
    end

class \nodoc\ iso _GenF64FullRangeTest is UnitTest
  fun name(): String => "Gen/f64_full_range"

  fun apply(h: TestHelper) ? =>
    let rnd = Randomness(Time.millis())
    let gen =
      Generators.f64(where from = -F64.max_value(), to = F64.max_value())
    for i in Range[USize].till(0, 100) do
      let sample = gen.generate(rnd)?
      h.assert_true(sample.finite(), "f64 full range produced non-finite")
    end

class \nodoc\ iso _GenF64NaNTest is UnitTest
  fun name(): String => "Gen/f64_nan_errors"

  fun apply(h: TestHelper) =>
    let rnd = Randomness(Time.millis())
    let nan = F64(0) / F64(0)
    let gen = Generators.f64(where from = nan, to = 1.0)
    try
      gen.generate(rnd)?
      h.fail("f64 NaN input should error")
    end

class \nodoc\ iso _GenF32InfTest is UnitTest
  fun name(): String => "Gen/f32_inf_errors"

  fun apply(h: TestHelper) =>
    let rnd = Randomness(Time.millis())
    let inf = F32(1) / F32(0)
    let gen = Generators.f32(where from = -inf, to = inf)
    try
      gen.generate(rnd)?
      h.fail("f32 infinite input should error")
    end

class \nodoc\ iso _GenF64InfTest is UnitTest
  fun name(): String => "Gen/f64_inf_errors"

  fun apply(h: TestHelper) =>
    let rnd = Randomness(Time.millis())
    let inf = F64(1) / F64(0)
    let gen = Generators.f64(where from = 0.0, to = inf)
    try
      gen.generate(rnd)?
      h.fail("f64 infinite input should error")
    end

class \nodoc\ iso _RandomnessF64InfClampTest is UnitTest
  """
  Randomness.f64 with infinite bounds produces finite values.
  """
  fun name(): String => "Randomness/f64_inf_clamp"

  fun apply(h: TestHelper) =>
    let rnd = Randomness(42)
    let inf = F64(1) / F64(0)
    for i in Range[USize].till(0, 1000) do
      let v = rnd.f64(-inf, inf)
      let s = v.string()
      h.assert_true(v.finite(), "f64(-inf, inf) produced non-finite: " + s)
    end
    for i in Range[USize].till(0, 1000) do
      let v = rnd.f64(0, inf)
      let s = v.string()
      h.assert_true(v.finite(), "f64(0, inf) produced non-finite: " + s)
      h.assert_true(v >= 0, "f64(0, inf) produced negative: " + s)
    end
    for i in Range[USize].till(0, 1000) do
      let v = rnd.f64(-inf, 0)
      let s = v.string()
      h.assert_true(v.finite(), "f64(-inf, 0) produced non-finite: " + s)
      h.assert_true(v <= 0, "f64(-inf, 0) produced positive: " + s)
    end

class \nodoc\ iso _RandomnessF32InfClampTest is UnitTest
  """
  Randomness.f32 with infinite bounds produces finite values.
  """
  fun name(): String => "Randomness/f32_inf_clamp"

  fun apply(h: TestHelper) =>
    let rnd = Randomness(42)
    let inf = F32(1) / F32(0)
    for i in Range[USize].till(0, 1000) do
      let v = rnd.f32(-inf, inf)
      let s = v.string()
      h.assert_true(v.finite(), "f32(-inf, inf) produced non-finite: " + s)
    end
    for i in Range[USize].till(0, 1000) do
      let v = rnd.f32(0, inf)
      let s = v.string()
      h.assert_true(v.finite(), "f32(0, inf) produced non-finite: " + s)
      h.assert_true(v >= 0, "f32(0, inf) produced negative: " + s)
    end
    for i in Range[USize].till(0, 1000) do
      let v = rnd.f32(-inf, 0)
      let s = v.string()
      h.assert_true(v.finite(), "f32(-inf, 0) produced non-finite: " + s)
      h.assert_true(v <= 0, "f32(-inf, 0) produced positive: " + s)
    end

class \nodoc\ iso _BiasedBoolDistributionTest is UnitTest
  """
  biased_bool(n, d) produces true with approximate frequency n/d.
  """
  fun name(): String => "Randomness/biased_bool_distribution"

  fun apply(h: TestHelper) =>
    let rnd = Randomness(42)
    var true_count: USize = 0
    let n: USize = 10000
    for i in Range[USize].till(0, n) do
      if rnd.biased_bool(3, 4) then
        true_count = true_count + 1
      end
    end
    let ratio = true_count.f64() / n.f64()
    h.assert_true(
      (ratio > 0.7) and (ratio < 0.8),
      "biased_bool(3, 4) expected ~75% true, got " +
        (ratio * 100).string() + "%")

    // denominator == 0 always returns false
    h.assert_false(rnd.biased_bool(1, 0))
    h.assert_false(rnd.biased_bool(0, 0))

    // numerator == 0 always returns false
    var any_true = false
    for i in Range[USize].till(0, 100) do
      if rnd.biased_bool(0, 10) then any_true = true end
    end
    h.assert_false(any_true, "biased_bool(0, d) should always be false")

    // numerator >= denominator always returns true
    var any_false = false
    for i in Range[USize].till(0, 100) do
      if not rnd.biased_bool(10, 10) then any_false = true end
    end
    h.assert_false(any_false, "biased_bool(d, d) should always be true")

    // numerator > denominator always returns true
    h.assert_true(rnd.biased_bool(5, 3))

class \nodoc\ iso _BiasedBoolRecordingTest is UnitTest
  """
  biased_bool records a _BoolChoice, same as bool.
  """
  fun name(): String => "Randomness/biased_bool_recording"

  fun apply(h: TestHelper) =>
    let rnd = Randomness(42)
    rnd._start_recording()
    rnd.biased_bool(1, 2)
    rnd.biased_bool(3, 4)
    let choices = rnd._get_choices()
    h.assert_eq[USize](choices.size(), 2)
    try
      match choices(0)?
      | let bc: _BoolChoice =>
        h.assert_false(bc.forced)
      else
        h.fail("expected _BoolChoice at index 0")
      end
      match choices(1)?
      | let bc: _BoolChoice =>
        h.assert_false(bc.forced)
      else
        h.fail("expected _BoolChoice at index 1")
      end
    else
      h.fail("index out of bounds")
    end

class \nodoc\ iso _BiasedBoolReplayTest is UnitTest
  """
  biased_bool replays recorded values regardless of bias parameters.
  """
  fun name(): String => "Randomness/biased_bool_replay"

  fun apply(h: TestHelper) =>
    let rnd = Randomness(42)
    rnd._start_recording()
    let v1 = rnd.biased_bool(1, 4)
    let v2 = rnd.biased_bool(3, 4)
    let v3 = rnd.biased_bool(99, 100)
    let choices = rnd._get_choices()

    let rnd2 = Randomness(0)
    rnd2._replay(choices)
    h.assert_eq[Bool](v1, rnd2.biased_bool(99, 100))
    h.assert_eq[Bool](v2, rnd2.biased_bool(1, 100))
    h.assert_eq[Bool](v3, rnd2.biased_bool(1, 2))

class \nodoc\ iso _MutatorFloatOverflowTest is UnitTest
  """
  _perturb_float with a range that overflows to infinity produces
  finite values.
  """
  fun name(): String => "mutator/float_overflow"

  fun apply(h: TestHelper) =>
    let choices: Array[_Choice val] val =
      [_FloatChoice(0.0, -F64.max_value(), F64.max_value())]
    let rnd = Randomness(42)
    var i: USize = 0
    while i < 200 do
      let mutated = _ChoiceMutator(choices, rnd)
      try
        match mutated(0)?
        | let fc: _FloatChoice =>
          let s = i.string()
          h.assert_false(fc.value.nan(), "perturbed float is NaN at " + s)
          h.assert_true(fc.value.finite(), "perturbed float is inf at " + s)
        else
          h.fail("expected FloatChoice at index 0")
        end
      else
        h.fail("index out of bounds in mutated array")
      end
      i = i + 1
    end

class \nodoc\ iso _UTF32CodePointStringTest is UnitTest
  fun name(): String => "Gen/utf32_codepoint_string"

  fun apply(h: TestHelper) ? =>
    let rnd = Randomness(Time.millis())
    let string_gen =
      Generators.utf32_codepoint_string(
        Generators.u32(0xD000, 0xEFFF),
        50,
        100)

    for i in Range[USize].till(0, 100) do
      let sample = string_gen.generate(rnd)?
      var rune_count: USize = 0
      for cp in sample.runes() do
        rune_count = rune_count + 1
        h.assert_true(
          cp != 0xFFFD,
          "surrogate was not skipped (got U+FFFD)")
        h.assert_true(
          ((cp >= 0xD000) and (cp <= 0xD7FF)) or
            ((cp >= 0xE000) and (cp <= 0xEFFF)),
          "rune " + cp.string() + " outside expected range")
      end
      h.assert_true(
        (rune_count >= 50) and (rune_count <= 100),
        "rune count " + rune_count.string() +
          " outside [50, 100]")
    end

class \nodoc\ iso _UnicodeStringTest is UnitTest
  fun name(): String => "Gen/unicode"

  fun apply(h: TestHelper) ? =>
    let rnd = Randomness(Time.millis())
    let string_gen = Generators.unicode(50, 100)

    for i in Range[USize].till(0, 100) do
      let sample = string_gen.generate(rnd)?
      var rune_count: USize = 0
      for cp in sample.runes() do
        rune_count = rune_count + 1
        h.assert_true(
          (cp <= 0xD7FF) or
            ((cp >= 0xE000) and (cp <= 0x10FFFF)),
          "rune " + cp.string() +
            " is not a valid Unicode scalar value")
      end
      h.assert_true(
        (rune_count >= 50) and (rune_count <= 100),
        "rune count " + rune_count.string() +
          " outside [50, 100]")
    end

class \nodoc\ iso _UnicodeBMPStringTest is UnitTest
  fun name(): String => "Gen/unicode_bmp"

  fun apply(h: TestHelper) ? =>
    let rnd = Randomness(Time.millis())
    let string_gen = Generators.unicode_bmp(50, 100)

    for i in Range[USize].till(0, 100) do
      let sample = string_gen.generate(rnd)?
      var rune_count: USize = 0
      for cp in sample.runes() do
        rune_count = rune_count + 1
        h.assert_true(
          (cp <= 0xD7FF) or
            ((cp >= 0xE000) and (cp <= 0xFFFF)),
          "rune " + cp.string() +
            " is not a valid BMP scalar value")
      end
      h.assert_true(
        (rune_count >= 50) and (rune_count <= 100),
        "rune count " + rune_count.string() +
          " outside [50, 100]")
    end

class \nodoc\ iso _UTF32CodePointStringSurrogateErrorTest is UnitTest
  fun name(): String => "Gen/utf32_codepoint_string_surrogate_error"

  fun apply(h: TestHelper) =>
    let gen =
      Generators.utf32_codepoint_string(
        Generators.u32(0xD800, 0xDFFF)
        where from = 1, to = 1)
    let rnd = Randomness(Time.millis())
    try
      gen.generate(rnd)?
      h.fail("expected error when code-point generator yields only surrogates")
    end

class \nodoc\ iso _UTF32CodePointStringAboveMaxErrorTest is UnitTest
  fun name(): String => "Gen/utf32_codepoint_string_above_max_error"

  fun apply(h: TestHelper) =>
    let gen =
      Generators.utf32_codepoint_string(
        Generators.u32(0x110000, U32.max_value())
        where from = 1, to = 1)
    let rnd = Randomness(Time.millis())
    try
      gen.generate(rnd)?
      h.fail(
        "expected error when code-point generator yields only values above" +
          " 0x10FFFF")
    end

class \nodoc\ iso _UTF32CodePointStringRetryTest is UnitTest
  fun name(): String => "Gen/utf32_codepoint_string_retry"

  fun apply(h: TestHelper) ? =>
    let gen =
      Generators.utf32_codepoint_string(
        Generators.u32(0, 0xFFFF)
        where from = 10, to = 20)
    let rnd = Randomness(Time.millis())
    for i in Range[USize].till(0, 50) do
      let sample = gen.generate(rnd)?
      for cp in sample.runes() do
        h.assert_true(
          (cp <= 0xD7FF) or ((cp >= 0xE000) and (cp <= 0xFFFF)),
          "retry path produced invalid code point")
      end
    end

class \nodoc\ iso _SuccessfulIntProperty is IntProperty
  fun name(): String  => "property/int/property"

  fun ref int_property[T: (Int & Integer[T] val)](x: T, h: PropertyHelper) =>
    h.assert_eq[T](x.min(T.max_value()), x)
    h.assert_eq[T](x.max(T.min_value()), x)

class \nodoc\ iso _SuccessfulIntPairProperty is IntPairProperty
  fun name(): String => "property/intpair/property"

  fun int_property[T: (Int & Integer[T] val)](
    x: T, y: T, h: PropertyHelper)
  =>
    h.assert_eq[T](x * y, y * x)

class \nodoc\ iso _ErroringGeneratorProperty is Property[String]
  fun name(): String => "property_runner/erroring_generator/property"

  fun params(): PropertyParams =>
    PropertyParams(where regression_db' = false)

  fun gen(): Generator[String] =>
    Generator[String](
      object is GenObj[String]
        fun generate(r: Randomness): String^ ? =>
          error
      end)

  fun ref property(sample: String, h: PropertyHelper) =>
    None

class \nodoc\ iso _SometimesErroringGeneratorProperty is Property[String]
  fun name(): String => "property_runner/sometimes_erroring_generator"

  fun params(): PropertyParams =>
    PropertyParams(where
      num_samples' = 3,
      seed' = 6,
      max_generator_retries' = 1
    )

  fun gen(): Generator[String] =>
    Generator[String](
      object is GenObj[String]
        fun generate(r: Randomness): String^ ? =>
          match (r.u64() % 2)
          | 0 => "foo"
          else
            error
          end
      end
    )

  fun ref property(sample: String, h: PropertyHelper) =>
    None

interface \nodoc\ val _RandomCase[A: Comparable[A] #read]
  new val create()

  fun test(min: A, max: A): A

  fun generator(): Generator[A]

primitive \nodoc\ _RandomCaseF32 is _RandomCase[F32]
  fun test(min: F32, max: F32): F32 =>
    let rnd = Randomness(Time.millis())
    rnd.f32(min, max)

  fun generator(): Generator[F32] =>
    Generators.f32(where from = -F32.max_value(), to = F32.max_value())

primitive \nodoc\ _RandomCaseF64 is _RandomCase[F64]
  fun test(min: F64, max: F64): F64 =>
    let rnd = Randomness(Time.millis())
    rnd.f64(min, max)

  fun generator(): Generator[F64] =>
    Generators.f64(where from = -F64.max_value(), to = F64.max_value())

primitive \nodoc\ _RandomCaseU8 is _RandomCase[U8]
  fun test(min: U8, max: U8): U8 =>
    let rnd = Randomness(Time.millis())
    rnd.u8(min, max)

  fun generator(): Generator[U8] =>
    Generators.u8()

primitive \nodoc\ _RandomCaseU16 is _RandomCase[U16]
  fun test(min: U16, max: U16): U16 =>
    let rnd = Randomness(Time.millis())
    rnd.u16(min, max)

  fun generator(): Generator[U16] =>
    Generators.u16()

primitive \nodoc\ _RandomCaseU32 is _RandomCase[U32]
  fun test(min: U32, max: U32): U32 =>
    let rnd = Randomness(Time.millis())
    rnd.u32(min, max)

  fun generator(): Generator[U32] =>
    Generators.u32()

primitive \nodoc\ _RandomCaseU64 is _RandomCase[U64]
  fun test(min: U64, max: U64): U64 =>
    let rnd = Randomness(Time.millis())
    rnd.u64(min, max)

  fun generator(): Generator[U64] =>
    Generators.u64()

primitive \nodoc\ _RandomCaseU128 is _RandomCase[U128]
  fun test(min: U128, max: U128): U128 =>
    let rnd = Randomness(Time.millis())
    rnd.u128(min, max)

  fun generator(): Generator[U128] =>
    Generators.u128()

primitive \nodoc\ _RandomCaseI8 is _RandomCase[I8]
  fun test(min: I8, max: I8): I8 =>
    let rnd = Randomness(Time.millis())
    rnd.i8(min, max)

  fun generator(): Generator[I8] =>
    Generators.i8()

primitive \nodoc\ _RandomCaseI16 is _RandomCase[I16]
  fun test(min: I16, max: I16): I16 =>
    let rnd = Randomness(Time.millis())
    rnd.i16(min, max)

  fun generator(): Generator[I16] =>
    Generators.i16()

primitive \nodoc\ _RandomCaseI32 is _RandomCase[I32]
  fun test(min: I32, max: I32): I32 =>
    let rnd = Randomness(Time.millis())
    rnd.i32(min, max)

  fun generator(): Generator[I32] =>
    Generators.i32()

primitive \nodoc\ _RandomCaseI64 is _RandomCase[I64]
  fun test(min: I64, max: I64): I64 =>
    let rnd = Randomness(Time.millis())
    rnd.i64(min, max)

  fun generator(): Generator[I64] =>
    Generators.i64()

primitive \nodoc\ _RandomCaseI128 is _RandomCase[I128]
  fun test(min: I128, max: I128): I128 =>
    let rnd = Randomness(Time.millis())
    rnd.i128(min, max)

  fun generator(): Generator[I128] =>
    Generators.i128()

primitive \nodoc\ _RandomCaseISize is _RandomCase[ISize]
  fun test(min: ISize, max: ISize): ISize =>
    let rnd = Randomness(Time.millis())
    rnd.isize(min, max)

  fun generator(): Generator[ISize] =>
    Generators.isize()

primitive \nodoc\ _RandomCaseILong is _RandomCase[ILong]
  fun test(min: ILong, max: ILong): ILong =>
    let rnd = Randomness(Time.millis())
    rnd.ilong(min, max)

  fun generator(): Generator[ILong] =>
    Generators.ilong()

class \nodoc\ iso _RandomnessProperty[
  A: Comparable[A] #read, R: _RandomCase[A] val]
  is Property[(A, A)]
  let _type_name: String

  new iso create(type_name: String) =>
    _type_name = type_name

  fun name(): String => "randomness/" + _type_name

  fun gen(): Generator[(A, A)] =>
    let min = R.generator()
    let max = R.generator()
    Generators.zip2[A, A](min, max)
      .filter(
        {(pair) => (pair, (pair._1 <= pair._2)) }
      )

  fun property(arg1: (A, A), h: PropertyHelper) =>
    (let min, let max) = arg1

    let value = R.test(min, max)
    h.assert_true(value >= min)
    h.assert_true(value <= max)

class \nodoc\ iso _VecOfEmptyTest is UnitTest
  fun name(): String => "Gen/vec_of_empty"

  fun apply(h: TestHelper) ? =>
    let gen =
      Generators.vec_of[U8](
        Generators.u8()
        where to = 0)
    let rnd = Randomness(Time.millis())
    for i in Range[USize].till(0, 100) do
      let sample = gen.generate(rnd)?
      h.assert_eq[USize](sample.size(), 0, "non-empty vec created")
    end

class \nodoc\ iso _VecOfFromToReversedTest is UnitTest
  fun name(): String => "Gen/vec_of_from_to_reversed"

  fun apply(h: TestHelper) ? =>
    let gen =
      Generators.vec_of[U8](
        Generators.u8()
        where from = 10, to = 5)
    let rnd = Randomness(Time.millis())
    for i in Range[USize].till(0, 100) do
      let sample = gen.generate(rnd)?
      h.assert_true(
        sample.size() >= 5,
        "vec smaller than lo when from > to")
      h.assert_true(
        sample.size() <= 10,
        "vec larger than hi when from > to")
    end

class \nodoc\ iso _VecOfMaxTest is UnitTest
  fun name(): String => "Gen/vec_of_max"

  fun apply(h: TestHelper) ? =>
    let rnd = Randomness(Time.millis())
    for size in Range[USize].till(1, 50) do
      let gen =
        Generators.vec_of[U8](
          Generators.u8()
          where to = size)
      let sample = gen.generate(rnd)?
      h.assert_true(sample.size() <= size, "generated vec is too big")
    end

class \nodoc\ iso _VecOfMinTest is UnitTest
  fun name(): String => "Gen/vec_of_min"

  fun apply(h: TestHelper) ? =>
    let gen =
      Generators.vec_of[U8](
        Generators.u8()
        where from = 1)
    let rnd = Randomness(Time.millis())
    for i in Range[USize].till(0, 100) do
      let sample = gen.generate(rnd)?
      h.assert_true(
        sample.size() >= 1,
        "empty vec created with from = 1")
    end

class \nodoc\ iso _PersistentListOfEmptyTest is UnitTest
  fun name(): String => "Gen/persistent_list_of_empty"

  fun apply(h: TestHelper) ? =>
    let gen =
      Generators.persistent_list_of[U8](
        Generators.u8()
        where to = 0)
    let rnd = Randomness(Time.millis())
    for i in Range[USize].till(0, 100) do
      let sample = gen.generate(rnd)?
      h.assert_eq[USize](sample.size(), 0, "non-empty list created")
    end

class \nodoc\ iso _PersistentListOfMaxTest is UnitTest
  fun name(): String => "Gen/persistent_list_of_max"

  fun apply(h: TestHelper) ? =>
    let rnd = Randomness(Time.millis())
    for size in Range[USize].till(1, 50) do
      let gen =
        Generators.persistent_list_of[U8](
          Generators.u8()
          where to = size)
      let sample = gen.generate(rnd)?
      h.assert_true(sample.size() <= size, "generated list is too big")
    end

class \nodoc\ iso _PersistentListOfMinTest is UnitTest
  fun name(): String => "Gen/persistent_list_of_min"

  fun apply(h: TestHelper) ? =>
    let gen =
      Generators.persistent_list_of[U8](
        Generators.u8()
        where from = 1)
    let rnd = Randomness(Time.millis())
    for i in Range[USize].till(0, 100) do
      let sample = gen.generate(rnd)?
      h.assert_true(
        sample.size() >= 1,
        "empty list created with from = 1")
    end

class \nodoc\ iso _PersistentSetIsOfIdentityTest is UnitTest
  fun name(): String => "Gen/persistent_set_is_of_identity"

  fun apply(h: TestHelper) ? =>
    let gen =
      Generators.persistent_set_is_of[String](
        Generators.unit[String]("the highlander")
        where to = 100)
    let rnd = Randomness(Time.millis())
    let sample = gen.generate(rnd)?
    h.assert_true(
      sample.size() <= 1,
      "invalid persistent SetIs: size " + sample.size().string())

class \nodoc\ iso _PersistentSetOfEmptyTest is UnitTest
  fun name(): String => "Gen/persistent_set_of_empty"

  fun apply(h: TestHelper) ? =>
    let gen =
      Generators.persistent_set_of[U8](
        Generators.u8()
        where to = 0)
    let rnd = Randomness(Time.millis())
    for i in Range[USize].till(0, 100) do
      let sample = gen.generate(rnd)?
      h.assert_eq[USize](sample.size(), 0, "non-empty set created")
    end

class \nodoc\ iso _PersistentSetOfMaxTest is UnitTest
  fun name(): String => "Gen/persistent_set_of_max"

  fun apply(h: TestHelper) ? =>
    let rnd = Randomness(Time.millis())
    for size in Range[USize].till(1, U8.max_value().usize()) do
      let gen =
        Generators.persistent_set_of[U8](
          Generators.u8()
          where to = size)
      let sample = gen.generate(rnd)?
      h.assert_true(sample.size() <= size, "generated set is too big")
    end

class \nodoc\ iso _PersistentSetOfMinTest is UnitTest
  fun name(): String => "Gen/persistent_set_of_min"

  fun apply(h: TestHelper) ? =>
    let gen =
      Generators.persistent_set_of[U8](
        Generators.u8()
        where from = 1)
    let rnd = Randomness(Time.millis())
    for i in Range[USize].till(0, 100) do
      let sample = gen.generate(rnd)?
      h.assert_true(
        sample.size() >= 1,
        "empty set created with from = 1")
    end

class \nodoc\ iso _PersistentSetIsOfEmptyTest is UnitTest
  fun name(): String => "Gen/persistent_set_is_of_empty"

  fun apply(h: TestHelper) ? =>
    let gen =
      Generators.persistent_set_is_of[U8](
        Generators.u8()
        where to = 0)
    let rnd = Randomness(Time.millis())
    for i in Range[USize].till(0, 100) do
      let sample = gen.generate(rnd)?
      h.assert_eq[USize](sample.size(), 0, "non-empty SetIs created")
    end

class \nodoc\ iso _PersistentSetIsOfMaxTest is UnitTest
  fun name(): String => "Gen/persistent_set_is_of_max"

  fun apply(h: TestHelper) ? =>
    let rnd = Randomness(Time.millis())
    for size in Range[USize].till(1, U8.max_value().usize()) do
      let gen =
        Generators.persistent_set_is_of[U8](
          Generators.u8()
          where to = size)
      let sample = gen.generate(rnd)?
      h.assert_true(sample.size() <= size, "generated SetIs is too big")
    end

class \nodoc\ iso _PersistentSetIsOfMinTest is UnitTest
  fun name(): String => "Gen/persistent_set_is_of_min"

  fun apply(h: TestHelper) ? =>
    let gen =
      Generators.persistent_set_is_of[U8](
        Generators.u8()
        where from = 1)
    let rnd = Randomness(Time.millis())
    for i in Range[USize].till(0, 100) do
      let sample = gen.generate(rnd)?
      h.assert_true(
        sample.size() >= 1,
        "empty SetIs created with from = 1")
    end

class \nodoc\ iso _PersistentMapOfIdentityTest is UnitTest
  fun name(): String => "Gen/persistent_map_of_identity"

  fun apply(h: TestHelper) ? =>
    let rnd = Randomness(Time.millis())
    let gen =
      Generators.persistent_map_of[String, U8](
        Generators.zip2[String, U8](
          Generators.repeatedly[String](
            {(): String^ =>
              let s = recover String.create(14) end
              s.add("the highlander")
              consume s
            }),
          Generators.u8())
        where to = 100)
    let sample = gen.generate(rnd)?
    h.assert_true(sample.size() <= 1)

class \nodoc\ iso _PersistentMapIsOfIdentityTest is UnitTest
  fun name(): String => "Gen/persistent_map_is_of_identity"

  fun apply(h: TestHelper) ? =>
    let rnd = Randomness(Time.millis())
    let gen =
      Generators.persistent_map_is_of[String, U8](
        Generators.zip2[String, U8](
          Generators.unit[String]("the highlander"),
          Generators.u8())
        where to = 100)
    let sample = gen.generate(rnd)?
    h.assert_true(sample.size() <= 1)

class \nodoc\ iso _PersistentMapOfEmptyTest is UnitTest
  fun name(): String => "Gen/persistent_map_of_empty"

  fun apply(h: TestHelper) ? =>
    let gen =
      Generators.persistent_map_of[U8, U8](
        Generators.zip2[U8, U8](
          Generators.u8(),
          Generators.u8())
        where to = 0)
    let rnd = Randomness(Time.millis())
    let sample = gen.generate(rnd)?
    h.assert_eq[USize](sample.size(), 0, "non-empty map created")

class \nodoc\ iso _PersistentMapOfMaxTest is UnitTest
  fun name(): String => "Gen/persistent_map_of_max"

  fun apply(h: TestHelper) ? =>
    let rnd = Randomness(Time.millis())
    for size in Range[USize].till(1, U8.max_value().usize()) do
      let gen =
        Generators.persistent_map_of[U8, U8](
          Generators.zip2[U8, U8](
            Generators.u8(),
            Generators.u8())
          where to = size)
      let sample = gen.generate(rnd)?
      h.assert_true(sample.size() <= size, "generated map is too big")
    end

class \nodoc\ iso _PersistentMapOfMinTest is UnitTest
  fun name(): String => "Gen/persistent_map_of_min"

  fun apply(h: TestHelper) ? =>
    let gen =
      Generators.persistent_map_of[U8, U8](
        Generators.zip2[U8, U8](
          Generators.u8(),
          Generators.u8())
        where from = 1)
    let rnd = Randomness(Time.millis())
    for i in Range[USize].till(0, 100) do
      let sample = gen.generate(rnd)?
      h.assert_true(
        sample.size() >= 1,
        "empty map created with from = 1")
    end

class \nodoc\ iso _PersistentMapIsOfEmptyTest is UnitTest
  fun name(): String => "Gen/persistent_map_is_of_empty"

  fun apply(h: TestHelper) ? =>
    let gen =
      Generators.persistent_map_is_of[U8, U8](
        Generators.zip2[U8, U8](
          Generators.u8(),
          Generators.u8())
        where to = 0)
    let rnd = Randomness(Time.millis())
    let sample = gen.generate(rnd)?
    h.assert_eq[USize](sample.size(), 0, "non-empty MapIs created")

class \nodoc\ iso _PersistentMapIsOfMaxTest is UnitTest
  fun name(): String => "Gen/persistent_map_is_of_max"

  fun apply(h: TestHelper) ? =>
    let rnd = Randomness(Time.millis())
    for size in Range[USize].till(1, U8.max_value().usize()) do
      let gen =
        Generators.persistent_map_is_of[U8, U8](
          Generators.zip2[U8, U8](
            Generators.u8(),
            Generators.u8())
          where to = size)
      let sample = gen.generate(rnd)?
      h.assert_true(sample.size() <= size, "generated MapIs is too big")
    end

class \nodoc\ iso _PersistentMapIsOfMinTest is UnitTest
  fun name(): String => "Gen/persistent_map_is_of_min"

  fun apply(h: TestHelper) ? =>
    let gen =
      Generators.persistent_map_is_of[U8, U8](
        Generators.zip2[U8, U8](
          Generators.u8(),
          Generators.u8())
        where from = 1)
    let rnd = Randomness(Time.millis())
    for i in Range[USize].till(0, 100) do
      let sample = gen.generate(rnd)?
      h.assert_true(
        sample.size() >= 1,
        "empty MapIs created with from = 1")
    end

// --- Replay determinism test ---
class \nodoc\ iso _ReplayDeterminismTest is UnitTest
  fun name(): String => "replay/determinism"

  fun apply(h: TestHelper) ? =>
    let gen = Generators.u32(0, 1000)
    let rnd = Randomness(42)
    rnd._start_recording()
    let v1 = gen.generate(rnd)?
    let choices = rnd._get_choices()

    let rnd2 = Randomness(0)
    rnd2._replay(choices)
    let v2 = gen.generate(rnd2)?

    h.assert_eq[U32](v1, v2)

// --- Boolean-per-element structure test ---
class \nodoc\ iso _BooleanPerElementStructureTest is UnitTest
  fun name(): String => "structure/boolean_per_element"

  fun apply(h: TestHelper) ? =>
    let gen =
      Generators.array_of[U8](Generators.u8() where from = 0, to = 5)
    let rnd = Randomness(42)
    rnd._start_recording()
    let arr = gen.generate(rnd)?
    let choices: Array[_Choice val] val = rnd._get_choices()
    let spans: Array[_Span val] val = rnd._get_spans()

    var bool_count: USize = 0
    var int_count: USize = 0
    for choice in choices.values() do
      match choice
      | let _: _BoolChoice => bool_count = bool_count + 1
      | let _: _IntChoice => int_count = int_count + 1
      end
    end

    h.assert_true(
      bool_count >= arr.size(),
      "expected at least " + arr.size().string() +
        " bool choices, got " + bool_count.string())

    h.assert_eq[USize](int_count, arr.size())

    h.assert_true(
      spans.size() >= arr.size(),
      "expected at least " + arr.size().string() +
        " spans, got " + spans.size().string())

    for span in spans.values() do
      h.assert_true(
        span.label is SpanElement,
        "expected SpanElement label, got " + span.label.string())
    end

// --- Shrinker unit tests with hand-constructed choice sequences ---
class \nodoc\ iso _ShrinkerDeleteSpanTest is UnitTest
  fun name(): String => "shrinker/delete_span"

  fun apply(h: TestHelper) ? =>
    let choices: Array[_Choice val] val =
      [_IntChoice(10, 0, 100, 0); _IntChoice(20, 0, 100, 0)]
    let spans: Array[_Span val] val =
      [_Span(0, 2, SpanShuffle, false)]
    let shrinker = _Shrinker(choices, spans)
    let candidates = shrinker.candidates()

    h.assert_true(candidates.has_next())
    let candidate = candidates.next()?
    h.assert_eq[USize](candidate.size(), 0)

class \nodoc\ iso _ShrinkerLowerChoicesTest is UnitTest
  fun name(): String => "shrinker/lower_choices"

  fun apply(h: TestHelper) ? =>
    let choices: Array[_Choice val] val =
      [_IntChoice(100, 0, 100, 0)]
    let spans: Array[_Span val] val =
      recover val Array[_Span val] end
    let shrinker = _Shrinker(choices, spans)
    let candidates = shrinker.candidates()

    h.assert_true(candidates.has_next())
    let c1 = candidates.next()?
    h.assert_eq[USize](c1.size(), 1)
    match c1(0)?
    | let ic: _IntChoice =>
      h.assert_eq[I128](ic.value, 50)
    else
      h.fail("expected IntChoice")
    end

class \nodoc\ iso _ShrinkerConvergenceLoopTest is UnitTest
  fun name(): String => "shrinker/convergence_loop"

  fun apply(h: TestHelper) ? =>
    let choices: Array[_Choice val] val =
      [_IntChoice(100, 0, 100, 0)]
    let spans: Array[_Span val] val =
      recover val Array[_Span val] end
    let shrinker =
      _Shrinker(choices, spans where max_reductions = 10)
    let candidates = shrinker.candidates()

    h.assert_true(candidates.has_next())
    let c1 = candidates.next()?
    let new_spans: Array[_Span val] val =
      recover val Array[_Span val] end
    shrinker.accept(c1, new_spans)

    var found_25 = false
    var count: USize = 0
    while candidates.has_next() and (count < 20) do
      let c = candidates.next()?
      match try c(0)? end
      | let ic: _IntChoice =>
        if ic.value == 25 then
          found_25 = true
          break
        end
      end
      count = count + 1
    end
    h.assert_true(found_25, "convergence loop should produce value 25")

class \nodoc\ iso _ShrinkerRedistributeTest is UnitTest
  fun name(): String => "shrinker/redistribute"

  fun apply(h: TestHelper) ? =>
    let choices: Array[_Choice val] val =
      [_IntChoice(80, 0, 100, 0); _IntChoice(20, 0, 100, 0)]
    let spans: Array[_Span val] val =
      recover val Array[_Span val] end
    let shrinker = _Shrinker(choices, spans)
    let candidates = shrinker.candidates()

    var found = false
    var count: USize = 0
    while candidates.has_next() and (count < 50) do
      let c = candidates.next()?
      if c.size() == 2 then
        match (c(0)?, c(1)?)
        | (let a: _IntChoice, let b: _IntChoice) =>
          if (a.value == 0) and (b.value == 100) then
            found = true
            break
          end
        end
      end
      count = count + 1
    end
    h.assert_true(found, "redistribute should produce (0, 100)")

class \nodoc\ iso _ShrinkerRedistributeU128Test is UnitTest
  fun name(): String => "shrinker/redistribute_u128"

  fun apply(h: TestHelper) ? =>
    let choices: Array[_Choice val] val =
      [_U128Choice(80, 0, 100, 0); _U128Choice(20, 0, 100, 0)]
    let spans: Array[_Span val] val =
      recover val Array[_Span val] end
    let shrinker = _Shrinker(choices, spans)
    let candidates = shrinker.candidates()

    var found = false
    var count: USize = 0
    while candidates.has_next() and (count < 50) do
      let c = candidates.next()?
      if c.size() == 2 then
        match (c(0)?, c(1)?)
        | (let a: _U128Choice, let b: _U128Choice) =>
          if (a.value == 0) and (b.value == 100) then
            found = true
            break
          end
        end
      end
      count = count + 1
    end
    h.assert_true(found, "redistribute should produce (0, 100)")

class \nodoc\ iso _ShrinkerShortenEmptyTest is UnitTest
  fun name(): String => "shrinker/shorten_empty"

  fun apply(h: TestHelper) =>
    let choices: Array[_Choice val] val =
      recover val Array[_Choice val] end
    let spans: Array[_Span val] val =
      recover val Array[_Span val] end
    let shrinker = _Shrinker(choices, spans)
    let iter = _ShortenIter(shrinker)
    h.assert_false(iter.has_next())

class \nodoc\ iso _ShrinkerShortenTest is UnitTest
  fun name(): String => "shrinker/shorten"

  fun apply(h: TestHelper) ? =>
    let choices: Array[_Choice val] val =
      [ _IntChoice(10, 0, 100, 0)
        _IntChoice(20, 0, 100, 0)
        _IntChoice(30, 0, 100, 0)
        _IntChoice(40, 0, 100, 0) ]
    let spans: Array[_Span val] val =
      recover val Array[_Span val] end
    let shrinker = _Shrinker(choices, spans where max_reductions = 1)
    let iter = _ShortenIter(shrinker)

    h.assert_true(iter.has_next())
    let c1 = iter.next()?
    h.assert_eq[USize](c1.size(), 3)

    h.assert_true(iter.has_next())
    let c2 = iter.next()?
    h.assert_eq[USize](c2.size(), 1)

    h.assert_false(iter.has_next())

class \nodoc\ iso _ShrinkerSortSpansTest is UnitTest
  fun name(): String => "shrinker/sort_spans"

  fun apply(h: TestHelper) ? =>
    let choices: Array[_Choice val] val =
      [ _IntChoice(50, 0, 100, 0)
        _IntChoice(60, 0, 100, 0)
        _IntChoice(10, 0, 100, 0)
        _IntChoice(20, 0, 100, 0) ]
    let spans: Array[_Span val] val =
      [_Span(0, 2, SpanElement, false); _Span(2, 4, SpanElement, false)]
    let shrinker = _Shrinker(choices, spans where max_reductions = 1)
    let iter = _SortSpansIter(shrinker)

    h.assert_true(iter.has_next())
    let candidate = iter.next()?
    h.assert_eq[USize](candidate.size(), 4)

    match candidate(0)?
    | let ic: _IntChoice => h.assert_eq[I128](ic.value, 10)
    else h.fail("expected IntChoice at 0")
    end
    match candidate(1)?
    | let ic: _IntChoice => h.assert_eq[I128](ic.value, 20)
    else h.fail("expected IntChoice at 1")
    end
    match candidate(2)?
    | let ic: _IntChoice => h.assert_eq[I128](ic.value, 50)
    else h.fail("expected IntChoice at 2")
    end
    match candidate(3)?
    | let ic: _IntChoice => h.assert_eq[I128](ic.value, 60)
    else h.fail("expected IntChoice at 3")
    end

class \nodoc\ iso _ShrinkerBoolLoweringTest is UnitTest
  fun name(): String => "shrinker/bool_lowering"

  fun apply(h: TestHelper) ? =>
    let choices: Array[_Choice val] val =
      [_BoolChoice(true)]
    let spans: Array[_Span val] val =
      recover val Array[_Span val] end
    let shrinker = _Shrinker(choices, spans)
    let iter = _LowerChoicesIter(shrinker)

    h.assert_true(iter.has_next())
    let candidate = iter.next()?
    h.assert_eq[USize](candidate.size(), 1)
    match candidate(0)?
    | let bc: _BoolChoice =>
      h.assert_false(bc.value)
    else
      h.fail("expected BoolChoice")
    end

class \nodoc\ iso _ShrinkerForcedBoolSkipTest is UnitTest
  fun name(): String => "shrinker/forced_bool_skip"

  fun apply(h: TestHelper) =>
    let choices: Array[_Choice val] val =
      [_BoolChoice(true, true)]
    let spans: Array[_Span val] val =
      recover val Array[_Span val] end
    let shrinker = _Shrinker(choices, spans)
    let iter = _LowerChoicesIter(shrinker)

    h.assert_false(iter.has_next())

class \nodoc\ iso _ShrinkerLowerU128Test is UnitTest
  fun name(): String => "shrinker/lower_u128"

  fun apply(h: TestHelper) ? =>
    let choices: Array[_Choice val] val =
      [_U128Choice(U128(100), 0, 100, 0)]
    let spans: Array[_Span val] val =
      recover val Array[_Span val] end
    let shrinker = _Shrinker(choices, spans)
    let iter = _LowerChoicesIter(shrinker)

    h.assert_true(iter.has_next())
    let candidate = iter.next()?
    h.assert_eq[USize](candidate.size(), 1)
    match candidate(0)?
    | let uc: _U128Choice =>
      h.assert_eq[U128](uc.value, 50)
    else
      h.fail("expected U128Choice")
    end

class \nodoc\ iso _ShrinkerLowerFloatTest is UnitTest
  fun name(): String => "shrinker/lower_float"

  fun apply(h: TestHelper) ? =>
    let choices: Array[_Choice val] val =
      [_FloatChoice(100.0, 0.0, 100.0)]
    let spans: Array[_Span val] val =
      recover val Array[_Span val] end
    let shrinker = _Shrinker(choices, spans)
    let iter = _LowerChoicesIter(shrinker)

    // First candidate is the target (0.0), not a midpoint.
    h.assert_true(iter.has_next())
    let c1 = iter.next()?
    h.assert_eq[USize](c1.size(), 1)
    match c1(0)?
    | let fc: _FloatChoice =>
      h.assert_eq[F64](fc.value, 0.0)
      h.assert_eq[F64](fc.min, 0.0)
      h.assert_eq[F64](fc.max, 100.0)
    else
      h.fail("expected FloatChoice")
    end

    // Simulate rejection (shrinker baseline unchanged).
    // Second candidate is the binary-search midpoint (50.0).
    h.assert_true(iter.has_next())
    let c2 = iter.next()?
    match c2(0)?
    | let fc: _FloatChoice =>
      h.assert_eq[F64](fc.value, 50.0)
    else
      h.fail("expected FloatChoice")
    end

class \nodoc\ iso _ShrinkerLowerFloatNaNTest is UnitTest
  """
  A NaN float choice should enter the lowering pass and try the target.
  """
  fun name(): String => "shrinker/lower_float_nan"

  fun apply(h: TestHelper) ? =>
    let nan = F64(0) / F64(0)
    let choices: Array[_Choice val] val =
      [_FloatChoice(nan, -1e10, 1e10)]
    let spans: Array[_Span val] val =
      recover val Array[_Span val] end
    let shrinker = _Shrinker(choices, spans)
    let iter = _LowerChoicesIter(shrinker)

    h.assert_true(iter.has_next())
    let c1 = iter.next()?
    match c1(0)?
    | let fc: _FloatChoice =>
      h.assert_eq[F64](fc.value, 0.0)
    else
      h.fail("expected FloatChoice")
    end

class \nodoc\ iso _ShrinkerLowerFloatInfTest is UnitTest
  """
  An infinite float choice should try the target and not loop on
  infinite midpoints.
  """
  fun name(): String => "shrinker/lower_float_inf"

  fun apply(h: TestHelper) ? =>
    let inf = F64(1) / F64(0)
    let choices: Array[_Choice val] val =
      [_FloatChoice(inf, 0, F64.max_value())]
    let spans: Array[_Span val] val =
      recover val Array[_Span val] end
    let shrinker = _Shrinker(choices, spans)
    let iter = _LowerChoicesIter(shrinker)

    // First candidate: the target (0.0).
    h.assert_true(iter.has_next())
    let c1 = iter.next()?
    match c1(0)?
    | let fc: _FloatChoice =>
      h.assert_eq[F64](fc.value, 0.0)
    else
      h.fail("expected FloatChoice")
    end

    // Simulate rejection. Binary search midpoint is inf; search should
    // end rather than looping.
    h.assert_true(iter.has_next())
    let c2 = iter.next()?
    match c2(0)?
    | let fc: _FloatChoice =>
      h.assert_true(
        not fc.value.finite(),
        "second candidate should be the non-finite midpoint")
    else
      h.fail("expected FloatChoice")
    end

    // Search should be exhausted after the non-finite midpoint.
    h.assert_false(iter.has_next())

class \nodoc\ iso _ShrinkerLowerFloatNonZeroTargetTest is UnitTest
  """
  When generator bounds exclude 0, the target is the bound closest to 0.
  """
  fun name(): String => "shrinker/lower_float_nonzero_target"

  fun apply(h: TestHelper) ? =>
    let choices: Array[_Choice val] val =
      [_FloatChoice(100.0, 5.0, 200.0)]
    let spans: Array[_Span val] val =
      recover val Array[_Span val] end
    let shrinker = _Shrinker(choices, spans)
    let iter = _LowerChoicesIter(shrinker)

    // First candidate is the clamped target (5.0), not 0.0.
    h.assert_true(iter.has_next())
    let c1 = iter.next()?
    match c1(0)?
    | let fc: _FloatChoice =>
      h.assert_eq[F64](fc.value, 5.0)
    else
      h.fail("expected FloatChoice")
    end

class \nodoc\ iso _ShrinkerDeleteDiscardedSpanTest is UnitTest
  fun name(): String => "shrinker/delete_discarded_span"

  fun apply(h: TestHelper) ? =>
    let choices: Array[_Choice val] val =
      [ _IntChoice(10, 0, 100, 0)
        _IntChoice(20, 0, 100, 0)
        _IntChoice(30, 0, 100, 0)
        _IntChoice(40, 0, 100, 0) ]
    let spans: Array[_Span val] val =
      [ _Span(0, 2, SpanFilter, true)
        _Span(2, 4, SpanElement, false) ]
    let shrinker = _Shrinker(choices, spans)
    let iter = _DeleteSpansIter(shrinker)

    h.assert_true(iter.has_next())
    let candidate = iter.next()?
    h.assert_eq[USize](candidate.size(), 2)
    match candidate(0)?
    | let ic: _IntChoice => h.assert_eq[I128](ic.value, 10)
    else h.fail("expected IntChoice at 0")
    end

    h.assert_false(iter.has_next())

class \nodoc\ iso _ShrinkerSortSpansLengthTest is UnitTest
  fun name(): String => "shrinker/sort_spans_length"

  fun apply(h: TestHelper) ? =>
    let choices: Array[_Choice val] val =
      [ _IntChoice(1, 0, 100, 0)
        _IntChoice(2, 0, 100, 0)
        _IntChoice(3, 0, 100, 0)
        _IntChoice(4, 0, 100, 0)
        _IntChoice(5, 0, 100, 0) ]
    let spans: Array[_Span val] val =
      [_Span(0, 3, SpanElement, false); _Span(3, 5, SpanElement, false)]
    let shrinker = _Shrinker(choices, spans where max_reductions = 1)
    let iter = _SortSpansIter(shrinker)

    h.assert_true(iter.has_next())
    let candidate = iter.next()?
    h.assert_eq[USize](candidate.size(), 5)

    match candidate(0)?
    | let ic: _IntChoice => h.assert_eq[I128](ic.value, 4)
    else h.fail("expected IntChoice at 0")
    end
    match candidate(1)?
    | let ic: _IntChoice => h.assert_eq[I128](ic.value, 5)
    else h.fail("expected IntChoice at 1")
    end
    match candidate(2)?
    | let ic: _IntChoice => h.assert_eq[I128](ic.value, 1)
    else h.fail("expected IntChoice at 2")
    end

class \nodoc\ iso _ShrinkerRejectIdenticalTest is UnitTest
  fun name(): String => "shrinker/reject_identical"

  fun apply(h: TestHelper) =>
    let choices: Array[_Choice val] val =
      [_IntChoice(50, 0, 100, 0); _IntChoice(30, 0, 100, 0)]
    let spans: Array[_Span val] val =
      [_Span(0, 1, SpanElement, false); _Span(1, 2, SpanElement, false)]
    let shrinker = _Shrinker(choices, spans)

    shrinker.accept(choices, spans)
    h.assert_eq[USize](
      shrinker.reductions(),
      0,
      "identical candidate should not count as a reduction")
    h.assert_true(
      _ChoiceSeqEq(shrinker.current_choices(), choices),
      "baseline should be unchanged after rejecting identical candidate")

    let different: Array[_Choice val] val =
      [_IntChoice(25, 0, 100, 0); _IntChoice(30, 0, 100, 0)]
    shrinker.accept(different, spans)
    h.assert_eq[USize](
      shrinker.reductions(),
      1,
      "different candidate should count as a reduction")
    h.assert_true(
      _ChoiceSeqEq(shrinker.current_choices(), different),
      "baseline should update to the accepted candidate")

class \nodoc\ iso _ShrinkerLowerFloatStallTest is UnitTest
  fun name(): String => "shrinker/lower_float_stall"

  fun apply(h: TestHelper) =>
    let inf = F64.from_bits(0x7FF0_0000_0000_0000)
    let choices: Array[_Choice val] val =
      [_FloatChoice(inf, 0.0, F64.max_value())]
    let spans: Array[_Span val] val =
      [_Span(0, 1, SpanElement, false)]
    let shrinker = _Shrinker(choices, spans)
    let iter = _LowerChoicesIter(shrinker)

    var count: USize = 0
    while iter.has_next() do
      try
        iter.next()?
        count = count + 1
        if count > 200 then
          h.fail("lower-float iterator did not terminate")
          return
        end
      else
        break
      end
    end
    h.assert_eq[USize](
      count,
      2,
      "should produce target then one stalled midpoint")

// --- Serializer tests ---
class \nodoc\ iso _SerializerRoundTripAllTypesTest is UnitTest
  fun name(): String => "serializer/round_trip_all_types"

  fun apply(h: TestHelper) ? =>
    let choices: Array[_Choice val] val =
      [ _IntChoice(42, 0, 100, 0)
        _BoolChoice(true)
        _U128Choice(U128(999), 0, U128.max_value(), 0)
        _FloatChoice(3.14, -1e10, 1e10) ]
    let text: String val = _ChoiceSerializer.serialize(choices)
    let restored =
      _ChoiceSerializer.deserialize(text) as Array[_Choice val] val
    h.assert_eq[USize](restored.size(), 4)
    match restored(0)?
    | let ic: _IntChoice =>
      h.assert_eq[I128](ic.value, 42)
      h.assert_eq[I128](ic.min, 0)
      h.assert_eq[I128](ic.max, 100)
    else h.fail("expected IntChoice at 0")
    end
    match restored(1)?
    | let bc: _BoolChoice => h.assert_true(bc.value)
    else h.fail("expected BoolChoice at 1")
    end
    match restored(2)?
    | let uc: _U128Choice =>
      h.assert_eq[U128](uc.value, 999)
      h.assert_eq[U128](uc.max, U128.max_value())
    else h.fail("expected U128Choice at 2")
    end
    match restored(3)?
    | let fc: _FloatChoice =>
      h.assert_eq[F64](fc.value, 3.14)
      h.assert_eq[F64](fc.min, -1e10)
      h.assert_eq[F64](fc.max, 1e10)
    else h.fail("expected FloatChoice at 3")
    end

class \nodoc\ iso _SerializerEmptyArrayTest is UnitTest
  fun name(): String => "serializer/empty_array"

  fun apply(h: TestHelper) ? =>
    let choices: Array[_Choice val] val =
      recover val Array[_Choice val] end
    let text: String val = _ChoiceSerializer.serialize(choices)
    let restored =
      _ChoiceSerializer.deserialize(text) as Array[_Choice val] val
    h.assert_eq[USize](restored.size(), 0)

class \nodoc\ iso _SerializerBadHeaderTest is UnitTest
  fun name(): String => "serializer/bad_header"

  fun apply(h: TestHelper) =>
    match _ChoiceSerializer.deserialize("NOT_A_HEADER\n")
    | let _: Array[_Choice val] val =>
      h.fail("bad header should return None")
    end

class \nodoc\ iso _SerializerBadLineTest is UnitTest
  fun name(): String => "serializer/bad_line"

  fun apply(h: TestHelper) =>
    match _ChoiceSerializer.deserialize(
      "ponytest v1\nBAD_DATA\n")
    | let _: Array[_Choice val] val =>
      h.fail("bad line should return None")
    end

class \nodoc\ iso _SerializerFloatExactBitsTest is UnitTest
  fun name(): String => "serializer/float_exact_bits"

  fun apply(h: TestHelper) ? =>
    let choices: Array[_Choice val] val =
      [ _IntChoice(
        F64(3.14).bits().i128(),
        I128.min_value(),
        I128.max_value(),
        0) ]
    let text: String val = _ChoiceSerializer.serialize(choices)
    let restored =
      _ChoiceSerializer.deserialize(text) as Array[_Choice val] val
    match restored(0)?
    | let ic: _IntChoice =>
      let restored_f = F64.from_bits(ic.value.u64())
      h.assert_eq[F64](restored_f, 3.14)
    else h.fail("expected IntChoice")
    end

class \nodoc\ iso _SerializerNaNRoundTripTest is UnitTest
  fun name(): String => "serializer/nan_round_trip"

  fun apply(h: TestHelper) ? =>
    let nan_bits = (F64(0) / F64(0)).bits()
    let choices: Array[_Choice val] val =
      [ _IntChoice(
        nan_bits.i128(),
        I128.min_value(),
        I128.max_value(),
        0) ]
    let text: String val = _ChoiceSerializer.serialize(choices)
    let restored =
      _ChoiceSerializer.deserialize(text) as Array[_Choice val] val
    match restored(0)?
    | let ic: _IntChoice =>
      let restored_f = F64.from_bits(ic.value.u64())
      h.assert_true(restored_f.nan(), "NaN not preserved")
    else h.fail("expected IntChoice")
    end

class \nodoc\ iso _EncodeNameSafeCharsTest is UnitTest
  fun name(): String => "regression_db/encode_name/safe_chars"

  fun apply(h: TestHelper) =>
    let encoded = _RegressionDb._encode_name("simple_test-123")
    h.assert_eq[String](encoded, "simple_test-123")

class \nodoc\ iso _EncodeNameSpecialCharsTest is UnitTest
  fun name(): String => "regression_db/encode_name/special_chars"

  fun apply(h: TestHelper) =>
    let encoded = _RegressionDb._encode_name("test/with spaces!")
    h.assert_true(
      not encoded.contains("/"),
      "encoded name should not contain /")
    h.assert_true(
      not encoded.contains(" "),
      "encoded name should not contain spaces")

class \nodoc\ iso _EncodeNameUppercaseTest is UnitTest
  fun name(): String => "regression_db/encode_name/uppercase"

  fun apply(h: TestHelper) =>
    let foo_upper = _RegressionDb._encode_name("Foo")
    let foo_lower = _RegressionDb._encode_name("foo")
    h.assert_true(
      foo_upper != foo_lower,
      "Foo and foo should encode differently")
    h.assert_true(
      not foo_upper.contains("F"),
      "uppercase should be percent-encoded, not literal")
    h.assert_eq[String](foo_upper, "%46oo")

class \nodoc\ iso _RegressionDbHashInNameTest is UnitTest
  """
  A literal `#` in a property name must not collide with indexed
  filenames for another property.
  """
  var _dir: (FilePath | None) = None

  fun name(): String => "regression_db/hash_in_name_no_collision"

  fun ref apply(h: TestHelper) ? =>
    let dir = _TempDir(h.env)?
    _dir = dir
    let c_x: Array[_Choice val] val = [_IntChoice(1, 0, 10, 0)]
    let c_x2: Array[_Choice val] val = [_IntChoice(2, 0, 10, 0)]
    let c_xhash2: Array[_Choice val] val = [_IntChoice(99, 0, 100, 0)]

    _RegressionDb.save(dir, "x", c_x, h)
    _RegressionDb.save_indexed(dir, "x", 2, c_x2, h)
    _RegressionDb.save(dir, "x#2", c_xhash2, h)

    let loaded_x = _RegressionDb.load(dir, "x", h)
    h.assert_eq[USize](
      loaded_x.size(),
      2,
      "x should have 2 regressions (bare + indexed)")

    let loaded_xhash2 = _RegressionDb.load(dir, "x#2", h)
    h.assert_eq[USize](
      loaded_xhash2.size(),
      1,
      "x#2 should have 1 regression")
    match loaded_xhash2(0)?(0)?
    | let ic: _IntChoice =>
      h.assert_eq[I128](
        ic.value,
        99,
        "x#2 should load its own data, not x's indexed file")
    else h.fail("expected IntChoice")
    end

    _RegressionDb.clear(dir, "x#2", h)
    let after_x = _RegressionDb.load(dir, "x", h)
    h.assert_eq[USize](
      after_x.size(),
      2,
      "clearing x#2 must not affect x's regressions")

  fun ref tear_down(h: TestHelper) =>
    try (_dir as FilePath).remove() end

class \nodoc\ iso _RegressionDbCaseDistinctTest is UnitTest
  """
  Property names differing only in case must produce separate files.
  """
  var _dir: (FilePath | None) = None

  fun name(): String => "regression_db/case_distinct"

  fun ref apply(h: TestHelper) ? =>
    let dir = _TempDir(h.env)?
    _dir = dir
    let c_upper: Array[_Choice val] val = [_IntChoice(1, 0, 10, 0)]
    let c_lower: Array[_Choice val] val = [_IntChoice(2, 0, 10, 0)]

    _RegressionDb.save(dir, "Foo", c_upper, h)
    _RegressionDb.save(dir, "foo", c_lower, h)

    let loaded_upper = _RegressionDb.load(dir, "Foo", h)
    h.assert_eq[USize](loaded_upper.size(), 1)
    match loaded_upper(0)?(0)?
    | let ic: _IntChoice =>
      h.assert_eq[I128](
        ic.value,
        1,
        "Foo should load its own data")
    else h.fail("expected IntChoice")
    end

    let loaded_lower = _RegressionDb.load(dir, "foo", h)
    h.assert_eq[USize](loaded_lower.size(), 1)
    match loaded_lower(0)?(0)?
    | let ic: _IntChoice =>
      h.assert_eq[I128](
        ic.value,
        2,
        "foo should load its own data")
    else h.fail("expected IntChoice")
    end

    _RegressionDb.clear(dir, "Foo", h)
    let after = _RegressionDb.load(dir, "foo", h)
    h.assert_eq[USize](
      after.size(),
      1,
      "clearing Foo must not affect foo")

  fun ref tear_down(h: TestHelper) =>
    try (_dir as FilePath).remove() end

class \nodoc\ iso _RegressionDbTildeInNameTest is UnitTest
  """
  A property name containing `~` (the index separator) must not
  collide with indexed filenames for another property.
  """
  var _dir: (FilePath | None) = None

  fun name(): String => "regression_db/tilde_in_name_no_collision"

  fun ref apply(h: TestHelper) ? =>
    let dir = _TempDir(h.env)?
    _dir = dir
    let c_x: Array[_Choice val] val = [_IntChoice(1, 0, 10, 0)]
    let c_x2: Array[_Choice val] val = [_IntChoice(2, 0, 10, 0)]
    let c_xtilde: Array[_Choice val] val = [_IntChoice(77, 0, 100, 0)]

    _RegressionDb.save(dir, "x", c_x, h)
    _RegressionDb.save_indexed(dir, "x", 2, c_x2, h)
    _RegressionDb.save(dir, "x~2", c_xtilde, h)

    let loaded_x = _RegressionDb.load(dir, "x", h)
    h.assert_eq[USize](
      loaded_x.size(),
      2,
      "x should have 2 regressions (bare + indexed)")

    let loaded_xtilde = _RegressionDb.load(dir, "x~2", h)
    h.assert_eq[USize](
      loaded_xtilde.size(),
      1,
      "x~2 should have 1 regression")
    match loaded_xtilde(0)?(0)?
    | let ic: _IntChoice =>
      h.assert_eq[I128](
        ic.value,
        77,
        "x~2 should load its own data, not x's indexed file")
    else h.fail("expected IntChoice")
    end

    _RegressionDb.clear(dir, "x~2", h)
    let after_x = _RegressionDb.load(dir, "x", h)
    h.assert_eq[USize](
      after_x.size(),
      2,
      "clearing x~2 must not affect x's regressions")

  fun ref tear_down(h: TestHelper) =>
    try (_dir as FilePath).remove() end

class \nodoc\ iso _RegressionDbSaveLoadClearTest is UnitTest
  var _dir: (FilePath | None) = None

  fun name(): String => "regression_db/save_load_clear"

  fun ref apply(h: TestHelper) ? =>
    let dir = _TempDir(h.env)?
    _dir = dir
    let choices: Array[_Choice val] val =
      [_IntChoice(42, 0, 100, 0)]
    _RegressionDb.save(dir, "test_prop", choices, h)
    let loaded = _RegressionDb.load(dir, "test_prop", h)
    h.assert_eq[USize](loaded.size(), 1)
    let first = loaded(0)?
    h.assert_eq[USize](first.size(), 1)
    match first(0)?
    | let ic: _IntChoice =>
      h.assert_eq[I128](ic.value, 42)
    else h.fail("expected IntChoice")
    end
    _RegressionDb.clear(dir, "test_prop", h)
    let after_clear = _RegressionDb.load(dir, "test_prop", h)
    h.assert_eq[USize](after_clear.size(), 0)

  fun ref tear_down(h: TestHelper) =>
    try (_dir as FilePath).remove() end

class \nodoc\ iso _RegressionDbLoadMissingTest is UnitTest
  var _dir: (FilePath | None) = None

  fun name(): String => "regression_db/load_missing"

  fun ref apply(h: TestHelper) ? =>
    let dir = _TempDir(h.env)?
    _dir = dir
    let loaded = _RegressionDb.load(dir, "nonexistent", h)
    h.assert_eq[USize](loaded.size(), 0)

  fun ref tear_down(h: TestHelper) =>
    try (_dir as FilePath).remove() end

class \nodoc\ iso _RegressionDbCorruptDeletesTest is UnitTest
  var _dir: (FilePath | None) = None

  fun name(): String => "regression_db/corrupt_deletes"

  fun ref apply(h: TestHelper) ? =>
    let dir = _TempDir(h.env)?
    _dir = dir
    let file_path = dir.join("nonexistent.choices")?
    let file = CreateFile(file_path) as File
    file.print("CORRUPT_DATA")
    file.dispose()
    let loaded = _RegressionDb.load(dir, "nonexistent", h)
    h.assert_eq[USize](loaded.size(), 0)
    h.assert_false(file_path.exists(), "corrupt file should be deleted")

  fun ref tear_down(h: TestHelper) =>
    try (_dir as FilePath).remove() end

class \nodoc\ iso _RegressionDbCreatesDirTest is UnitTest
  var _dir: (FilePath | None) = None

  fun name(): String => "regression_db/creates_dir"

  fun ref apply(h: TestHelper) ? =>
    let parent = _TempDir(h.env)?
    _dir = parent
    let sub = parent.join("sub")?
    let choices: Array[_Choice val] val =
      [_IntChoice(1, 0, 10, 0)]
    _RegressionDb.save(sub, "test", choices, h)
    h.assert_true(sub.exists(), "db should create its directory")

  fun ref tear_down(h: TestHelper) =>
    try (_dir as FilePath).remove() end

primitive \nodoc\ _TempDir
  fun apply(env: Env): FilePath ? =>
    let auth = FileAuth(env.root)
    FilePath.mkdtemp(auth, "ponytest-property-")?

// --- Stateful property tests ---
primitive \nodoc\ _NoOp is Stringable
  fun string(): String => "no-op"

primitive \nodoc\ _Inc is Stringable
  fun string(): String => "inc"

primitive \nodoc\ _Dec is Stringable
  fun string(): String => "dec"

type _CounterCmd is (_Inc | _Dec)

class \nodoc\ iso _CounterProperty
  is StatefulProperty[USize, USize, _CounterCmd]
  fun name(): String => "stateful/counter/property"

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 50, seed' = 42)

  fun max_steps(): USize => 10

  fun initial_sut(): USize => 0

  fun initial_model(): USize => 0

  fun ref step(
    ctx: StatefulContext[USize, USize],
    rnd: Randomness,
    h: PropertyHelper)
    : StepResult[_CounterCmd]
  =>
    if rnd.bool() then
      ctx.sut = ctx.sut + 1
      ctx.model = ctx.model + 1
      _Inc
    else
      if ctx.sut > 0 then
        ctx.sut = ctx.sut - 1
        ctx.model = ctx.model - 1
      end
      _Dec
    end

  fun invariant(
    ctx: StatefulContext[USize, USize] box, h: PropertyHelper): Bool
  =>
    ctx.sut == ctx.model

  fun final_check(
    ctx: StatefulContext[USize, USize] box, h: PropertyHelper): Bool
  =>
    ctx.sut == ctx.model

class \nodoc\ iso _FailingCounterProperty
  is StatefulProperty[USize, USize, _CounterCmd]
  fun name(): String => "stateful/failing_counter/property"

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 50, seed' = 42,
      regression_db' = false)

  fun max_steps(): USize => 10

  fun initial_sut(): USize => 0

  fun initial_model(): USize => 0

  fun ref step(
    ctx: StatefulContext[USize, USize],
    rnd: Randomness,
    h: PropertyHelper)
    : StepResult[_CounterCmd]
  =>
    if rnd.bool() then
      ctx.sut = ctx.sut + 1
      ctx.model = ctx.model + 1
      _Inc
    else
      ctx.sut = ctx.sut + 1
      _Dec
    end

  fun invariant(
    ctx: StatefulContext[USize, USize] box, h: PropertyHelper): Bool
  =>
    ctx.sut == ctx.model

class \nodoc\ iso _SuccessfulStatefulPropertyTest is UnitTest
  fun name(): String => "stateful/counter/success"

  fun apply(h: TestHelper) ? =>
    _StatefulPropertyTest[USize, USize, _CounterCmd](
      _CounterProperty).apply(h)?

class \nodoc\ iso _StatefulMaxStepsZeroProperty
  is StatefulProperty[USize, USize, _NoOp]
  fun name(): String => "stateful/max_steps_zero/property"

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 5, seed' = 42)

  fun max_steps(): USize => 0

  fun initial_sut(): USize => 0

  fun initial_model(): USize => 0

  fun ref step(
    ctx: StatefulContext[USize, USize],
    rnd: Randomness,
    h: PropertyHelper)
    : StepResult[_NoOp]
  =>
    h.fail("step should never be called with max_steps = 0")
    _NoOp

class \nodoc\ iso _StatefulMaxStepsZeroTest is UnitTest
  fun name(): String => "stateful/max_steps_zero"

  fun apply(h: TestHelper) ? =>
    _StatefulPropertyTest[USize, USize, _NoOp](
      _StatefulMaxStepsZeroProperty).apply(h)?

class \nodoc\ iso _StatefulStepAlwaysRejectsProperty
  is StatefulProperty[USize, USize, _NoOp]
  fun name(): String => "stateful/step_always_rejects/property"

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 3, seed' = 42,
      max_generator_retries' = 2)

  fun max_steps(): USize => 5

  fun initial_sut(): USize => 0

  fun initial_model(): USize => 0

  fun ref step(
    ctx: StatefulContext[USize, USize],
    rnd: Randomness,
    h: PropertyHelper)
    : StepResult[_NoOp]
  =>
    StepReject

class \nodoc\ iso _StatefulStepRetriesProperty
  is StatefulProperty[USize, USize, _NoOp]
  """
  Step rejects on the first call, succeeds on all subsequent calls.
  Exercises the retry path: the first sample is discarded and a fresh
  one starts.
  """
  var _first_step: Bool = true

  fun name(): String => "stateful/step_retries/property"

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 5, seed' = 42,
      max_generator_retries' = 3, regression_db' = false)

  fun max_steps(): USize => 3

  fun initial_sut(): USize => 0

  fun initial_model(): USize => 0

  fun ref step(
    ctx: StatefulContext[USize, USize],
    rnd: Randomness,
    h: PropertyHelper)
    : StepResult[_NoOp]
  =>
    if _first_step then
      _first_step = false
      return StepReject
    end
    _NoOp

class \nodoc\ iso _StatefulFinalCheckFailureProperty
  is StatefulProperty[USize, USize, _NoOp]
  fun name(): String => "stateful/final_check_failure/property"

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 5, seed' = 42,
      regression_db' = false)

  fun max_steps(): USize => 3

  fun initial_sut(): USize => 0

  fun initial_model(): USize => 0

  fun ref step(
    ctx: StatefulContext[USize, USize],
    rnd: Randomness,
    h: PropertyHelper)
    : StepResult[_NoOp]
  =>
    let v = rnd.usize(0, 10)
    ctx.sut = ctx.sut + v
    ctx.model = ctx.model + v
    _NoOp

  fun invariant(
    ctx: StatefulContext[USize, USize] box, h: PropertyHelper): Bool
  =>
    true

  fun final_check(
    ctx: StatefulContext[USize, USize] box, h: PropertyHelper): Bool
  =>
    false

class \nodoc\ iso _StatefulStepSutErrorProperty
  is StatefulProperty[USize, USize, _Inc]
  """
  Returns StepFail when the SUT reaches 3, exercising the step-failure
  path through shrinking.
  """
  fun name(): String => "stateful/step_sut_error/property"

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 50, seed' = 42,
      max_shrink_reductions' = 100,
      regression_db' = false)

  fun max_steps(): USize => 20

  fun initial_sut(): USize => 0

  fun initial_model(): USize => 0

  fun ref step(
    ctx: StatefulContext[USize, USize],
    rnd: Randomness,
    h: PropertyHelper)
    : StepResult[_Inc]
  =>
    ctx.sut = ctx.sut + 1
    ctx.model = ctx.model + 1
    if ctx.sut >= 3 then
      StepFail
    else
      _Inc
    end

class \nodoc\ iso _StatefulShrinkQualityProperty
  is StatefulProperty[USize, USize, _CounterCmd]
  fun name(): String => "stateful/shrink_quality/property"

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 50, seed' = 42,
      max_shrink_reductions' = 100,
      regression_db' = false)

  fun max_steps(): USize => 20

  fun initial_sut(): USize => 0

  fun initial_model(): USize => 0

  fun ref step(
    ctx: StatefulContext[USize, USize],
    rnd: Randomness,
    h: PropertyHelper)
    : StepResult[_CounterCmd]
  =>
    if rnd.bool() then
      ctx.sut = ctx.sut + 1
      ctx.model = ctx.model + 1
      _Inc
    else
      if ctx.sut > 0 then
        ctx.sut = ctx.sut - 1
        ctx.model = ctx.model - 1
      end
      _Dec
    end

  fun invariant(
    ctx: StatefulContext[USize, USize] box, h: PropertyHelper): Bool
  =>
    ctx.sut < 5

class \nodoc\ iso _MultiCommandProperty
  is StatefulProperty[USize, USize, _CounterCmd]
  fun name(): String => "stateful/multi_command/property"

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 20, seed' = 42)

  fun max_steps(): USize => 10

  fun initial_sut(): USize => 0

  fun initial_model(): USize => 0

  fun ref step(
    ctx: StatefulContext[USize, USize],
    rnd: Randomness,
    h: PropertyHelper)
    : StepResult[_CounterCmd]
  =>
    if rnd.bool() then
      ctx.sut = ctx.sut + 1
      ctx.model = ctx.model + 1
      _Inc
    else
      if ctx.sut > 0 then
        ctx.sut = ctx.sut - 1
        ctx.model = ctx.model - 1
      end
      _Dec
    end

  fun invariant(
    ctx: StatefulContext[USize, USize] box, h: PropertyHelper): Bool
  =>
    ctx.sut == ctx.model

class \nodoc\ iso _MultiCommandStatefulPropertyTest is UnitTest
  fun name(): String => "stateful/multi_command"

  fun apply(h: TestHelper) ? =>
    _StatefulPropertyTest[USize, USize, _CounterCmd](
      _MultiCommandProperty).apply(h)?

class \nodoc\ iso _AsyncStatefulProperty
  is StatefulProperty[USize, USize, _Inc]
  fun name(): String => "meta/async_stateful/property"

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 4, seed' = 42,
      regression_db' = false)

  fun max_steps(): USize => 3

  fun initial_sut(): USize => 0

  fun initial_model(): USize => 0

  fun ref step(
    ctx: StatefulContext[USize, USize],
    rnd: Randomness,
    h: PropertyHelper)
    : StepResult[_Inc]
  =>
    h.long_test(10_000_000_000)
    h.expect_action("step")
    ctx.sut = ctx.sut + 1
    ctx.model = ctx.model + 1
    h.complete_action("step")
    _Inc

  fun invariant(
    ctx: StatefulContext[USize, USize] box, h: PropertyHelper): Bool
  =>
    ctx.sut == ctx.model

  fun final_check(
    ctx: StatefulContext[USize, USize] box, h: PropertyHelper): Bool
  =>
    h.log("visit")
    true

class \nodoc\ iso _AsyncStatefulPropertyTest is UnitTest
  """
  Runs a sub-PonyTest with a stateful property that uses
  expect_action/complete_action, verifying the async completion
  path works for stateful properties.
  """
  fun name(): String => "stateful/async"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let list =
      object tag is TestList
        fun tag tests(test: PonyTest) =>
          test.stateful_property(_AsyncStatefulProperty)
      end
    let reporter = _SampleReporter(h, ["visit"; "visit"; "visit"; "visit"])
    PonyTest(_TestEnv(h, ["test"]), list, reporter)

// --- classify/tabulate/cover/collect property definitions ---
class \nodoc\ iso _ClassifyAllSameProperty is Property[U8]
  fun name(): String => "classify/single_dimension/property"

  fun gen(): Generator[U8] => Generators.u8(0, 10)

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 10, seed' = 1)

  fun ref property(sample: U8, h: PropertyHelper) =>
    h.classify("all")

class \nodoc\ iso _ClassifyMultiLabelProperty is Property[U8]
  fun name(): String => "classify/multi_label/property"

  fun gen(): Generator[U8] => Generators.u8(0, 1)

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 10, seed' = 1)

  fun ref property(sample: U8, h: PropertyHelper) =>
    h.classify("all")
    h.classify("duplicate")

class \nodoc\ iso _ClassifyAlphabeticalProperty is Property[U8]
  fun name(): String => "classify/alphabetical/property"

  fun gen(): Generator[U8] => Generators.u8(0, 10)

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 10, seed' = 1)

  fun ref property(sample: U8, h: PropertyHelper) =>
    h.classify("zebra")
    h.classify("apple")
    h.classify("mango")

class \nodoc\ iso _CoverSatisfiedProperty is Property[U8]
  fun name(): String => "cover/satisfied/property"

  fun gen(): Generator[U8] => Generators.u8(0, 1)

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 100, seed' = 1)

  fun ref property(sample: U8, h: PropertyHelper) =>
    h.cover(true, "always", 50.0)

class \nodoc\ iso _CoverUnsatisfiedProperty is Property[U8]
  fun name(): String => "cover/unsatisfied/property"

  fun gen(): Generator[U8] => Generators.u8(0, 100)

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 100, seed' = 1,
      regression_db' = false)

  fun ref property(sample: U8, h: PropertyHelper) =>
    h.cover(sample == 0, "zero", 90.0)

class \nodoc\ iso _CoverNoShrinkProperty is Property[U8]
  fun name(): String => "cover/no_shrink/property"

  fun gen(): Generator[U8] => Generators.u8(0, 10)

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 10, seed' = 1,
      regression_db' = false)

  fun ref property(sample: U8, h: PropertyHelper) =>
    h.cover(false, "impossible", 5.0)

class \nodoc\ iso _CoverAndClassifyProperty is Property[U8]
  fun name(): String => "cover/and_classify/property"

  fun gen(): Generator[U8] => Generators.u8(0, 1)

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 10, seed' = 1)

  fun ref property(sample: U8, h: PropertyHelper) =>
    h.classify("all")
    h.cover(true, "covered", 50.0)

class \nodoc\ iso _CoverLastWinsProperty is Property[U8]
  fun name(): String => "cover/last_wins/property"

  fun gen(): Generator[U8] => Generators.u8(0, 100)

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 100, seed' = 1)

  fun ref property(sample: U8, h: PropertyHelper) =>
    h.cover(false, "mid", 99.0)
    h.cover(sample > 50, "mid", 1.0)

class \nodoc\ iso _CollectStringableProperty is Property[U8]
  fun name(): String => "collect/stringable/property"

  fun gen(): Generator[U8] => Generators.unit[U8](42)

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 5, seed' = 1)

  fun ref property(sample: U8, h: PropertyHelper) =>
    h.collect(sample)

class \nodoc\ iso _TabulateSingleHeadingProperty is Property[U8]
  fun name(): String => "tabulate/single_heading/property"

  fun gen(): Generator[U8] => Generators.u8(0, 1)

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 10, seed' = 1)

  fun ref property(sample: U8, h: PropertyHelper) =>
    h.tabulate(
      "parity",
      if (sample %% 2) == 0 then "even" else "odd" end)

class \nodoc\ iso _TabulateMultipleHeadingsProperty is Property[U8]
  fun name(): String => "tabulate/multiple_headings/property"

  fun gen(): Generator[U8] => Generators.u8(0, 10)

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 10, seed' = 1)

  fun ref property(sample: U8, h: PropertyHelper) =>
    h.tabulate(
      "size",
      if sample < 5 then "small" else "large" end)
    h.tabulate(
      "parity",
      if (sample %% 2) == 0 then "even" else "odd" end)

class \nodoc\ iso _TabulateAndClassifyProperty is Property[U8]
  fun name(): String => "tabulate/and_classify/property"

  fun gen(): Generator[U8] => Generators.u8(0, 1)

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 10, seed' = 1)

  fun ref property(sample: U8, h: PropertyHelper) =>
    h.classify("flat")
    h.tabulate("grouped", "label")

class \nodoc\ iso _TabulateSameLabelDiffHeadingsProperty is Property[U8]
  fun name(): String => "tabulate/same_label_diff_headings/property"

  fun gen(): Generator[U8] => Generators.u8(0, 1)

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 10, seed' = 1)

  fun ref property(sample: U8, h: PropertyHelper) =>
    h.tabulate("alpha", "shared")
    h.tabulate("beta", "shared")

// --- Health check property definitions ---
class \nodoc\ iso _CleanProperty is Property[U8]
  fun name(): String => "health_check/clean/property"

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 10, seed' = 42)

  fun gen(): Generator[U8] => Generators.u8()

  fun ref property(arg1: U8, h: PropertyHelper) =>
    None

class \nodoc\ iso _DisabledCheckProperty is Property[U8]
  fun name(): String => "health_check/disabled/property"

  fun params(): PropertyParams =>
    PropertyParams(where
      num_samples' = 3,
      seed' = 42,
      max_sample_nanos' = 0)

  fun gen(): Generator[U8] => Generators.u8()

  fun ref property(arg1: U8, h: PropertyHelper) =>
    None

class \nodoc\ iso _AllDisabledCheckProperty is Property[U8]
  fun name(): String => "health_check/all_disabled/property"

  fun params(): PropertyParams =>
    PropertyParams(where
      num_samples' = 3,
      seed' = 42,
      max_filter_discard_ratio' = 0,
      max_choice_sequence_size' = 0,
      max_sample_nanos' = 0)

  fun gen(): Generator[U8] =>
    Generators.u8(0, 255)
      .filter({(u: U8): (U8^, Bool) => (u, (u % 20) == 0) })

  fun ref property(arg1: U8, h: PropertyHelper) =>
    None

// --- Multiple for_all test ---
class \nodoc\ iso _MultipleForAllTest is UnitTest
  fun name(): String => "pony_test/multiple_for_all"

  fun apply(h: TestHelper) ? =>
    h.for_all[U8](recover val Generators.u8(0, 10) end)(
      {(u, h) => h.assert_true(u <= 10) })?
    h.for_all[U8](recover val Generators.u8(0, 5) end)(
      {(u, h) => h.assert_true(u <= 5) })?

// --- Direct property execution tests ---
// These construct _PropertyExec directly and drive the sample loop,
// verifying failure detection, shrinking, coverage, and health checks
// without going through PonyTest.
class \nodoc\ iso _DirectErroringPropertyTest is UnitTest
  fun name(): String => "property/direct/erroring"

  fun apply(h: TestHelper) =>
    let prop = _ErroringProperty
    let params = prop.params()
    let exec = _PropertyExec[U8](consume prop, params, h, h.env)
    let ph = PropertyHelper._create(h, 0)
    exec.run_sample(ph)
    h.assert_false(
      exec.last_sample_passed(),
      "erroring property should fail")

class \nodoc\ iso _DirectErroringGeneratorTest is UnitTest
  fun name(): String => "property/direct/erroring_generator"

  fun apply(h: TestHelper) =>
    let prop = _ErroringGeneratorProperty
    let params = prop.params()
    let exec = _PropertyExec[String](consume prop, params, h, h.env)
    let ph = PropertyHelper._create(h, 0)
    exec.run_sample(ph)
    h.assert_true(
      exec.has_error(),
      "erroring generator should set has_error")
    h.assert_true(
      exec.error_message().contains("Unable to generate"),
      "error message should mention generation failure")

class \nodoc\ iso _DirectSometimesErroringGeneratorTest is UnitTest
  fun name(): String => "property/direct/sometimes_erroring_generator"

  fun apply(h: TestHelper) =>
    let prop = _SometimesErroringGeneratorProperty
    let params = prop.params()
    let exec = _PropertyExec[String](consume prop, params, h, h.env)
    let ph = PropertyHelper._create(h, 0)
    var all_passed = true
    while exec.has_more_samples() do
      exec.run_sample(ph)
      if exec.has_error() then
        all_passed = false
        break
      end
      if not exec.last_sample_passed() then
        all_passed = false
        break
      end
      exec.sample_passed()
    end
    h.assert_true(
      all_passed,
      "sometimes-erroring generator should complete all samples")

class \nodoc\ iso _DirectNaNTargetTest is UnitTest
  """
  _PropertyExec.target returns false for a NaN score and true for
  valid scores.
  """
  fun name(): String => "property/direct/nan_target"

  fun apply(h: TestHelper) =>
    let prop = _SuccessfulProperty
    let params = PropertyParams(where num_samples' = 10)
    let exec = _PropertyExec[U8](consume prop, params, h, h.env)
    let ph = PropertyHelper._create(h, 0)
    exec.run_sample(ph)
    exec.sample_passed()

    h.assert_true(exec.target(5.0, "a"), "valid score should return true")
    h.assert_false(exec.target(F64(0) / F64(0), "a"), "NaN should return false")
    h.assert_true(exec.target(10.0, "a"), "valid score after NaN should work")

class \nodoc\ iso _DirectFailingStatefulTest is UnitTest
  fun name(): String => "stateful/direct/failing_counter"

  fun apply(h: TestHelper) =>
    let prop = _FailingCounterProperty
    let params = prop.params()
    let exec =
      _StatefulPropertyExec[USize, USize, _CounterCmd](
        consume prop, params, h, h.env)
    let ph = PropertyHelper._create(h, 0)
    var found_failure = false
    while exec.has_more_samples() do
      exec.run_sample(ph)
      if exec.has_error() then
        found_failure = true
        break
      end
      if not exec.last_sample_passed() then
        found_failure = true
        break
      end
      exec.sample_passed()
    end
    h.assert_true(
      found_failure,
      "failing counter should produce a failing sample")

class \nodoc\ iso _DirectStepAlwaysRejectsTest is UnitTest
  fun name(): String => "stateful/direct/step_always_rejects"

  fun apply(h: TestHelper) =>
    let prop = _StatefulStepAlwaysRejectsProperty
    let params = prop.params()
    let exec =
      _StatefulPropertyExec[USize, USize, _NoOp](
        consume prop, params, h, h.env)
    for id in Range[U64].till(0, 3) do
      h.assert_true(exec.has_more_samples())
      exec.run_sample(PropertyHelper._create(h, id))
      h.assert_true(exec.sample_rejected())
      h.assert_eq[Bool](id == 2, exec.has_error())
    end
    h.assert_false(exec.last_sample_passed())

class \nodoc\ iso _DirectStepRetryTest is UnitTest
  """
  The first rejection uses one of five attempts. The other four pass.
  """
  fun name(): String => "stateful/direct/step_retry"

  fun apply(h: TestHelper) =>
    let prop = _StatefulStepRetriesProperty
    let params = prop.params()
    let exec =
      _StatefulPropertyExec[USize, USize, _NoOp](
        consume prop, params, h, h.env)
    for id in Range[U64].till(0, 5) do
      h.assert_true(exec.has_more_samples())
      exec.run_sample(PropertyHelper._create(h, id))
      h.assert_false(exec.has_error())
      h.assert_eq[Bool](id == 0, exec.sample_rejected())
      if not exec.sample_rejected() then
        h.assert_true(exec.last_sample_passed())
        exec.sample_passed()
      end
    end
    h.assert_false(exec.has_more_samples())

class \nodoc\ iso _DirectFinalCheckFailureTest is UnitTest
  fun name(): String => "stateful/direct/final_check_failure"

  fun apply(h: TestHelper) =>
    let prop = _StatefulFinalCheckFailureProperty
    let params = prop.params()
    let exec =
      _StatefulPropertyExec[USize, USize, _NoOp](
        consume prop, params, h, h.env)
    let ph = PropertyHelper._create(h, 0)
    var found_failure = false
    while exec.has_more_samples() do
      exec.run_sample(ph)
      if exec.has_error() then
        found_failure = true
        break
      end
      if not exec.last_sample_passed() then
        found_failure = true
        break
      end
      exec.sample_passed()
    end
    h.assert_true(
      found_failure,
      "final_check returning false should produce a failing sample")

class \nodoc\ iso _DirectStatefulShrinkQualityTest is UnitTest
  fun name(): String => "stateful/direct/shrink_quality"

  fun apply(h: TestHelper) =>
    let prop = _StatefulShrinkQualityProperty
    let params = prop.params()
    let exec =
      _StatefulPropertyExec[USize, USize, _CounterCmd](
        consume prop, params, h, h.env)
    let ph = PropertyHelper._create(h, 0)
    var found_failure = false
    while exec.has_more_samples() do
      exec.run_sample(ph)
      if not exec.last_sample_passed() then
        found_failure = true
        break
      end
      exec.sample_passed()
    end
    if not found_failure then
      h.fail("expected property to fail")
      return
    end
    exec.sample_failed()
    if not exec.needs_shrink() then
      h.fail("expected shrinker to have choices")
      return
    end
    exec.begin_shrink()
    while not exec.shrink_exhausted() do
      exec.run_shrink_candidate(ph)
    end
    let repr = exec.sample_repr()
    // The invariant (ctx.sut < 5) fires at 5 net increments, so
    // the minimal trace is 5 inc commands. The original trace has
    // up to 20 steps; a well-shrunk trace should be shorter.
    h.assert_false(
      repr.contains("20. "),
      "shrunk trace should be shorter than 20 steps, got: " + repr)
    h.assert_true(
      repr.contains("Invariant failure"),
      "shrunk trace should show invariant failure, got: " + repr)

class \nodoc\ iso _DirectStepSutErrorTest is UnitTest
  fun name(): String => "stateful/direct/step_sut_error"

  fun apply(h: TestHelper) =>
    let prop = _StatefulStepSutErrorProperty
    let params = prop.params()
    let exec =
      _StatefulPropertyExec[USize, USize, _Inc](
        consume prop, params, h, h.env)
    let ph = PropertyHelper._create(h, 0)
    var found_failure = false
    while exec.has_more_samples() do
      exec.run_sample(ph)
      if not exec.last_sample_passed() then
        found_failure = true
        break
      end
      exec.sample_passed()
    end
    if not found_failure then
      h.fail("expected property to fail")
      return
    end
    exec.sample_failed()
    if not exec.needs_shrink() then
      h.fail("expected shrinker to have choices")
      return
    end
    exec.begin_shrink()
    while not exec.shrink_exhausted() do
      exec.run_shrink_candidate(ph)
    end
    let repr = exec.sample_repr()
    h.assert_true(
      repr.contains("Step failure"),
      "trace should show step failure, got: " + repr)
    h.assert_false(
      repr.contains("20. "),
      "shrunk trace should be shorter than 20 steps, got: " + repr)

class \nodoc\ iso _DirectCoverUnsatisfiedTest is UnitTest
  fun name(): String => "cover/direct/unsatisfied"

  fun apply(h: TestHelper) =>
    // h.cover() routes through the runner asynchronously, so in
    // direct tests we call exec.cover() after each sample instead.
    let prop = _CoverUnsatisfiedProperty
    let params = prop.params()
    let exec = _PropertyExec[U8](consume prop, params, h, h.env)
    let ph = PropertyHelper._create(h, 0)
    var sample_num: USize = 0
    while exec.has_more_samples() do
      exec.run_sample(ph)
      if not exec.last_sample_passed() then
        h.fail("samples should all pass")
        return
      end
      // Simulate what h.cover() would do through the runner:
      // "zero" must appear in >= 90% of samples — impossible with
      // U8 range 0..100
      exec.cover(sample_num == 0, "zero", 90.0)
      exec.sample_passed()
      sample_num = sample_num + 1
    end
    h.assert_false(
      exec.coverage_passed(),
      "coverage should fail with unsatisfied cover condition")

class \nodoc\ iso _DirectCoverNoShrinkTest is UnitTest
  fun name(): String => "cover/direct/no_shrink"

  fun apply(h: TestHelper) =>
    let prop = _CoverNoShrinkProperty
    let params = prop.params()
    let exec = _PropertyExec[U8](consume prop, params, h, h.env)
    let ph = PropertyHelper._create(h, 0)
    while exec.has_more_samples() do
      exec.run_sample(ph)
      if not exec.last_sample_passed() then
        h.fail("samples should all pass")
        return
      end
      // "impossible" condition is always false, must be >= 5%
      exec.cover(false, "impossible", 5.0)
      exec.sample_passed()
    end
    h.assert_false(
      exec.coverage_passed(),
      "coverage should fail with impossible cover condition")

// Error-based shrink quality properties (test the shrinker via error)
class \nodoc\ iso _ShrinkIntToMinErrorProperty is Property[U32]
  fun name(): String => "shrink/int_to_min_error/property"

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 100,
      max_shrink_reductions' = 100, seed' = 42,
      regression_db' = false)

  fun gen(): Generator[U32] => Generators.u32(0, 1000)

  fun ref property(sample: U32, h: PropertyHelper) ? =>
    if sample != 0 then error end

class \nodoc\ iso _DirectShrinkIntToMinTest is UnitTest
  fun name(): String => "shrink/direct/int_to_min"

  fun apply(h: TestHelper) =>
    let prop = _ShrinkIntToMinErrorProperty
    let params = prop.params()
    let exec = _PropertyExec[U32](consume prop, params, h, h.env)
    let ph = PropertyHelper._create(h, 0)
    var found_failure = false
    while exec.has_more_samples() do
      exec.run_sample(ph)
      if not exec.last_sample_passed() then
        found_failure = true
        break
      end
      exec.sample_passed()
    end
    if not found_failure then
      h.fail("expected property to fail")
      return
    end
    exec.sample_failed()
    exec.begin_shrink()
    while not exec.shrink_exhausted() do
      exec.run_shrink_candidate(ph)
    end
    h.assert_true(
      exec.sample_repr() == "1",
      "shrinker should converge to sample 1, got: " +
      exec.sample_repr())

class \nodoc\ iso _ShrinkIntAboveThresholdErrorProperty is Property[U32]
  fun name(): String => "shrink/int_above_threshold_error/property"

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 100,
      max_shrink_reductions' = 100, seed' = 42,
      regression_db' = false)

  fun gen(): Generator[U32] => Generators.u32(0, 1000)

  fun ref property(sample: U32, h: PropertyHelper) ? =>
    if sample > 5 then error end

class \nodoc\ iso _DirectShrinkIntAboveThresholdTest is UnitTest
  fun name(): String => "shrink/direct/int_above_threshold"

  fun apply(h: TestHelper) =>
    let prop = _ShrinkIntAboveThresholdErrorProperty
    let params = prop.params()
    let exec = _PropertyExec[U32](consume prop, params, h, h.env)
    let ph = PropertyHelper._create(h, 0)
    var found_failure = false
    while exec.has_more_samples() do
      exec.run_sample(ph)
      if not exec.last_sample_passed() then
        found_failure = true
        break
      end
      exec.sample_passed()
    end
    if not found_failure then
      h.fail("expected property to fail")
      return
    end
    exec.sample_failed()
    exec.begin_shrink()
    while not exec.shrink_exhausted() do
      exec.run_shrink_candidate(ph)
    end
    h.assert_true(
      exec.sample_repr() == "6",
      "shrinker should converge to sample 6, got: " +
      exec.sample_repr())

class \nodoc\ iso _ShrinkArrayToMinErrorProperty is Property[Array[U8]]
  fun name(): String => "shrink/array_to_min_error/property"

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 100,
      max_shrink_reductions' = 100, seed' = 42,
      regression_db' = false)

  fun gen(): Generator[Array[U8]] =>
    Generators.array_of[U8](Generators.u8() where from = 1, to = 20)

  fun ref property(sample: Array[U8], h: PropertyHelper) ? =>
    if sample.size() > 0 then error end

class \nodoc\ iso _DirectShrinkArrayToMinTest is UnitTest
  fun name(): String => "shrink/direct/array_to_min"

  fun apply(h: TestHelper) =>
    let prop = _ShrinkArrayToMinErrorProperty
    let params = prop.params()
    let exec = _PropertyExec[Array[U8]](consume prop, params, h, h.env)
    let ph = PropertyHelper._create(h, 0)
    var found_failure = false
    while exec.has_more_samples() do
      exec.run_sample(ph)
      if not exec.last_sample_passed() then
        found_failure = true
        break
      end
      exec.sample_passed()
    end
    if not found_failure then
      h.fail("expected property to fail")
      return
    end
    exec.sample_failed()
    exec.begin_shrink()
    while not exec.shrink_exhausted() do
      exec.run_shrink_candidate(ph)
    end
    h.assert_true(
      exec.sample_repr() == "[0]",
      "shrinker should converge to [0], got: " +
      exec.sample_repr())

class \nodoc\ iso _ShrinkFilterPreservationErrorProperty is Property[U32]
  fun name(): String => "shrink/filter_preservation_error/property"

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 100,
      max_shrink_reductions' = 100, seed' = 42,
      regression_db' = false)

  fun gen(): Generator[U32] =>
    Generators.u32(0, 1000)
      .filter({(u: U32): (U32^, Bool) => (u, (u % 2) == 0) })

  fun ref property(sample: U32, h: PropertyHelper) ? =>
    if sample > 10 then error end

class \nodoc\ iso _DirectShrinkFilterPreservationTest is UnitTest
  fun name(): String => "shrink/direct/filter_preservation"

  fun apply(h: TestHelper) =>
    let prop = _ShrinkFilterPreservationErrorProperty
    let params = prop.params()
    let exec = _PropertyExec[U32](consume prop, params, h, h.env)
    let ph = PropertyHelper._create(h, 0)
    var found_failure = false
    while exec.has_more_samples() do
      exec.run_sample(ph)
      if not exec.last_sample_passed() then
        found_failure = true
        break
      end
      exec.sample_passed()
    end
    if not found_failure then
      h.fail("expected property to fail")
      return
    end
    exec.sample_failed()
    exec.begin_shrink()
    while not exec.shrink_exhausted() do
      exec.run_shrink_candidate(ph)
    end
    h.assert_true(
      exec.sample_repr().contains("12"),
      "shrinker should converge to 12 (smallest even > 10), got: " +
      exec.sample_repr())

class \nodoc\ iso _ShrinkFlatMapErrorProperty is Property[(U32, U32)]
  fun name(): String => "shrink/flat_map_error/property"

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 100,
      max_shrink_reductions' = 200, seed' = 42,
      regression_db' = false)

  fun gen(): Generator[(U32, U32)] =>
    Generators.u32(1, 100)
      .flat_map[(U32, U32)](
        {(outer: U32): Generator[(U32, U32)] =>
          Generators.map2[U32, U32, (U32, U32)](
            Generators.unit[U32](outer),
            Generators.u32(1, 100),
            {(a: U32, b: U32): (U32, U32) => (a, b) })
        })

  fun ref property(sample: (U32, U32), h: PropertyHelper) ? =>
    if (sample._1 * sample._2) > 50 then error end

class \nodoc\ iso _DirectShrinkFlatMapTest is UnitTest
  fun name(): String => "shrink/direct/flat_map"

  fun apply(h: TestHelper) =>
    let prop = _ShrinkFlatMapErrorProperty
    let params = prop.params()
    let exec = _PropertyExec[(U32, U32)](consume prop, params, h, h.env)
    let ph = PropertyHelper._create(h, 0)
    var found_failure = false
    while exec.has_more_samples() do
      exec.run_sample(ph)
      if not exec.last_sample_passed() then
        found_failure = true
        break
      end
      exec.sample_passed()
    end
    if not found_failure then
      h.fail("expected property to fail")
      return
    end
    exec.sample_failed()
    exec.begin_shrink()
    while not exec.shrink_exhausted() do
      exec.run_shrink_candidate(ph)
    end
    let repr = exec.sample_repr()
    h.assert_true(
      _is_minimal_product_failure(repr),
      "shrinker should converge to a minimal pair with product > 50, got: " +
      repr)

  fun _is_minimal_product_failure(repr: String): Bool =>
    """
    A pair (a, b) is a minimal failing case for `a * b > 50` when the
    product exceeds 50 but decrementing either component makes it <= 50.
    The shrinker may converge to any such pair depending on the PRNG
    sequence.
    """
    repr.contains("(1, 51)") or
      repr.contains("(2, 26)") or
      repr.contains("(3, 17)") or
      repr.contains("(4, 13)") or
      repr.contains("(5, 11)") or
      repr.contains("(6, 9)") or
      repr.contains("(7, 8)") or
      repr.contains("(8, 7)") or
      repr.contains("(9, 6)") or
      repr.contains("(11, 5)") or
      repr.contains("(13, 4)") or
      repr.contains("(17, 3)") or
      repr.contains("(26, 2)") or
      repr.contains("(51, 1)")

class \nodoc\ iso _ShrinkFloatToTargetProperty is Property[F64]
  fun name(): String => "shrink/float_to_target/property"

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 100,
      max_shrink_reductions' = 100, seed' = 42,
      regression_db' = false)

  fun gen(): Generator[F64] => Generators.f64(0, 1)

  fun ref property(sample: F64, h: PropertyHelper) ? =>
    error

class \nodoc\ iso _DirectShrinkFloatToTargetTest is UnitTest
  """
  An always-failing F64 property should shrink to the target (0.0)
  within the default budget.
  """
  fun name(): String => "shrink/direct/float_to_target"

  fun apply(h: TestHelper) =>
    let prop = _ShrinkFloatToTargetProperty
    let params = prop.params()
    let exec = _PropertyExec[F64](consume prop, params, h, h.env)
    let ph = PropertyHelper._create(h, 0)
    var found_failure = false
    while exec.has_more_samples() do
      exec.run_sample(ph)
      if not exec.last_sample_passed() then
        found_failure = true
        break
      end
      exec.sample_passed()
    end
    if not found_failure then
      h.fail("expected property to fail")
      return
    end
    exec.sample_failed()
    exec.begin_shrink()
    while not exec.shrink_exhausted() do
      exec.run_shrink_candidate(ph)
    end
    h.assert_true(
      exec.sample_repr() == "0",
      "shrinker should converge to 0, got: " +
      exec.sample_repr())

// --- Meta-tests: run a sub-PonyTest and verify its output ---
actor \nodoc\ _ShrinkVerifyReporter
  """
  Reporter for sub-PonyTest runs expected to fail with shrinking.

  Completes the given `TestHelper` with success when any test
  fails and its log contains nonzero shrinks. Fails the helper
  when a test fails without shrinking. If all tests pass, does
  nothing — the outer test's timeout handles that case.
  """
  let _h: TestHelper

  new create(h: TestHelper) =>
    _h = h

  be test_started(name: String) => None

  be test_complete(result: TestResult val) => None

  be testing_complete(results: Array[TestResult val] val) =>
    for r in results.values() do
      if not r.passed then
        for line in r.log.values() do
          if line.contains("shrinks)") and
            (not line.contains("(after 0 shrinks)"))
          then
            _h.complete(true)
            return
          end
        end
        _h.fail("test failed but log has no evidence of shrinking")
        _h.complete(true)
        return
      end
    end

class \nodoc\ iso _AssertionOnlyFailProperty is Property[U8]
  """
  A property that fails only via h.assert_true(false) — it never
  throws an error. Used to verify that sync-mode assertion failures
  trigger shrinking.
  """
  fun name(): String => "meta/assertion_only_fail/property"

  fun gen(): Generator[U8] => Generators.u8(0, 100)

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 100, seed' = 42,
      max_shrink_reductions' = 50, regression_db' = false)

  fun ref property(sample: U8, h: PropertyHelper) =>
    h.assert_true(sample == 0)

class \nodoc\ iso _AssertionOnlyFailTest is UnitTest
  """
  Runs a sub-PonyTest with a property that fails via assertion only
  (no error throw), and verifies that the failure is detected and
  shrinking occurs.
  """
  fun name(): String => "property/assertion_only_fail"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let list =
      object tag is TestList
        fun tag tests(test: PonyTest) =>
          test.property(_AssertionOnlyFailProperty)
      end
    let reporter = _ShrinkVerifyReporter(h)
    let env =
      Env.create(
        h.env.root,
        h.env.input,
        h.env.out,
        h.env.err,
        recover val ["test"] end,
        h.env.vars,
        {(code: I32) => None })
    PonyTest(env, list, reporter)

class \nodoc\ iso _AsyncSimpleProperty is Property[U8]
  """
  A property that signals async mode by calling long_test from
  within property(). All samples should pass.
  """
  fun name(): String => "meta/async_property/property"

  fun gen(): Generator[U8] => Generators.u8(0, 10)

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 10, seed' = 1,
      regression_db' = false)

  fun ref property(sample: U8, h: PropertyHelper) =>
    h.long_test(10_000_000_000)
    h.assert_true(sample <= 10)

class \nodoc\ iso _AsyncPropertyTest is UnitTest
  """
  Runs a sub-PonyTest with a property that calls long_test() from
  within property(), verifying that async mode detection works and
  the test passes.
  """
  fun name(): String => "property/async_long_test"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let list =
      object tag is TestList
        fun tag tests(test: PonyTest) =>
          test.property(_AsyncSimpleProperty)
      end
    let reporter = PassReporter(h)
    let env =
      Env.create(
        h.env.root,
        h.env.input,
        h.env.out,
        h.env.err,
        recover val ["test"] end,
        h.env.vars,
        {(code: I32) => None })
    PonyTest(env, list, reporter)

class \nodoc\ iso _MultipleForAllAsyncInner is UnitTest
  """
  Two for_all calls that each call long_test to enter async mode.
  """
  fun name(): String => "meta/multiple_for_all_async/inner"

  fun apply(h: TestHelper) ? =>
    h.for_all[U8](recover val Generators.u8(0, 10) end)(
      {(u, ph) =>
        ph.long_test(10_000_000_000)
        ph.assert_true(u <= 10)
      })?
    h.for_all[U8](recover val Generators.u8(0, 5) end)(
      {(u, ph) =>
        ph.long_test(10_000_000_000)
        ph.assert_true(u <= 5)
      })?

class \nodoc\ iso _MultipleForAllAsyncTest is UnitTest
  """
  Verifies that multiple for_all calls within one UnitTest can each
  independently call long_test to register their own timeout.
  """
  fun name(): String => "property/multiple_for_all_async"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let list =
      object tag is TestList
        fun tag tests(test: PonyTest) =>
          test(_MultipleForAllAsyncInner)
      end
    let reporter = PassReporter(h)
    let env =
      Env.create(
        h.env.root,
        h.env.input,
        h.env.out,
        h.env.err,
        recover val ["test"] end,
        h.env.vars,
        {(code: I32) => None })
    PonyTest(env, list, reporter)

class \nodoc\ iso _AsyncFailingProperty is Property[U8]
  """
  A property that signals async mode via long_test and then fails
  via error for some samples. Used to verify that async-mode failure
  detection and shrinking work.

  Fails when the sample is >= 10 so the shrinker always has room to
  reduce the value, regardless of which sample the async runner
  detects first. Uses error (not assert_true) so the failure is
  detected synchronously.
  """
  fun name(): String => "meta/async_failing/property"

  fun gen(): Generator[U8] => Generators.u8(0, 100)

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 100, seed' = 42,
      max_shrink_reductions' = 50, regression_db' = false)

  fun ref property(sample: U8, h: PropertyHelper) ? =>
    h.long_test(10_000_000_000)
    if sample >= 10 then error end

class \nodoc\ iso _AsyncFailingPropertyTest is UnitTest
  """
  Runs a sub-PonyTest with an async property that fails, verifying
  that the failure is detected and shrinking occurs.
  """
  fun name(): String => "property/async_failing"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let list =
      object tag is TestList
        fun tag tests(test: PonyTest) =>
          test.property(_AsyncFailingProperty)
      end
    let reporter = _ShrinkVerifyReporter(h)
    let env =
      Env.create(
        h.env.root,
        h.env.input,
        h.env.out,
        h.env.err,
        recover val ["test"] end,
        h.env.vars,
        {(code: I32) => None })
    PonyTest(env, list, reporter)

// --- Async property test (rewritten for new architecture) ---
class \nodoc\ iso _ClassifyForAllTest is UnitTest
  fun name(): String => "classify/for_all"

  fun apply(h: TestHelper) ? =>
    h.for_all[U8](recover Generators.u8(0, 10) end)(
      {(sample, h) =>
        h.classify("inline")
      })?

// --- Health check reporter unit tests ---
class \nodoc\ iso _HealthCheckFilterWarningTest is UnitTest
  fun name(): String => "health_check/filter_warning"

  fun apply(h: TestHelper) =>
    let params =
      PropertyParams(where max_filter_discard_ratio' = 1.0)
    let count =
      _HealthCheckReporter.report(params, 10, 200, 10, 0, 0, h)
    h.assert_true(
      count > 0,
      "filter warning should fire when ratio exceeds threshold")

class \nodoc\ iso _HealthCheckFilterBelowThresholdTest is UnitTest
  fun name(): String => "health_check/filter_below_threshold"

  fun apply(h: TestHelper) =>
    let params =
      PropertyParams(where max_filter_discard_ratio' = 1.0)
    let count =
      _HealthCheckReporter.report(params, 10, 5, 10, 0, 0, h)
    h.assert_eq[USize](0, count)

class \nodoc\ iso _HealthCheckChoiceWarningTest is UnitTest
  fun name(): String => "health_check/choice_warning"

  fun apply(h: TestHelper) =>
    let params =
      PropertyParams(where max_choice_sequence_size' = 10)
    let count =
      _HealthCheckReporter.report(params, 5, 0, 0, 50, 0, h)
    h.assert_true(
      count > 0,
      "choice warning should fire when max exceeds threshold")

class \nodoc\ iso _HealthCheckChoiceBelowThresholdTest is UnitTest
  fun name(): String => "health_check/choice_below_threshold"

  fun apply(h: TestHelper) =>
    let params =
      PropertyParams(where max_choice_sequence_size' = 100)
    let count =
      _HealthCheckReporter.report(params, 5, 0, 0, 50, 0, h)
    h.assert_eq[USize](0, count)

class \nodoc\ iso _HealthCheckSlowWarningTest is UnitTest
  fun name(): String => "health_check/slow_warning"

  fun apply(h: TestHelper) =>
    let params =
      PropertyParams(where max_sample_nanos' = 1_000_000)
    let count =
      _HealthCheckReporter.report(params, 3, 0, 0, 0, 5_000_000_000, h)
    h.assert_true(
      count > 0,
      "slow warning should fire when peak exceeds threshold")

class \nodoc\ iso _HealthCheckSlowBelowThresholdTest is UnitTest
  fun name(): String => "health_check/slow_below_threshold"

  fun apply(h: TestHelper) =>
    let params =
      PropertyParams(where max_sample_nanos' = 10_000_000_000)
    let count =
      _HealthCheckReporter.report(params, 3, 0, 0, 0, 5_000_000, h)
    h.assert_eq[USize](0, count)

class \nodoc\ iso _HealthCheckNoWarningTest is UnitTest
  fun name(): String => "health_check/no_warning"

  fun apply(h: TestHelper) =>
    let params = PropertyParams
    let count =
      _HealthCheckReporter.report(params, 10, 0, 0, 0, 0, h)
    h.assert_eq[USize](0, count)

class \nodoc\ iso _HealthCheckDisabledWarningTest is UnitTest
  fun name(): String => "health_check/disabled_warning"

  fun apply(h: TestHelper) =>
    let params = PropertyParams(where max_sample_nanos' = 0)
    let count =
      _HealthCheckReporter.report(
        params, 3, 0, 0, 0, 999_999_999_999, h)
    h.assert_eq[USize](0, count)

class \nodoc\ iso _HealthCheckAllDisabledWarningTest is UnitTest
  fun name(): String => "health_check/all_disabled_warning"

  fun apply(h: TestHelper) =>
    let params =
      PropertyParams(where
        max_filter_discard_ratio' = 0,
        max_choice_sequence_size' = 0,
        max_sample_nanos' = 0)
    let count =
      _HealthCheckReporter.report(
        params, 10, 9999, 1, 9999, 999_999_999_999, h)
    h.assert_eq[USize](0, count)

class \nodoc\ iso _HealthCheckMultipleWarningsTest is UnitTest
  fun name(): String => "health_check/multiple_warnings"

  fun apply(h: TestHelper) =>
    let params =
      PropertyParams(where
        max_filter_discard_ratio' = 1.0,
        max_choice_sequence_size' = 10,
        max_sample_nanos' = 1_000_000)
    let count =
      _HealthCheckReporter.report(
        params, 10, 200, 10, 50, 5_000_000_000, h)
    h.assert_eq[USize](3, count)

// --- Async action protocol meta-tests ---
class \nodoc\ iso _AsyncCompleteProperty is Property[U8]
  var _first: Bool = true

  fun name(): String => "meta/async_complete/property"
  fun gen(): Generator[U8] => Generators.u8(0, 10)

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 2, seed' = 1,
      regression_db' = false)

  fun ref property(sample: U8, h: PropertyHelper) =>
    h.long_test(10_000_000_000)
    h.log("visit")
    if not (_first = false) then h.expect_action("optional") end
    h.complete(true)

class \nodoc\ iso _AsyncCompleteTest is UnitTest
  fun name(): String => "async_action/complete"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let list =
      object tag is TestList
        fun tag tests(test: PonyTest) =>
          test.property(_AsyncCompleteProperty)
      end
    let reporter = _SampleReporter(h, ["visit"; "visit"])
    PonyTest(_TestEnv(h, ["test"]), list, reporter)

class \nodoc\ iso _AsyncCompleteFalseProperty is Property[U8]
  fun name(): String => "meta/async_complete_false/property"
  fun gen(): Generator[U8] => Generators.u8(0, 10)

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 5, seed' = 1,
      regression_db' = false)

  fun ref property(sample: U8, h: PropertyHelper) =>
    h.long_test(10_000_000_000)
    h.complete(false)

class \nodoc\ iso _AsyncCompleteFalseTest is UnitTest
  fun name(): String => "async_action/complete_false"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let list =
      object tag is TestList
        fun tag tests(test: PonyTest) =>
          test.property(_AsyncCompleteFalseProperty)
      end
    let reporter =
      _SampleReporter(
        h,
        recover val Array[String] end,
        ["Property failed for sample"])
    PonyTest(_TestEnv(h, ["test"]), list, reporter)

class \nodoc\ iso _AsyncFailProperty is Property[U8]
  fun name(): String => "meta/async_fail/property"
  fun gen(): Generator[U8] => Generators.u8(0, 10)

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 5, seed' = 1,
      regression_db' = false)

  fun ref property(sample: U8, h: PropertyHelper) =>
    h.long_test(10_000_000_000)
    h.fail("Oh noes!")

class \nodoc\ iso _AsyncFailTest is UnitTest
  fun name(): String => "async_action/fail"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let list =
      object tag is TestList
        fun tag tests(test: PonyTest) =>
          test.property(_AsyncFailProperty)
      end
    let reporter =
      _SampleReporter(
        h,
        recover val Array[String] end,
        ["Property failed for sample"])
    PonyTest(_TestEnv(h, ["test"]), list, reporter)

class \nodoc\ iso _AsyncExpectCompleteProperty is Property[U8]
  fun name(): String => "meta/async_expect_complete/property"
  fun gen(): Generator[U8] => Generators.u8(0, 10)

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 2, seed' = 1,
      regression_db' = false)

  fun ref property(sample: U8, h: PropertyHelper) =>
    h.long_test(10_000_000_000)
    h.log("visit")
    h.expect_action("action")
    h.complete_action("action")

class \nodoc\ iso _AsyncExpectCompleteTest is UnitTest
  fun name(): String => "async_action/expect_complete"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let list =
      object tag is TestList
        fun tag tests(test: PonyTest) =>
          test.property(_AsyncExpectCompleteProperty)
      end
    let reporter = _SampleReporter(h, ["visit"; "visit"])
    PonyTest(_TestEnv(h, ["test"]), list, reporter)

class \nodoc\ iso _AsyncExpectFailProperty is Property[U8]
  fun name(): String => "meta/async_expect_fail/property"
  fun gen(): Generator[U8] => Generators.u8(0, 10)

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 5, seed' = 1,
      regression_db' = false)

  fun ref property(sample: U8, h: PropertyHelper) =>
    h.long_test(10_000_000_000)
    h.expect_action("action")
    h.fail_action("action")

class \nodoc\ iso _AsyncExpectFailTest is UnitTest
  fun name(): String => "async_action/expect_fail"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let list =
      object tag is TestList
        fun tag tests(test: PonyTest) =>
          test.property(_AsyncExpectFailProperty)
      end
    let reporter =
      _SampleReporter(
        h,
        recover val Array[String] end,
        ["Property failed for sample"])
    PonyTest(_TestEnv(h, ["test"]), list, reporter)

class \nodoc\ iso _AsyncFailThenCompleteProperty is Property[U8]
  fun name(): String => "meta/async_fail_then_complete/property"
  fun gen(): Generator[U8] => Generators.u8(0, 10)

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 5, seed' = 1,
      max_shrink_reductions' = 0,
      regression_db' = false)

  fun ref property(sample: U8, h: PropertyHelper) =>
    h.long_test(10_000_000_000)
    h.log("visit")
    h.expect_action("only-once")
    h.fail_action("only-once")
    h.complete_action("only-once")
    h.expect_action("unreachable")

class \nodoc\ iso _AsyncFailThenCompleteTest is UnitTest
  fun name(): String => "async_action/fail_then_complete"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let list =
      object tag is TestList
        fun tag tests(test: PonyTest) =>
          test.property(_AsyncFailThenCompleteProperty)
      end
    let reporter =
      _SampleReporter(h, ["visit"], ["Action failed: only-once"])
    PonyTest(_TestEnv(h, ["test"]), list, reporter)

class \nodoc\ iso _AsyncCompleteThenFailProperty is Property[U8]
  fun name(): String => "meta/async_complete_then_fail/property"
  fun gen(): Generator[U8] => Generators.u8(0, 10)

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 5, seed' = 1,
      max_shrink_reductions' = 0,
      regression_db' = false)

  fun ref property(sample: U8, h: PropertyHelper) =>
    h.long_test(10_000_000_000)
    h.log("visit")
    h.expect_action("succeed-once")
    h.complete_action("succeed-once")
    h.fail_action("succeed-once")

class \nodoc\ iso _AsyncCompleteThenFailTest is UnitTest
  fun name(): String => "async_action/complete_then_fail"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let list =
      object tag is TestList
        fun tag tests(test: PonyTest) =>
          test.property(_AsyncCompleteThenFailProperty)
      end
    let reporter =
      _SampleReporter(h, ["visit"], ["Action failed: succeed-once"])
    PonyTest(_TestEnv(h, ["test"]), list, reporter)

// --- Classification shrink contamination unit test ---
class \nodoc\ iso _ClassifyShrinkContaminationTest is UnitTest
  fun name(): String => "classify/shrink_no_contamination"

  fun apply(h: TestHelper) =>
    let engine =
      _GenerationEngine(
        PropertyParams(where num_samples' = 10, seed' = 1,
          regression_db' = false),
        "test/shrink_contamination",
        h.env)

    engine.classify("run")
    engine.classify("run")
    engine.classify("run")
    h.assert_eq[USize](3, engine._label_count("run"))

    engine.classify("run")
    engine.classify("run")
    h.assert_eq[USize](5, engine._label_count("run"))

    h.assert_eq[USize](0, engine._label_count("other"))

// --- Regression save-on-fail meta-tests ---
class \nodoc\ iso _RegressionSaveProperty is Property[U8]
  fun name(): String => "meta/regression_save/property"

  fun gen(): Generator[U8] => Generators.u8(0, 10)

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 10, seed' = 42)

  fun ref property(sample: U8, h: PropertyHelper) =>
    h.assert_true(sample == 0)

class \nodoc\ iso _RegressionSaveOnFailTest is UnitTest
  fun name(): String => "regression/integration/save_on_fail"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let nanos = Time.nanos().string()
    let dir_name: String val =
      ".ponytest-save-test-" + consume nanos
    let regression_dir =
      FilePath(FileAuth(h.env.root), dir_name)
    let expected_filename: String val =
      _RegressionDb._encode_name(
        "meta/regression_save/property") + ".choices"
    let expected_path =
      try
        regression_dir.join(expected_filename)?
      else
        h.fail("could not join regression path")
        return
      end

    let list =
      object tag is TestList
        fun tag tests(test: PonyTest) =>
          test.property(_RegressionSaveProperty)
      end
    let collector =
      _RegressionFileCollector(h, expected_path, regression_dir)
    let db_var: String val =
      "PONYTEST_DB_DIR=" + dir_name
    let vars: Array[String] val = [db_var]
    let env =
      Env.create(
        h.env.root,
        h.env.input,
        collector,
        collector,
        recover val ["test"] end,
        vars,
        {(code: I32) => collector.done() })
    PonyTest(env, list)

class \nodoc\ iso _StatefulRegressionSaveProperty
  is StatefulProperty[USize, USize, _Inc]
  fun name(): String => "meta/stateful_regression_save/property"

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 10, seed' = 42)

  fun max_steps(): USize => 5

  fun initial_sut(): USize => 0

  fun initial_model(): USize => 0

  fun ref step(
    ctx: StatefulContext[USize, USize],
    rnd: Randomness,
    h: PropertyHelper)
    : StepResult[_Inc]
  =>
    ctx.sut = ctx.sut + 1
    ctx.model = ctx.model + 2
    _Inc

  fun invariant(
    ctx: StatefulContext[USize, USize] box, h: PropertyHelper): Bool
  =>
    h.assert_eq[USize](ctx.model, ctx.sut)

class \nodoc\ iso _StatefulRegressionSaveOnFailTest is UnitTest
  fun name(): String => "regression/integration/stateful_save_on_fail"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let nanos = Time.nanos().string()
    let dir_name: String val =
      ".ponytest-stateful-save-test-" + consume nanos
    let regression_dir =
      FilePath(FileAuth(h.env.root), dir_name)
    let expected_filename: String val =
      _RegressionDb._encode_name(
        "meta/stateful_regression_save/property") + ".choices"
    let expected_path =
      try
        regression_dir.join(expected_filename)?
      else
        h.fail("could not join regression path")
        return
      end

    let list =
      object tag is TestList
        fun tag tests(test: PonyTest) =>
          test.stateful_property(
            _StatefulRegressionSaveProperty)
      end
    let collector =
      _RegressionFileCollector(h, expected_path, regression_dir)
    let db_var: String val =
      "PONYTEST_DB_DIR=" + dir_name
    let vars: Array[String] val = [db_var]
    let env =
      Env.create(
        h.env.root,
        h.env.input,
        collector,
        collector,
        recover val ["test"] end,
        vars,
        {(code: I32) => collector.done() })
    PonyTest(env, list)

class \nodoc\ iso _ClassifyReplayProperty is Property[U8]
  fun name(): String => "meta/classify_replay/property"

  fun gen(): Generator[U8] => Generators.u8(0, 255)

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 10, seed' = 99)

  fun ref property(sample: U8, h: PropertyHelper) =>
    h.classify("all")

class \nodoc\ iso _ClassifyRegressionReplayTest is UnitTest
  """
  Verifies that classification calls during regression replay do not
  contaminate the distribution report.
  """
  fun name(): String => "classify/regression_replay_no_contamination"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let nanos = Time.nanos().string()
    let dir_name: String val =
      ".ponytest-classify-replay-" + consume nanos
    let regression_dir =
      FilePath(FileAuth(h.env.root), dir_name)
    if not regression_dir.mkdir() then
      h.fail("could not create regression directory")
      return
    end

    let choices: Array[_Choice val] val =
      [_IntChoice(42, 0, 255, 0)]
    _RegressionDb.save(
      regression_dir,
      "meta/classify_replay/property",
      choices,
      h)

    let list =
      object tag is TestList
        fun tag tests(test: PonyTest) =>
          test.property(_ClassifyReplayProperty)
      end
    let collector =
      _ClassifyOutputCollector(h, regression_dir)
    let db_var: String val =
      "PONYTEST_DB_DIR=" + dir_name
    let vars: Array[String] val = [db_var]
    let env =
      Env.create(
        h.env.root,
        h.env.input,
        collector,
        collector,
        recover val ["test"; "--verbose"] end,
        vars,
        {(code: I32) => collector.done() })
    PonyTest(env, list)

actor \nodoc\ _ClassifyOutputCollector is OutStream
  let _h: TestHelper
  let _regression_dir: FilePath
  embed _lines: Array[String] = Array[String]
  var _done: Bool = false

  new create(h: TestHelper, regression_dir: FilePath) =>
    _h = h
    _regression_dir = regression_dir

  fun ref _push(data: ByteSeq) =>
    match \exhaustive\ data
    | let s: String =>
      _lines.push(s)
      if s.contains("test") and s.contains("ran.") then
        _check_results()
      end
    | let a: Array[U8] val =>
      let s = String.from_array(a)
      _lines.push(s)
      if s.contains("test") and s.contains("ran.") then
        _check_results()
      end
    end

  be print(data: ByteSeq) => _push(data)
  be write(data: ByteSeq) => _push(data)

  be printv(data: ByteSeqIter) =>
    for d in data.values() do _push(d) end

  be writev(data: ByteSeqIter) =>
    for d in data.values() do _push(d) end

  be flush() => None

  be done() => _check_results()

  fun ref _check_results() =>
    if _done then return end
    _done = true

    var found_classification = false
    for line in _lines.values() do
      if line.contains("% all (") then
        found_classification = true
        if not line.contains("100.0% all (10/10)") then
          _h.fail(
            "classification contaminated by regression replay: " +
              line)
        end
      end
    end
    if not found_classification then
      _h.fail("classification output not found in test log")
    end

    try
      let filename: String val =
        _RegressionDb._encode_name(
          "meta/classify_replay/property") + ".choices"
      _regression_dir.join(filename)?.remove()
    end
    _regression_dir.remove()

    _h.complete(found_classification)

actor \nodoc\ _RegressionFileCollector is OutStream
  let _h: TestHelper
  let _expected_path: FilePath
  let _regression_dir: FilePath

  new create(
    h: TestHelper,
    expected_path: FilePath,
    regression_dir: FilePath)
  =>
    _h = h
    _expected_path = expected_path
    _regression_dir = regression_dir

  be print(data: ByteSeq) => None
  be write(data: ByteSeq) => None
  be printv(data: ByteSeqIter) => None
  be writev(data: ByteSeqIter) => None
  be flush() => None

  be done() =>
    _h.assert_true(
      _expected_path.exists(),
      "regression file should exist after failure")
    _expected_path.remove()
    _regression_dir.remove()
    _h.complete(true)

class \nodoc\ iso _MultiRegressionReplayProperty is Property[U8]
  fun name(): String => "meta/multi_regression_replay/property"

  fun gen(): Generator[U8] => Generators.u8(0, 100)

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 10, seed' = 42,
      regression_db' = true)

  fun ref property(sample: U8, h: PropertyHelper) =>
    None

class \nodoc\ iso _MultiRegressionReplayTest is UnitTest
  fun name(): String =>
    "regression/integration/multi_replay_clears"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let nanos = Time.nanos().string()
    let dir_name: String val =
      ".ponytest-multi-replay-" + consume nanos
    let regression_dir =
      FilePath(FileAuth(h.env.root), dir_name)
    if not regression_dir.mkdir() then
      h.fail("could not create regression dir")
      return
    end
    let prop_name = "meta/multi_regression_replay/property"
    let choices1: Array[_Choice val] val =
      [_IntChoice(10, 0, 100, 0)]
    let choices2: Array[_Choice val] val =
      [_IntChoice(20, 0, 100, 0)]
    _RegressionDb.save(regression_dir, prop_name, choices1, h)
    _RegressionDb.save_indexed(
      regression_dir, prop_name, 2, choices2, h)
    let loaded =
      _RegressionDb.load(regression_dir, prop_name, h)
    if loaded.size() != 2 then
      h.fail(
        "pre-seeded regressions not found: " +
          loaded.size().string())
      regression_dir.remove()
      return
    end

    let list =
      object tag is TestList
        fun tag tests(test: PonyTest) =>
          test.property(_MultiRegressionReplayProperty)
      end
    let reporter =
      _MultiRegressionClearedReporter(
        h, regression_dir, prop_name)
    let db_var: String val =
      "PONYTEST_DB_DIR=" + dir_name
    let vars: Array[String] val = [db_var]
    let env =
      Env.create(
        h.env.root,
        h.env.input,
        h.env.out,
        h.env.err,
        recover val ["test"] end,
        vars,
        {(code: I32) => None })
    PonyTest(env, list, reporter)

actor \nodoc\ _MultiRegressionClearedReporter
  let _h: TestHelper
  let _regression_dir: FilePath
  let _prop_name: String

  new create(
    h: TestHelper,
    regression_dir: FilePath,
    prop_name: String)
  =>
    _h = h
    _regression_dir = regression_dir
    _prop_name = prop_name

  be test_started(name: String) => None

  be test_complete(result: TestResult val) => None

  be testing_complete(results: Array[TestResult val] val) =>
    for r in results.values() do
      if not r.passed then
        _h.fail("inner property should have passed")
        _regression_dir.remove()
        _h.complete(true)
        return
      end
    end
    let remaining =
      _RegressionDb.load(_regression_dir, _prop_name, _h)
    if remaining.size() != 0 then
      _h.fail(
        "regressions should be cleared after replay, found " +
          remaining.size().string())
    end
    _regression_dir.remove()
    _h.complete(true)

// --- Multi-failure tests ---
class \nodoc\ iso _MultiFailureProperty is Property[U8]
  fun name(): String => "meta/multi_failure/property"

  fun gen(): Generator[U8] => Generators.u8(0, 100)

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 200, seed' = 42,
      max_shrink_reductions' = 50, regression_db' = false,
      max_distinct_failures' = 5)

  fun ref property(sample: U8, h: PropertyHelper) ? =>
    if (sample % 2) == 0 then error end
    if (sample % 7) == 0 then error end

actor \nodoc\ _MultiFailureReporter
  let _h: TestHelper
  let _min_failures: USize

  new create(h: TestHelper, min_failures: USize) =>
    _h = h
    _min_failures = min_failures

  be test_started(name: String) => None

  be test_complete(result: TestResult val) => None

  be testing_complete(results: Array[TestResult val] val) =>
    for r in results.values() do
      if not r.passed then
        for line in r.log.values() do
          if line.contains("distinct failures found") then
            try
              let idx = line.find("distinct")?
              let count_str = line.substring(0, idx - 1)
              let count =
                try count_str.usize()? else 0 end
              if count >= _min_failures then
                _h.complete(true)
                return
              else
                _h.fail(
                  "expected >= " + _min_failures.string() +
                    " failures, got " + count.string())
                _h.complete(true)
                return
              end
            end
          end
        end
        _h.fail("failed but no 'distinct failures found' in log")
        _h.complete(true)
        return
      end
    end
    _h.fail("property should have failed")
    _h.complete(true)

class \nodoc\ iso _MultiFailureTest is UnitTest
  fun name(): String => "property/multi_failure/two_distinct"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let list =
      object tag is TestList
        fun tag tests(test: PonyTest) =>
          test.property(_MultiFailureProperty)
      end
    let reporter = _MultiFailureReporter(h, 2)
    let env =
      Env.create(
        h.env.root,
        h.env.input,
        h.env.out,
        h.env.err,
        recover val ["test"] end,
        h.env.vars,
        {(code: I32) => None })
    PonyTest(env, list, reporter)

class \nodoc\ iso _MultiFailureDedupProperty is Property[U8]
  fun name(): String => "meta/multi_failure_dedup/property"

  fun gen(): Generator[U8] => Generators.u8(0, 100)

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 200, seed' = 42,
      max_shrink_reductions' = 100, regression_db' = false,
      max_distinct_failures' = 3)

  fun ref property(sample: U8, h: PropertyHelper) ? =>
    error

actor \nodoc\ _ExactFailureCountReporter
  let _h: TestHelper
  let _expected: USize

  new create(h: TestHelper, expected: USize) =>
    _h = h
    _expected = expected

  be test_started(name: String) => None

  be test_complete(result: TestResult val) => None

  be testing_complete(results: Array[TestResult val] val) =>
    for r in results.values() do
      if not r.passed then
        for line in r.log.values() do
          if line.contains("distinct failures found") then
            try
              let idx = line.find("distinct")?
              let count_str = line.substring(0, idx - 1)
              let count =
                try count_str.usize()? else 0 end
              if count == _expected then
                _h.complete(true)
                return
              else
                _h.fail(
                  "expected " + _expected.string() +
                    " failures, got " + count.string())
                _h.complete(true)
                return
              end
            end
          end
        end
        _h.fail("failed but no 'distinct failures found' in log")
        _h.complete(true)
        return
      end
    end
    _h.fail("property should have failed")
    _h.complete(true)

class \nodoc\ iso _MultiFailureDedupTest is UnitTest
  fun name(): String => "property/multi_failure/dedup"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let list =
      object tag is TestList
        fun tag tests(test: PonyTest) =>
          test.property(_MultiFailureDedupProperty)
      end
    let reporter = _ExactFailureCountReporter(h, 1)
    let env =
      Env.create(
        h.env.root,
        h.env.input,
        h.env.out,
        h.env.err,
        recover val ["test"] end,
        h.env.vars,
        {(code: I32) => None })
    PonyTest(env, list, reporter)

class \nodoc\ iso _SingleFailureProperty is Property[U8]
  fun name(): String => "meta/single_failure/property"

  fun gen(): Generator[U8] => Generators.u8(0, 100)

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 200, seed' = 42,
      max_shrink_reductions' = 50, regression_db' = false)

  fun ref property(sample: U8, h: PropertyHelper) ? =>
    if (sample % 2) == 0 then error end

class \nodoc\ iso _SingleFailurePreservesTest is UnitTest
  fun name(): String => "property/multi_failure/single_preserves"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let list =
      object tag is TestList
        fun tag tests(test: PonyTest) =>
          test.property(_SingleFailureProperty)
      end
    let reporter = FailReporter(h)
    let env =
      Env.create(
        h.env.root,
        h.env.input,
        h.env.out,
        h.env.err,
        recover val ["test"] end,
        h.env.vars,
        {(code: I32) => None })
    PonyTest(env, list, reporter)

class \nodoc\ iso _PropertyParamsClampingTest is UnitTest
  fun name(): String => "property_params/max_distinct_failures_clamping"

  fun apply(h: TestHelper) =>
    let p0 = PropertyParams(where max_distinct_failures' = 0)
    h.assert_eq[USize](p0.max_distinct_failures, 1)
    let p1 = PropertyParams(where max_distinct_failures' = 1)
    h.assert_eq[USize](p1.max_distinct_failures, 1)
    let p5 = PropertyParams(where max_distinct_failures' = 5)
    h.assert_eq[USize](p5.max_distinct_failures, 5)

class \nodoc\ iso _RegressionDbMultiSaveLoadClearTest is UnitTest
  var _dir: (FilePath | None) = None

  fun name(): String => "regression_db/multi_save_load_clear"

  fun ref apply(h: TestHelper) ? =>
    let dir = _TempDir(h.env)?
    _dir = dir
    let c1: Array[_Choice val] val = [_IntChoice(1, 0, 10, 0)]
    let c2: Array[_Choice val] val = [_IntChoice(2, 0, 10, 0)]
    let c3: Array[_Choice val] val = [_IntChoice(3, 0, 10, 0)]
    _RegressionDb.save(dir, "multi_prop", c1, h)
    _RegressionDb.save_indexed(dir, "multi_prop", 2, c2, h)
    _RegressionDb.save_indexed(dir, "multi_prop", 3, c3, h)
    let loaded = _RegressionDb.load(dir, "multi_prop", h)
    h.assert_eq[USize](loaded.size(), 3)
    _RegressionDb.clear(dir, "multi_prop", h)
    let after = _RegressionDb.load(dir, "multi_prop", h)
    h.assert_eq[USize](after.size(), 0)

  fun ref tear_down(h: TestHelper) =>
    try (_dir as FilePath).remove() end

class \nodoc\ iso _AsyncMultiFailureProperty is Property[U8]
  fun name(): String => "meta/async_multi_failure/property"

  fun gen(): Generator[U8] => Generators.u8(0, 100)

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 200, seed' = 42,
      max_shrink_reductions' = 50, regression_db' = false,
      max_distinct_failures' = 5)

  fun ref property(sample: U8, h: PropertyHelper) ? =>
    h.long_test(10_000_000_000)
    if (sample % 2) == 0 then error end
    if (sample % 7) == 0 then error end

class \nodoc\ iso _AsyncMultiFailureTest is UnitTest
  fun name(): String => "property/multi_failure/async"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let list =
      object tag is TestList
        fun tag tests(test: PonyTest) =>
          test.property(_AsyncMultiFailureProperty)
      end
    let reporter = _MultiFailureReporter(h, 2)
    let env =
      Env.create(
        h.env.root,
        h.env.input,
        h.env.out,
        h.env.err,
        recover val ["test"] end,
        h.env.vars,
        {(code: I32) => None })
    PonyTest(env, list, reporter)

class \nodoc\ iso _ChoiceEqTest is UnitTest
  fun name(): String => "choice_eq/basic"

  fun apply(h: TestHelper) =>
    h.assert_true(
      _ChoiceEq(_IntChoice(1, 0, 10, 0), _IntChoice(1, 0, 10, 0)))
    h.assert_false(
      _ChoiceEq(_IntChoice(1, 0, 10, 0), _IntChoice(2, 0, 10, 0)))
    h.assert_true(
      _ChoiceEq(_BoolChoice(true), _BoolChoice(true)))
    h.assert_false(
      _ChoiceEq(_BoolChoice(true), _BoolChoice(false)))
    h.assert_true(
      _ChoiceEq(_FloatChoice(1.0, 0.0, 2.0), _FloatChoice(1.0, 0.0, 2.0)))
    h.assert_false(
      _ChoiceEq(_FloatChoice(1.0, 0.0, 2.0), _FloatChoice(1.5, 0.0, 2.0)))
    h.assert_true(
      _ChoiceEq(_U128Choice(42, 0, 100, 0), _U128Choice(42, 0, 100, 0)))
    h.assert_false(
      _ChoiceEq(_U128Choice(42, 0, 100, 0), _U128Choice(43, 0, 100, 0)))
    // Cross-type
    h.assert_false(
      _ChoiceEq(_IntChoice(1, 0, 10, 0), _BoolChoice(true)))
    // NaN is reflexive under bit comparison
    let nan = F64(0) / F64(0)
    let inf = F64(1) / F64(0)
    h.assert_true(
      _ChoiceEq(_FloatChoice(nan, 0.0, 1.0), _FloatChoice(nan, 0.0, 1.0)))
    h.assert_true(
      _ChoiceEq(_FloatChoice(1.0, nan, 2.0), _FloatChoice(1.0, nan, 2.0)))
    h.assert_true(
      _ChoiceEq(_FloatChoice(1.0, 0.0, nan), _FloatChoice(1.0, 0.0, nan)))
    h.assert_true(
      _ChoiceEq(
        _FloatChoice(nan, -inf, inf), _FloatChoice(nan, -inf, inf)))
    // -0.0 and 0.0 are distinct bit patterns
    h.assert_false(
      _ChoiceEq(
        _FloatChoice(-F64(0), 0.0, 1.0), _FloatChoice(F64(0), 0.0, 1.0)))
    h.assert_false(
      _ChoiceEq(
        _FloatChoice(1.0, -F64(0), 2.0), _FloatChoice(1.0, F64(0), 2.0)))
    h.assert_false(
      _ChoiceEq(
        _FloatChoice(1.0, 0.0, -F64(0)), _FloatChoice(1.0, 0.0, F64(0))))

class \nodoc\ iso _ChoiceSeqEqTest is UnitTest
  fun name(): String => "choice_seq_eq/basic"

  fun apply(h: TestHelper) =>
    let a: Array[_Choice val] val =
      [_IntChoice(1, 0, 10, 0); _BoolChoice(true)]
    let b: Array[_Choice val] val =
      [_IntChoice(1, 0, 10, 0); _BoolChoice(true)]
    let c: Array[_Choice val] val =
      [_IntChoice(1, 0, 10, 0); _BoolChoice(false)]
    let d: Array[_Choice val] val =
      [_IntChoice(1, 0, 10, 0)]
    let empty: Array[_Choice val] val =
      recover val Array[_Choice val] end
    h.assert_true(_ChoiceSeqEq(a, b))
    h.assert_false(_ChoiceSeqEq(a, c))
    h.assert_false(_ChoiceSeqEq(a, d))
    h.assert_true(_ChoiceSeqEq(empty, empty))
    // Sequences containing NaN choices are reflexive
    let nan = F64(0) / F64(0)
    let nan_seq: Array[_Choice val] val =
      [_FloatChoice(nan, 0.0, 1.0); _IntChoice(1, 0, 10, 0)]
    let nan_seq2: Array[_Choice val] val =
      [_FloatChoice(nan, 0.0, 1.0); _IntChoice(1, 0, 10, 0)]
    h.assert_true(_ChoiceSeqEq(nan_seq, nan_seq2))

class \nodoc\ iso _MutatorDrawsTest is UnitTest
  fun name(): String => "mutator/draws"

  fun apply(h: TestHelper) =>
    _check(h, Randomness(42))

    let recording = Randomness(42)
    recording._start_recording()
    _check(h, recording)

    // A leftover one would prevent selection. A zero followed by a one
    // would select the float and use the largest possible offset.
    let replay = Randomness(42)
    replay._replay([_FloatChoice(1, 0, 1)])
    _check(h, replay)

    let offset = Randomness(42)
    offset._replay([_FloatChoice(0, 0, 1); _FloatChoice(1, 0, 1)])
    _check(h, offset)

  fun _check(h: TestHelper, rnd: Randomness ref) =>
    let choices: Array[_Choice val] val = [_FloatChoice(0, -2, 2)]
    let control = Randomness(42)
    // A single choice always passes the selection threshold.
    control.f64()
    let expected: Array[_Choice val] val =
      [_FloatChoice(control.f64(-1, 1), -2, 2)]

    let actual = _ChoiceMutator(choices, rnd)
    h.assert_true(_ChoiceSeqEq(expected, actual))
    h.assert_eq[USize](0, rnd._consumed())
    h.assert_false(rnd._replay_exhausted())
    h.assert_eq[USize](0, rnd._choices_size())
    rnd._reset()
    h.assert_eq[U64](control.u64(), rnd.u64())

class \nodoc\ iso _MutatorBoundsTest is UnitTest
  """
  Mutated values stay within the original choice bounds.
  """
  fun name(): String => "mutator/bounds"

  fun apply(h: TestHelper) =>
    let choices: Array[_Choice val] val =
      [ _IntChoice(50, 0, 100, 0)
        _FloatChoice(0.5, 0.0, 1.0)
        _BoolChoice(true)
        _U128Choice(500, 0, 1000, 0)
      ]
    let rnd = Randomness(12345)
    var i: USize = 0
    while i < 100 do
      let mutated = _ChoiceMutator(choices, rnd)
      h.assert_eq[USize](mutated.size(), choices.size())
      try
        match mutated(0)?
        | let ic: _IntChoice =>
          h.assert_true((ic.value >= 0) and (ic.value <= 100))
        else
          h.fail("expected IntChoice at index 0")
        end
        match mutated(1)?
        | let fc: _FloatChoice =>
          h.assert_true((fc.value >= 0.0) and (fc.value <= 1.0))
        else
          h.fail("expected FloatChoice at index 1")
        end
        match mutated(2)?
        | let bc: _BoolChoice => None
        else
          h.fail("expected BoolChoice at index 2")
        end
        match mutated(3)?
        | let uc: _U128Choice =>
          h.assert_true((uc.value >= 0) and (uc.value <= 1000))
        else
          h.fail("expected U128Choice at index 3")
        end
      else
        h.fail("index out of bounds in mutated array")
      end
      i = i + 1
    end

class \nodoc\ iso _MutatorEmptyTest is UnitTest
  fun name(): String => "mutator/empty"

  fun apply(h: TestHelper) =>
    let empty: Array[_Choice val] val =
      recover val Array[_Choice val] end
    let rnd = Randomness(42)
    let result = _ChoiceMutator(empty, rnd)
    h.assert_eq[USize](result.size(), 0)

class \nodoc\ iso _MutatorForcedBoolTest is UnitTest
  """
  Forced bools are never flipped by mutation.
  """
  fun name(): String => "mutator/forced_bool"

  fun apply(h: TestHelper) =>
    let choices: Array[_Choice val] val =
      [_BoolChoice(true, true)]
    let rnd = Randomness(42)
    var i: USize = 0
    while i < 100 do
      let mutated = _ChoiceMutator(choices, rnd)
      try
        match mutated(0)?
        | let bc: _BoolChoice =>
          h.assert_true(bc.value)
        else
          h.fail("expected BoolChoice")
        end
      else
        h.fail("index out of bounds")
      end
      i = i + 1
    end

class \nodoc\ iso _MutatorPreservesLengthTest is UnitTest
  fun name(): String => "mutator/preserves_length"

  fun apply(h: TestHelper) =>
    let choices: Array[_Choice val] val =
      [ _IntChoice(10, 0, 20, 0)
        _IntChoice(15, 0, 20, 0)
        _FloatChoice(0.3, 0.0, 1.0)
        _BoolChoice(false)
        _U128Choice(42, 0, 100, 0)
      ]
    let rnd = Randomness(99)
    var i: USize = 0
    while i < 50 do
      let mutated = _ChoiceMutator(choices, rnd)
      h.assert_eq[USize](mutated.size(), choices.size())
      i = i + 1
    end

class \nodoc\ iso _TargetPoolUpdateTest is UnitTest
  """
  observe_target keeps the best score per label and ignores worse ones.
  """
  fun name(): String => "target_pool/update"

  fun apply(h: TestHelper) =>
    let params = PropertyParams(where num_samples' = 10)
    let engine = _GenerationEngine(params, "test", h.env)

    engine.begin_sample()
    engine.rnd().u8()
    engine.observe_target(1.0, "a")
    engine.collect_health_metrics()
    engine.inc_samples_run()

    engine.begin_sample()
    engine.rnd().u8()
    engine.observe_target(5.0, "a")
    engine.collect_health_metrics()
    engine.inc_samples_run()

    // Score 3.0 < 5.0 should not replace
    engine.begin_sample()
    engine.rnd().u8()
    engine.observe_target(3.0, "a")
    engine.collect_health_metrics()
    engine.inc_samples_run()

    // Separate label
    engine.begin_sample()
    engine.rnd().u8()
    engine.observe_target(10.0, "b")
    engine.collect_health_metrics()
    engine.inc_samples_run()

    h.assert_true(engine._has_targets())

    // Best score for "a" is 5.0, not 3.0 (the worse score was rejected)
    match engine._target_score("a")
    | let s: F64 => h.assert_eq[F64](s, 5.0)
    else h.fail("expected score for label 'a'")
    end

    match engine._target_score("b")
    | let s: F64 => h.assert_eq[F64](s, 10.0)
    else h.fail("expected score for label 'b'")
    end

    // Non-existent label returns None
    h.assert_true(engine._target_score("z") is None)

class \nodoc\ iso _TargetPoolNaNTest is UnitTest
  """
  observe_target rejects NaN scores: returns false, leaves the pool
  unchanged.
  """
  fun name(): String => "target_pool/nan"

  fun apply(h: TestHelper) =>
    let params = PropertyParams(where num_samples' = 10)
    let engine = _GenerationEngine(params, "test", h.env)

    // Establish a valid best score
    engine.begin_sample()
    engine.rnd().u8()
    h.assert_true(engine.observe_target(10.0, "a"))
    engine.collect_health_metrics()
    engine.inc_samples_run()

    // NaN must not replace it
    engine.begin_sample()
    engine.rnd().u8()
    let nan = F64(0) / F64(0)
    h.assert_false(engine.observe_target(nan, "a"))
    engine.collect_health_metrics()
    engine.inc_samples_run()

    match engine._target_score("a")
    | let s: F64 => h.assert_eq[F64](s, 10.0)
    else h.fail("NaN displaced the best score")
    end

    // NaN as the first score for a label is also rejected
    engine.begin_sample()
    engine.rnd().u8()
    h.assert_false(engine.observe_target(nan, "b"))
    engine.collect_health_metrics()
    engine.inc_samples_run()

    h.assert_true(engine._target_score("b") is None)

    // Valid scores still work after NaN rejection
    engine.begin_sample()
    engine.rnd().u8()
    h.assert_true(engine.observe_target(20.0, "a"))
    engine.collect_health_metrics()
    engine.inc_samples_run()

    match engine._target_score("a")
    | let s: F64 => h.assert_eq[F64](s, 20.0)
    else h.fail("valid score after NaN rejection failed")
    end

class \nodoc\ iso _EffectiveChoicesTest is UnitTest
  """
  After a targeted replay, capture_failure preserves the full choice
  sequence in draw order.
  """
  fun name(): String => "target_pool/effective_choices"

  fun apply(h: TestHelper) =>
    let params = PropertyParams(where num_samples' = 100)
    let engine = _GenerationEngine(params, "test", h.env)

    engine.begin_sample()
    engine.rnd().u8(0, 100)
    engine.rnd().u8(0, 50)
    engine.observe_target(10.0, "x")
    engine.collect_health_metrics()
    engine.inc_samples_run()

    var found_targeted = false
    var attempt: USize = 0
    while (not found_targeted) and (attempt < 200) do
      engine.begin_sample()
      if engine._is_targeted() then
        engine.rnd().u8(0, 100)
        engine.rnd().u8(0, 50)
        engine.capture_failure()
        let choices = engine.failing_choices()
        h.assert_true(
          choices.size() >= 2,
          "targeted sample produced " + choices.size().string() +
            " choices, expected >= 2")
        found_targeted = true
      else
        engine.rnd().u8(0, 100)
        engine.rnd().u8(0, 50)
        engine.observe_target(5.0, "x")
      end
      engine.collect_health_metrics()
      engine.inc_samples_run()
      attempt = attempt + 1
    end

    h.assert_true(
      found_targeted,
      "no targeted sample appeared in 200 attempts")

class \nodoc\ iso _TargetedMaxU8Property is Property[U8]
  """
  Targets the generated value itself as score. The targeting feedback
  loop should bias later samples toward higher U8 values.
  """
  fun name(): String => "targeted/max_u8"

  fun params(): PropertyParams =>
    PropertyParams(where num_samples' = 200, seed' = 42)

  fun gen(): Generator[U8] => Generators.u8()

  fun ref property(arg1: U8, h: PropertyHelper) =>
    h.target(arg1.f64())
    h.assert_true(arg1 <= U8.max_value())

class \nodoc\ iso _AdjacentFloatTest is UnitTest
  fun name(): String => "shrinker/adjacent_float"

  fun apply(h: TestHelper) ? =>
    // The midpoint of these adjacent values rounds up to hi.
    let lo: F64 = 1.0000000000000002
    let hi: F64 = 1.0000000000000004
    let spans: Array[_Span val] val = recover val Array[_Span val] end
    let choices: Array[_Choice val] val = [_FloatChoice(hi, lo, hi)]
    let shrinker = _Shrinker(choices, spans, 1)
    let iter = _LowerChoicesIter(shrinker)
    let first = iter.next()?
    h.assert_eq[F64](lo, (first(0)? as _FloatChoice).value)
    var attempts: USize = 1
    while (attempts < 5) and iter.has_next() do
      let candidate = iter.next()?
      if (candidate(0)? as _FloatChoice).value == hi then
        shrinker.accept(candidate, spans)
      end
      attempts = attempts + 1
    end
    h.assert_false(iter.has_next())
    h.assert_eq[USize](0, shrinker.reductions())
    h.assert_true(_ChoiceSeqEq(choices, shrinker.current_choices()))

class \nodoc\ iso _TargetDrawOrderTest is UnitTest
  fun name(): String => "target_pool/draw_order"

  fun apply(h: TestHelper) ? =>
    let engine = _GenerationEngine(PropertyParams(2, 23, 0), "order", h.env)
    let rnd = engine.rnd()
    engine.begin_sample()
    rnd.usize(1, 1)
    h.assert_false(rnd.bool())
    h.assert_false(rnd.bool())
    engine.observe_target(1.0, "")
    engine.collect_health_metrics()
    engine.inc_samples_run()

    // Seed 23 changes the first Boolean. The new branch draws an
    // integer before consuming the second Boolean from the target.
    engine.begin_sample()
    h.assert_true(engine._is_targeted())
    rnd.usize(1, 1)
    h.assert_true(rnd.bool())
    rnd.start_span(SpanElement)
    h.assert_eq[U8](7, rnd.u8(7, 7))
    rnd.end_span()?
    rnd.start_span(SpanElement)
    h.assert_true(rnd.bool())
    rnd.end_span()?
    h.assert_eq[USize](3, rnd._consumed())
    engine.capture_failure()
    let choices = engine.failing_choices()
    let expected: Array[_Choice val] val =
      [ _IntChoice(1, 1, 1, 1)
        _BoolChoice(true)
        _IntChoice(7, 7, 7, 7)
        _BoolChoice(true) ]
    h.assert_true(_ChoiceSeqEq(expected, choices))
    h.assert_array_eq[_Span](
      [_Span(2, 3, SpanElement); _Span(3, 4, SpanElement)],
      engine.failing_spans())
    engine.replay(choices)
    rnd.usize(1, 1)
    h.assert_true(rnd.bool())
    h.assert_eq[U8](7, rnd.u8(7, 7))
    h.assert_true(rnd.bool())
    h.assert_false(rnd._replay_exhausted())
    h.assert_eq[USize](4, rnd._consumed())

class \nodoc\ iso _TargetMetadataTest is UnitTest
  fun name(): String => "target_pool/draw_metadata"

  fun apply(h: TestHelper) =>
    let rnd = Randomness(23)
    let choices: Array[_Choice val] val =
      [ _IntChoice(20, 0, 20)
        _U128Choice(2, 0, 20)
        _FloatChoice(20, 0, 20)
        _FloatChoice(F64(0) / F64(0), 0, 20)
        _BoolChoice(true, true)
        _BoolChoice(false, true)
        _BoolChoice(false) ]
    rnd._replay(choices, true)
    h.assert_eq[U8](9, rnd.u8(3, 9))
    h.assert_eq[U128](3, rnd.u128(3, 9))
    h.assert_eq[F64](9, rnd.f64(3, 9))
    h.assert_eq[F64](3, rnd.f64(3, 9))
    h.assert_true(rnd.bool())
    h.assert_false(rnd.biased_bool(1, 1))
    h.assert_true(rnd.forced_bool(true))
    let expected: Array[_Choice val] val =
      [ _IntChoice(9, 3, 9, 3)
        _U128Choice(3, 3, 9, 3)
        _FloatChoice(9, 3, 9)
        _FloatChoice(3, 3, 9)
        _BoolChoice(true)
        _BoolChoice(false)
        _BoolChoice(true, true) ]
    h.assert_true(_ChoiceSeqEq(expected, rnd._snapshot_choices()))
    h.assert_false(rnd._replay_exhausted())
    rnd._replay(choices)
    rnd.u8(3, 9)
    h.assert_eq[USize](0, rnd._choices_size())
    rnd._replay(choices, true)
    rnd._start_recording()
    h.assert_false(rnd._recording_target())
    rnd._replay(choices, true)
    rnd._reset()
    h.assert_false(rnd._recording_target())
