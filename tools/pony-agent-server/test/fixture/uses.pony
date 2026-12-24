use c = "assert"
use @getpid[I32]()

primitive ScopeUses
  fun apply() =>
    @getpid()
    ifdef posix or windows then
      @getpid()
      let in_clause: U8 = 1
    end
