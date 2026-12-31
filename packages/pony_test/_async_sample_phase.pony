trait _AsyncSamplePhase is _PropertyPhase
  fun sample_complete(success: Bool, runner: _TestRunner ref) =>
    runner._complete_async_sample(success)

  fun action_complete(name: String, success: Bool, runner: _TestRunner ref) =>
    if not success then
      runner._log("Action failed: " + name, false)
      sample_complete(false, runner)
      return
    end

    runner._log("Action completed: " + name, true)

    if runner._remove_prop_action(name) then
      if not runner._has_pending_actions() then
        runner._check_sample_actions()
      end
    else
      runner._log_unexpected_action(name)
    end

  fun expect_action(name: String, runner: _TestRunner ref) =>
    runner._add_prop_action(name)

primitive _AsyncSampling is _AsyncSamplePhase
  fun in_replay(): Bool => false

  fun decide(exec: _PropertyExecution, runner: _TestRunner ref) =>
    runner._finish_async_sample(exec)

primitive _AsyncShrinking is _AsyncSamplePhase
  fun in_replay(): Bool => false

  fun decide(exec: _PropertyExecution, runner: _TestRunner ref) =>
    runner._finish_shrink_candidate(exec)

primitive _AsyncRegressionReplay is _AsyncSamplePhase
  fun in_replay(): Bool => true

  fun decide(exec: _PropertyExecution, runner: _TestRunner ref) =>
    runner._finish_regression_replay(exec)
