use @pony_exitcode[None](code: I32)

class Tracker
  var disposed: I32 = 0

  new create() =>
    None

class Disposable
  let _tracker: Tracker

  new create(tracker: Tracker) =>
    _tracker = tracker

  fun ref dispose() =>
    _tracker.disposed = _tracker.disposed + 1

primitive P
  fun in_conditional(cond: Bool, tracker: Tracker): I32 =>
    if cond then
      with d = Disposable(tracker) do
        return 1
      end
    end
    20

  fun in_loop(cond: Bool, tracker: Tracker): I32 =>
    while cond do
      with d = Disposable(tracker) do
        return 2
      end
    end
    40

  fun every_path_returns(cond: Bool, tracker: Tracker) =>
    with d = Disposable(tracker) do
      if cond then return else return end
    end

actor Main
  new create(env: Env) =>
    let tracker = Tracker
    let a = P.in_conditional(true, tracker)
    let b = P.in_loop(true, tracker)
    let c = P.in_conditional(false, tracker)
    P.every_path_returns(true, tracker)
    @pony_exitcode(a + b + c + (tracker.disposed * 10))
