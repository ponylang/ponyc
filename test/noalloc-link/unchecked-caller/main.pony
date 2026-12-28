use "lib"

// The object stays on the stack only if LTO inlines Mix, as it does here.
primitive Marked
  fun \noalloc, inline\ apply(keeper: Keeper, n: U64): U64 =>
    Mix(keeper, Object(n), n, false)

interface val Step
  fun apply(keeper: Keeper, n: U64): U64

// Nothing checks the code of this method. LTO inlines Marked into a branch that
// it takes for one that rarely runs, and it doesn't inline Mix there.
primitive Unchecked is Step
  fun \noinline\ apply(keeper: Keeper, n: U64): U64 =>
    if n > 1 then
      if (n % 3) == 2 then
        if (n % 5) == 2 then
          if (n % 7) == 2 then
            if (n % 11) == 2 then
              if (n % 13) == 2 then
                return Marked(keeper, n)
              end
            end
          end
        end
      end
    end
    n

primitive Allocates is Step
  fun \noinline\ apply(keeper: Keeper, n: U64): U64 =>
    Mix(keeper, Object(n), n, n > 1)

primitive Nothing is Step
  fun \noinline\ apply(keeper: Keeper, n: U64): U64 => n

actor Main
  let _keeper: Keeper = Keeper

  new create(env: Env) =>
    // Each remainder that the method looks for is 2.
    let n = (U64(3 * 5 * 7 * 11 * 13) * env.args.size().u64()) + 2
    env.out.print((Unchecked(_keeper, n) == Marked(_keeper, n)).string())

    for step in [as Step: Unchecked; Allocates].values() do
      env.out.print(
        if _uses_heap(step, n) then "uses the heap" else "no heap" end)
    end

  fun ref _uses_heap(step: Step, n: U64): Bool =>
    """
    If `step` uses the heap, the objects that this allocates before and after it
    are further apart. A new part of the heap can start between two objects, so
    one try with the same distance as without a step is enough.
    """
    var i: USize = 0
    while i < 8 do
      if _distance(step, n) == _distance(Nothing, n) then return false end
      i = i + 1
    end
    true

  fun ref _distance(step: Step, n: U64): USize =>
    let before = _address(n)
    step(_keeper, n)
    _address(n) - before

  fun ref _address(n: U64): USize =>
    let o = Object(n)
    _keeper.kept = o
    digestof o
