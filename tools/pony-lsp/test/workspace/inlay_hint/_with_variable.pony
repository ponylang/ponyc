class _HintDisposable
  new ref create() => None
  fun ref dispose() => None

class _HintWith
  fun box one(): None val =>
    with a = _HintDisposable do
      a.dispose()
    end
