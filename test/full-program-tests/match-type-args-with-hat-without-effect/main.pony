// A ^ on val, ref, box or tag doesn't make another type, so these pairs of
// types match. A union pattern that has both types of a pair that differ in
// iso and iso^ takes every value of them.
class C

class G[X: #any*]
  new create() => None

trait T[X]

class K[X] is T[X]
  new create() => None

interface J[X]
  fun j(): (X | None)

class M[X] is J[X]
  new create() => None
  fun j(): (X | None) => None

type ValHat is String val^

primitive P
  fun hat_in_pattern(x: (G[String val] | None)): String =>
    match x | let y: G[String val^] => "ok" else "no" end

  fun hat_in_operand(x: (G[String val^] | None)): String =>
    match x | let y: G[String val] => "ok" else "no" end

  fun hat_on_ref(x: (G[C ref^] | None)): String =>
    match x | let y: G[C ref] => "ok" else "no" end

  fun hat_on_box(x: (K[C box] | None)): String =>
    match x | let y: T[C box^] => "ok" else "no" end

  fun hat_on_tag(x: (T[C tag^] | None)): String =>
    match x | let y: K[C tag] => "ok" else "no" end

  fun interface_pattern(x: (M[C ref^] | None)): String =>
    match x | let y: J[C ref] => "ok" else "no" end

  fun nested(x: (G[G[ValHat]] | None)): String =>
    match x | let y: G[G[String val]] => "ok" else "no" end

  fun union_pattern(x: (G[C iso] | None)): String =>
    match x | let y: (G[C iso] | G[C iso^]) => "ok" else "no" end

actor Main
  new create(env: Env) =>
    env.out.print(P.hat_in_pattern(G[String val]))
    env.out.print(P.hat_in_operand(G[String val^]))
    env.out.print(P.hat_on_ref(G[C ref^]))
    env.out.print(P.hat_on_box(K[C box]))
    env.out.print(P.hat_on_tag(K[C tag^]))
    env.out.print(P.interface_pattern(M[C ref^]))
    env.out.print(P.nested(G[G[ValHat]]))
    env.out.print(P.union_pattern(G[C iso]))
