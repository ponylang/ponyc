"""
Runs `.>` on intersections and unions whose members have the same method with
different receiver capabilities, and then calls methods on the result. The exit
code combines what the methods return with how many of the chained calls ran.
"""
use @pony_exitcode[None](code: I32)

class Log
  var entries: I32 = 0

interface Keeps
  fun ref add(log: Log ref)
  fun box value(): I32

interface Tags
  fun tag add(log: Log ref)
  fun tag id(): I32

class Both
  fun tag add(log: Log ref) => log.entries = log.entries + 1
  fun box value(): I32 => 3
  fun tag id(): I32 => 4

class Holds
  var held: (Log ref | None) = None
  fun ref add(log: Log ref) =>
    log.entries = log.entries + 1
    held = log
  fun box value(): I32 =>
    match held
    | let log: Log box => log.entries
    else
      0
    end

primitive Chains
  fun intersection(x: (Keeps iso & Tags iso), log: Log): I32 =>
    let y: (Keeps ref & Tags ref) = (consume x).>add(log)
    (y.value() * 5) + y.id()

  fun swapped(x: (Tags iso & Keeps iso), log: Log): I32 =>
    let y: (Tags ref & Keeps ref) = (consume x).>add(log)
    (y.value() * 5) + y.id()

  fun union(x: (Holds iso | Both iso), log: Log): I32 =>
    match \exhaustive\ (consume x).>add(log)
    | let h: Holds ref => h.value()
    | let b: Both iso => (b.value() * 5) + b.id()
    end

actor Main
  new create(env: Env) =>
    let log: Log ref = Log
    var sum = Chains.intersection(recover Both end, log)
    sum = sum + Chains.swapped(recover Both end, log)
    // The log has two entries before this call, which adds a third.
    sum = sum + Chains.union(recover Holds end, log)
    sum = sum + Chains.union(recover Both end, log)
    @pony_exitcode(sum + (log.entries * 10))
