trait _PropertyPhase
  """
  One phase of the property test lifecycle. Async completion events
  dispatch through the current phase so each handles completions in
  its own way.
  """

  fun in_replay(): Bool

  fun decide(exec: _PropertyExecution, runner: _TestRunner ref)

  fun sample_complete(success: Bool, runner: _TestRunner ref)

  fun action_complete(name: String, success: Bool, runner: _TestRunner ref)

  fun expect_action(name: String, runner: _TestRunner ref)

primitive _PropertyIdle is _PropertyPhase
  fun in_replay(): Bool => false

  fun decide(exec: _PropertyExecution, runner: _TestRunner ref) =>
    None

  fun sample_complete(success: Bool, runner: _TestRunner ref) =>
    None

  fun action_complete(name: String, success: Bool, runner: _TestRunner ref) =>
    None

  fun expect_action(name: String, runner: _TestRunner ref) =>
    None

primitive _SyncSampling is _PropertyPhase
  fun in_replay(): Bool => false

  fun decide(exec: _PropertyExecution, runner: _TestRunner ref) =>
    runner._finish_sync_sample(exec)

  fun sample_complete(success: Bool, runner: _TestRunner ref) =>
    runner._log(
      "async sample complete during sync sampling, discarding", true)

  fun action_complete(name: String, success: Bool, runner: _TestRunner ref) =>
    runner._log(
      "async action complete during sync sampling, discarding", true)

  fun expect_action(name: String, runner: _TestRunner ref) =>
    runner._log(
      "expect_action during sync sampling, discarding", true)

primitive _SyncShrinking is _PropertyPhase
  fun in_replay(): Bool => false

  fun decide(exec: _PropertyExecution, runner: _TestRunner ref) =>
    runner._finish_shrink_candidate(exec)

  fun sample_complete(success: Bool, runner: _TestRunner ref) =>
    runner._log(
      "async sample complete during sync shrinking, discarding", true)

  fun action_complete(name: String, success: Bool, runner: _TestRunner ref) =>
    runner._log(
      "async action complete during sync shrinking, discarding", true)

  fun expect_action(name: String, runner: _TestRunner ref) =>
    runner._log(
      "expect_action during sync shrinking, discarding", true)

primitive _SyncRegressionReplay is _PropertyPhase
  fun in_replay(): Bool => true

  fun decide(exec: _PropertyExecution, runner: _TestRunner ref) =>
    runner._finish_regression_replay(exec)

  fun sample_complete(success: Bool, runner: _TestRunner ref) =>
    runner._log(
      "async sample complete during sync replay, discarding", true)

  fun action_complete(name: String, success: Bool, runner: _TestRunner ref) =>
    runner._log(
      "async action complete during sync replay, discarding", true)

  fun expect_action(name: String, runner: _TestRunner ref) =>
    runner._log(
      "expect_action during sync replay, discarding", true)
