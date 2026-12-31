type StepResult[Cmd] is (Cmd | StepReject | StepFail)
  """
  The return type of `StatefulProperty.step()`.
  """

primitive StepReject
  """
  Returned from `step()` when a command is invalid for the current state.
  If a generated sample has already failed, PonyTest reports the failure
  and stops. This includes failed assertions and invariants from
  earlier steps. In async mode, it also includes a failed action or
  a call to `complete(false)`. PonyTest does not shrink or save a
  rejected sample.

  A retry starts without any actions, completions, coverage or target
  scores from the rejected sample. PonyTest keeps the log and the
  property timeout. Each attempt counts toward
  `num_samples`. More than `max_generator_retries` consecutive rejections
  fail the property, even on the last attempt. Otherwise PonyTest starts
  a fresh sample if any attempts remain.

  When a step rejects a saved input, PonyTest skips the input only
  if no check failed. If the replay failed, PonyTest reports the
  failure and keeps the file. It drops pending actions and keeps
  the log and the property timeout. If a step rejects a shrink
  candidate, PonyTest keeps the previous failure.

  Return `StepFail` to report a failed step.
  """

primitive StepFail
  """
  Returned from `step()` when the system under test fails. PonyTest
  can shrink a failing generated sample. During replay, it reports
  the failure even if the saved input was incomplete.
  """

class ref StatefulContext[S, M]
  """
  The system under test and the reference model for the current sample.

  In `step`, the context is `ref` — both `sut` and `model` can be read
  and written. In `invariant` and `final_check`, the context is `box` —
  viewpoint adaptation makes `ctx.sut` and `ctx.model` read-only.

  S and M should be `ref` or `val` capability types. `iso` gives `tag`
  through the `box` view (unusable); `trn` gives `box` where mutation
  was expected.
  """
  var sut: S
  var model: M

  new ref create(sut': S, model': M) =>
    sut = consume sut'
    model = consume model'

trait StatefulProperty[S, M, Cmd: Stringable val]
  """
  A stateful property test with interleaved command generation and
  execution.

  S is the system under test (`ref` or `val` capability). M is the
  reference model (`ref` or `val`). Cmd is a union of `val` command
  classes, each `Stringable`.

  Each sample creates fresh state via `initial_sut()` and
  `initial_model()`, draws a step count uniformly from
  [1, max_steps()], then for each step calls `step` to generate and
  execute a command, followed by `invariant` to check model-SUT
  agreement. After all steps, `final_check` runs once. PonyTest can
  shrink a failing sample unless a step rejects it.

  If a saved input or shrink candidate lacks a choice of the
  required kind, `Randomness` can draw a fresh value. PonyTest stops
  replay when the step returns. It skips the invariant for that
  step and skips `final_check`. It handles the incomplete replay
  as it does a `StepReject`. It cannot undo a draw or other effects
  of the step. If the step count itself is missing or has the wrong
  type, no step runs.

  `step()` returns `StepResult[Cmd]`. Return the command
  on success, `StepReject` when the command is invalid for the current
  state, or `StepFail` when the system under test breaks. Rejecting a
  generated sample cannot cancel an earlier failure.

  Factory methods must be deterministic: given the same starting point,
  they produce equivalent state. They are called once per sample and
  once per shrink replay. Non-deterministic factories cause the shrinker
  to accept or reject candidates incorrectly.

  All mutable per-sample state belongs in `ctx.sut` and `ctx.model`,
  not on `self`. Fields on the implementing class persist between
  samples and shrink replays.
  """

  fun name(): String
    """
    The test name.
    """

  fun params(): PropertyParams =>
    """
    Parameters controlling sample count, seed, shrink budget, and
    timeout.
    """
    PropertyParams

  fun max_steps(): USize =>
    """
    Maximum number of steps per sample. The actual count for each sample
    is drawn uniformly from [1, max_steps()].
    """
    50

  fun initial_sut(): S^
    """
    The initial system under test.
    """

  fun initial_model(): M^
    """
    The initial model state.
    """

  fun ref step(
    ctx: StatefulContext[S, M],
    rnd: Randomness,
    h: PropertyHelper)
    : StepResult[Cmd]
    """
    Generate and apply a command to `ctx.sut` and `ctx.model`.

    Return the command on success, `StepReject` when the command is
    invalid for the current state, or `StepFail` when the system under
    test breaks. Check the command before you make assertions about
    its result. See `StepReject` for the retry rules.
    `StepFail` ends the sequence and reports the failing step.
    """

  fun invariant(ctx: StatefulContext[S, M] box, h: PropertyHelper): Bool =>
    """
    PonyTest checks each command until an invariant returns `false`.
    It skips this check if the step rejects the input, fails or
    needs a choice missing from the replay. A later `StepReject`
    cannot cancel a failed invariant or assertion on a generated
    sample or saved input.

    The context is `box` (read-only). Use `h.assert_*` methods and
    chain with `and`:

        fun invariant(ctx: ..., h: PropertyHelper): Bool =>
          h.assert_eq[USize](ctx.model.size(), ctx.sut.size()) and
            h.assert_true(ctx.sut.size() <= ctx.sut.capacity())

    Default returns `true` (no failure).
    """
    true

  fun final_check(ctx: StatefulContext[S, M] box, h: PropertyHelper): Bool =>
    """
    End-of-sequence check after all steps complete. PonyTest skips
    this check after `StepFail`, `StepReject` or an incomplete replay.
    The context is `box` (read-only).
    Default returns `true` (no failure).
    """
    true

class iso _StatefulPropertyTest[S, M, Cmd: Stringable val]
  is UnitTest
  """
  Wraps a StatefulProperty for use as a PonyTest UnitTest.
  """
  var _prop: (StatefulProperty[S, M, Cmd] iso | None)
  let _name: String

  new iso create(
    prop: StatefulProperty[S, M, Cmd] iso,
    name': (String | None) = None)
  =>
    _name =
      match \exhaustive\ name'
      | None => prop.name()
      | let s: String => s
      end
    _prop = consume prop

  fun name(): String => _name

  fun ref apply(h: TestHelper) ? =>
    """
    Run the wrapped stateful property test.
    """
    let prop = ((_prop = None) as StatefulProperty[S, M, Cmd] iso^)
    let params = prop.params()
    let exec =
      recover iso
        _StatefulPropertyExec[S, M, Cmd](consume prop, params, h, h.env)
      end
    h._start_property(consume exec)
