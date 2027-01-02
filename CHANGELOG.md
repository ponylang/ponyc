# Change Log

All notable changes to the Pony compiler and standard library will be documented in this file. This project adheres to [Semantic Versioning](http://semver.org/) and [Keep a CHANGELOG](http://keepachangelog.com/).

## [unreleased] - unreleased

### Fixed

- Fix false errors from `iftype` in `_final`, consumed-field, and `runtime_override_defaults` checks ([PR #9895](https://github.com/ponylang/ponyc/pull/9895))
- Reject `addressof` of a bare lambda that can have another signature ([PR #9343](https://github.com/ponylang/ponyc/pull/9343))
- Write a null terminator in `String.unshift` ([PR #9819](https://github.com/ponylang/ponyc/pull/9819))
- Accept an argument that all members of a union take when the union is in an intersection ([PR #9824](https://github.com/ponylang/ponyc/pull/9824))
- Show type names and link labels when pony-doc has no destination ([PR #9714](https://github.com/ponylang/ponyc/pull/9714))
- Accept each type whose values are all `Bool` ([PR #9680](https://github.com/ponylang/ponyc/pull/9680))
- Accept a union of one primitive where a primitive is needed ([PR #9680](https://github.com/ponylang/ponyc/pull/9680))
- Don't mutate a `for` with more than one iterator as an `and` ([PR #9680](https://github.com/ponylang/ponyc/pull/9680))
- Fix extra folding ranges for a `for` in pony-lsp ([PR #9680](https://github.com/ponylang/ponyc/pull/9680))
- Recover a union by the types that its values can have ([PR #9673](https://github.com/ponylang/ponyc/pull/9673))
- Accept a union that can be sent as a parameter of a behaviour ([PR #9673](https://github.com/ponylang/ponyc/pull/9673))
- Fix method lookup on a union for `.>` and partial application ([PR #9673](https://github.com/ponylang/ponyc/pull/9673))
- Accept a match on a type parameter that is constrained by another one ([PR #9661](https://github.com/ponylang/ponyc/pull/9661))
- Accept a union of one concrete type as a type argument that has to be concrete ([PR #9661](https://github.com/ponylang/ponyc/pull/9661))
- Fix slow compilation of programs with type aliases that use each other many times ([PR #9661](https://github.com/ponylang/ponyc/pull/9661))
- Fix a stack overflow in `Iter` when the source raises many errors ([PR #9660](https://github.com/ponylang/ponyc/pull/9660))
- Fix capability checks on unions with redundant members ([PR #9634](https://github.com/ponylang/ponyc/pull/9634))
- Fix non-transitive interface subtyping that could call the wrong method or crash ([PR #9599](https://github.com/ponylang/ponyc/pull/9599))
- Merge `this` capability for `fun box` calls on generic unions and type parameters ([PR #9605](https://github.com/ponylang/ponyc/pull/9605))
- Simplify invariant `this->` viewpoints ([PR #9530](https://github.com/ponylang/ponyc/pull/9530))
- Fix capability recovery and capability checks for viewpoint-adapted and intersection types ([PR #9454](https://github.com/ponylang/ponyc/pull/9454))
- Fix order-dependent checking of inherited `iftype` specializations ([PR #9428](https://github.com/ponylang/ponyc/pull/9428))
- Fix a crash when you read a field through a `tag` ([PR #9361](https://github.com/ponylang/ponyc/pull/9361))
- Fix valid programs rejected because of a capability on a type parameter that stands for a tuple ([PR #9242](https://github.com/ponylang/ponyc/pull/9242))
- Fix a compiler crash for an array literal in a tuple whose type is an alias ([PR #9205](https://github.com/ponylang/ponyc/pull/9205))
- Fix numeric-literal type inference in `iftype` branches ([PR #9084](https://github.com/ponylang/ponyc/pull/9084))
- Fix `match` and `as` mixing up types that differ only in a `^` ([PR #9065](https://github.com/ponylang/ponyc/pull/9065))
- Fix lost messages and failed matches with `iso!` and `trn!` type arguments ([PR #9065](https://github.com/ponylang/ponyc/pull/9065))
- Fix `http_client` missing a response to a request that is still being sent ([PR #8863](https://github.com/ponylang/ponyc/pull/8863))
- Fix partial applications that ran the wrong default argument ([PR #8981](https://github.com/ponylang/ponyc/pull/8981))
- Fix valid calls rejected because of an `iftype` branch that doesn't run ([PR #8981](https://github.com/ponylang/ponyc/pull/8981))
- Fix calls that ran the wrong default argument ([PR #8893](https://github.com/ponylang/ponyc/pull/8893))
- Fix valid calls rejected because of an omitted argument ([PR #8893](https://github.com/ponylang/ponyc/pull/8893))
- Fix valid matches and garbage collection traces rejected due to disjoint intersection members ([PR #8895](https://github.com/ponylang/ponyc/pull/8895))
- Fix writes to a `val` through the value of a `try`, `with`, or loop ([PR #8849](https://github.com/ponylang/ponyc/pull/8849))
- Fix union-typed array literals bypassing implicit `recover iso` capability checks ([PR #8835](https://github.com/ponylang/ponyc/pull/8835))
- Fix type argument inference with an array literal that isn't the value of an argument ([PR #8760](https://github.com/ponylang/ponyc/pull/8760))
- Fix the types in the error for conflicting type arguments ([PR #8746](https://github.com/ponylang/ponyc/pull/8746))
- Fix inferred type arguments that depend on the order of the arguments ([PR #8746](https://github.com/ponylang/ponyc/pull/8746))
- Fix calls on unions and intersections that depend on the order of the types ([PR #8731](https://github.com/ponylang/ponyc/pull/8731))
- Fix `iftype` results for methods with an `iso^` or `trn^` type argument ([PR #8736](https://github.com/ponylang/ponyc/pull/8736))
- Fix `ponyc` rejecting some viewpoints of a type parameter with a union constraint ([PR #8684](https://github.com/ponylang/ponyc/pull/8684))
- Fix matches that bind a tuple as a narrower type ([PR #8694](https://github.com/ponylang/ponyc/pull/8694))
- Fix wrong memory access with unions of tuples ([PR #8694](https://github.com/ponylang/ponyc/pull/8694))
- Fix `return` in lambdas inside constructors, behaviours and field initialisers ([PR #8649](https://github.com/ponylang/ponyc/pull/8649))
- Fix valid array literals and lambdas rejected in conditions and calls ([PR #8639](https://github.com/ponylang/ponyc/pull/8639))
- Fix false "this pattern can never match" errors in generic code ([PR #8619](https://github.com/ponylang/ponyc/pull/8619))
- Fix matches that could crash or break reference capabilities ([PR #8619](https://github.com/ponylang/ponyc/pull/8619))
- Fix a crash when a primitive's `eq` doesn't take the primitive ([PR #8619](https://github.com/ponylang/ponyc/pull/8619))
- Fix wrong `pony-agent-server` answers in field initialisers ([PR #8596](https://github.com/ponylang/ponyc/pull/8596))
- Fix wrong names, kinds, and reasons in the `scope` query of `pony-agent-server` ([PR #8596](https://github.com/ponylang/ponyc/pull/8596))
- Fix the capability of `this` in a method that a primitive inherits ([PR #8723](https://github.com/ponylang/ponyc/pull/8723))
- Fix compiler crash on calling a method on a primitive with a mutable receiver ([PR #8723](https://github.com/ponylang/ponyc/pull/8723))
- Fix the `inspect` query of `pony-agent-server` for loop variables and array literals ([PR #8714](https://github.com/ponylang/ponyc/pull/8714))
- Fix missing hover in `pony-lsp` on type names and loop variables ([PR #8714](https://github.com/ponylang/ponyc/pull/8714))
- Fix missing hover in `pony-lsp` on `match` variables and type parameters ([PR #8714](https://github.com/ponylang/ponyc/pull/8714))
- Fix the definition range of a narrowed type parameter in `pony-lsp` ([PR #8714](https://github.com/ponylang/ponyc/pull/8714))
- Fix wrong answers of `pony-agent-server` and `pony-lsp` for local variables ([PR #8696](https://github.com/ponylang/ponyc/pull/8696))
- Fix the `scope` query of `pony-agent-server` rejecting fields that you can use in a `recover` block ([PR #8696](https://github.com/ponylang/ponyc/pull/8696))
- Fix `pony-agent-server` calling a name inaccessible although an `iftype` makes it sendable ([PR #8681](https://github.com/ponylang/ponyc/pull/8681))
- Fix `pony-agent-server` listing methods that you can't call through a viewpoint ([PR #8668](https://github.com/ponylang/ponyc/pull/8668))
- Fix `AST.get` in `pony_compiler` never finding a name ([PR #8596](https://github.com/ponylang/ponyc/pull/8596))
- Fix partial constructors called through a type parameter ([PR #8309](https://github.com/ponylang/ponyc/pull/8309))
- Fix `iftype` in a default argument used by generic code ([PR #8309](https://github.com/ponylang/ponyc/pull/8309))
- Fix false errors for an error point in an assignment that consumes a field ([PR #8270](https://github.com/ponylang/ponyc/pull/8270))
- Fix rejection of bare methods on type parameters with a constructable constraint ([PR #8275](https://github.com/ponylang/ponyc/pull/8275))
- Fix rejection of partially applied bare methods on `this` and on fields ([PR #8275](https://github.com/ponylang/ponyc/pull/8275))
- Fix compiler crash when taking the address of a bare method through an abstract type ([PR #8273](https://github.com/ponylang/ponyc/pull/8273))
- Fix `_final` methods that could send a message through a type parameter ([PR #8226](https://github.com/ponylang/ponyc/pull/8226))
- Fix compiler crashes when a type parameter that needs a concrete type gets another type ([PR #8215](https://github.com/ponylang/ponyc/pull/8215))
- Fix rejection of valid type arguments for generic methods of a generic type ([PR #8215](https://github.com/ponylang/ponyc/pull/8215))
- Fix compiler crash when calling a generic method on an intersection type ([PR #8215](https://github.com/ponylang/ponyc/pull/8215))
- Fix compiler crash when a union type argument is one type written two ways ([PR #8215](https://github.com/ponylang/ponyc/pull/8215))
- Fix rejected `iftype` expressions whose branches each fit the declared type ([PR #8190](https://github.com/ponylang/ponyc/pull/8190))
- Fix false errors for a consumed variable that is assigned again before it is used ([PR #8181](https://github.com/ponylang/ponyc/pull/8181))
- Fix aliasing a viewpoint-adapted value keeping its `iso` or `trn` ([PR #8155](https://github.com/ponylang/ponyc/pull/8155))
- Fix a compiler crash with more than 32 nested `iftype` expressions ([PR #8143](https://github.com/ponylang/ponyc/pull/8143))
- Fix returning an `iso` or `trn` local from inside a `return` value ([PR #8143](https://github.com/ponylang/ponyc/pull/8143))
- Fix `Directory` operations bypassing the directory descriptor on Linux and the BSDs ([PR #8132](https://github.com/ponylang/ponyc/pull/8132))
- Fix `Path.rel` returning an empty string for network volume roots ([PR #8132](https://github.com/ponylang/ponyc/pull/8132))
- Fix false errors for an exhaustive `match` whose cases all jump away ([PR #8120](https://github.com/ponylang/ponyc/pull/8120))
- Fix false "undefined variable" and "not assigned" errors for variables assigned on every path ([PR #8077](https://github.com/ponylang/ponyc/pull/8077))
- Fix wrongly rejected types that inherit `iftype` method specializations ([PR #7906](https://github.com/ponylang/ponyc/pull/7906))
- Fix rejected `.>` chains on `iso` and `trn` receivers whose value is used ([PR #7993](https://github.com/ponylang/ponyc/pull/7993))
- Fix capability errors on union patterns where one member covers another ([PR #7916](https://github.com/ponylang/ponyc/pull/7916))
- Fix compiler crash when a matched class's type argument is a recursive type alias ([PR #7916](https://github.com/ponylang/ponyc/pull/7916))
- Fix garbage collection skipping objects in union elements inside tuples paired with `Any` ([PR #7822](https://github.com/ponylang/ponyc/pull/7822))
- Fix definite assignment and consume tracking for short-circuiting `and` and `or` ([PR #7791](https://github.com/ponylang/ponyc/pull/7791))
- Fix auto-recovery accepting method calls on aliased `iso` and `trn` receivers ([PR #7791](https://github.com/ponylang/ponyc/pull/7791))
- Fix crash when a while loop else clause uses a condition local ([PR #7785](https://github.com/ponylang/ponyc/pull/7785))
- Fix definite assignment check for variables assigned only in elseif and else branches ([PR #7785](https://github.com/ponylang/ponyc/pull/7785))
- Fix a tuple of unions being accepted as the union of its combinations ([PR #7774](https://github.com/ponylang/ponyc/pull/7774))
- Fix memory corruption from an asio event ID that an actor doesn't own ([PR #7780](https://github.com/ponylang/ponyc/pull/7780))
- Fix a crash when an actor creates an asio event in its `_final` ([PR #7780](https://github.com/ponylang/ponyc/pull/7780))
- Fix a crash when an asio event is destroyed right after it is unsubscribed ([PR #7780](https://github.com/ponylang/ponyc/pull/7780))
- Fix a socket leak when a TCP connection's `from` address doesn't resolve ([PR #7780](https://github.com/ponylang/ponyc/pull/7780))
- Fix a debug runtime abort when an asio event is unsubscribed twice ([PR #7780](https://github.com/ponylang/ponyc/pull/7780))
- Fix object literals that are actors rejecting `embed` fields and fields that aren't sendable ([PR #7751](https://github.com/ponylang/ponyc/pull/7751))
- Fix false constraint errors for lambdas and object literals in an `iftype` ([PR #8742](https://github.com/ponylang/ponyc/pull/8742))
- Fix the type of a `repeat` loop without an `else` clause ([PR #7701](https://github.com/ponylang/ponyc/pull/7701))
- Accept a class as an interface through the types it lists after `is` ([PR #7696](https://github.com/ponylang/ponyc/pull/7696))
- Fix a lambda being rejected for a local with the same name as a field that isn't set yet ([PR #7671](https://github.com/ponylang/ponyc/pull/7671))
- Fix a nested lambda capturing a field that isn't set yet or a consumed variable ([PR #7671](https://github.com/ponylang/ponyc/pull/7671))
- Fix `==` on object literals and lambdas that are primitives ([PR #7666](https://github.com/ponylang/ponyc/pull/7666))
- Fix tuple matches out of `Any` that broke reference capabilities ([PR #7662](https://github.com/ponylang/ponyc/pull/7662))
- Fix `return` at the end of a `with` block being rejected when the block isn't at the end of the method ([PR #7664](https://github.com/ponylang/ponyc/pull/7664))
- Fix an intersection not being a subtype of a union that contains a supertype of it ([PR #7356](https://github.com/ponylang/ponyc/pull/7356))
- Fix unsound types after an `iftype` ([PR #7329](https://github.com/ponylang/ponyc/pull/7329))
- Speed up scheduling actors ([PR #7225](https://github.com/ponylang/ponyc/pull/7225))
- Fix type alias capabilities that let a `box` method mutate its fields ([PR #7145](https://github.com/ponylang/ponyc/pull/7145))
- Fix a compiler crash on a type alias nested in a use of the same alias ([PR #7145](https://github.com/ponylang/ponyc/pull/7145))
- Fix capability changes lost on values of a type parameter's type ([PR #7122](https://github.com/ponylang/ponyc/pull/7122))
- Fix `DoNotOptimise.observe` not keeping writes ([PR #7099](https://github.com/ponylang/ponyc/pull/7099))
- Fix ponyc merging runtime bitcode built for another target ([PR #7021](https://github.com/ponylang/ponyc/pull/7021))
- Fix macOS programs built for a darwin target triple ([PR #7021](https://github.com/ponylang/ponyc/pull/7021))
- Fix object literals and lambdas that use consumed variables or variables with no value ([PR #7029](https://github.com/ponylang/ponyc/pull/7029))
- Fix FilePath.remove and Directory.remove following a symlink put in place of a directory ([PR #6917](https://github.com/ponylang/ponyc/pull/6917))
- Fix Count and VariableSize silently truncating lengths above 65535 ([PR #6632](https://github.com/ponylang/ponyc/pull/6632))
- Fix PonyTest regression database collisions between properties ([PR #6530](https://github.com/ponylang/ponyc/pull/6530))
- Fix MultipartFormData header injection via CR/LF in names and content types ([PR #6523](https://github.com/ponylang/ponyc/pull/6523))
- Fix C shims that include ponyassert.h ([PR #6495](https://github.com/ponylang/ponyc/pull/6495))
- Apply runtime tracing category changes to ASIO ([PR #6494](https://github.com/ponylang/ponyc/pull/6494))
- Fix compilation failure on OpenBSD and DragonFly BSD ([PR #6499](https://github.com/ponylang/ponyc/pull/6499))
- Fix `FilePath.from` letting `..` escape a `//` base path ([PR #6524](https://github.com/ponylang/ponyc/pull/6524))
- Fix TLS hostname verification accepting prefix matches ([PR #6528](https://github.com/ponylang/ponyc/pull/6528))
- Fix set and map generators silently returning fewer than `from` elements ([PR #6529](https://github.com/ponylang/ponyc/pull/6529))
- Fix `Path.rel` producing wrong results for cross-volume `//` paths on non-Windows ([PR #6532](https://github.com/ponylang/ponyc/pull/6532))
- Reject NaN target scores in pony_test target pool ([PR #6534](https://github.com/ponylang/ponyc/pull/6534))
- Fix `Generators.utf32_codepoint_string` hanging on all-surrogate code-point generators ([PR #6533](https://github.com/ponylang/ponyc/pull/6533))
- Fix Generators.f64 and f32 producing NaN with infinite bounds ([PR #6535](https://github.com/ponylang/ponyc/pull/6535))
- Add missing DEL (0x7F) to PonyCheck ASCII range primitives ([PR #6537](https://github.com/ponylang/ponyc/pull/6537))
- Fix identical NaN property failures reported as distinct ([PR #6538](https://github.com/ponylang/ponyc/pull/6538))
- Fix `XorOshiro128Plus(0, 0)` and `XorShift128Plus(0, 0)` producing only zeros ([PR #NNNN](https://github.com/ponylang/ponyc/pull/NNNN))
- Fix pony_test `Randomness` producing degenerate sequences for seed 0 ([PR #NNNN](https://github.com/ponylang/ponyc/pull/NNNN))
- Fix `XorOshiro128Plus(0, 0)` and `XorShift128Plus(0, 0)` producing only zeros ([PR #6539](https://github.com/ponylang/ponyc/pull/6539))
- Fix pony_test `Randomness` producing degenerate sequences for seed 0 ([PR #6539](https://github.com/ponylang/ponyc/pull/6539))
- Fix property-test shrinker counting identical candidates as reductions ([PR #6541](https://github.com/ponylang/ponyc/pull/6541))
- Fix `Generators.frequency` over-weighting the first entry ([PR #6540](https://github.com/ponylang/ponyc/pull/6540))
- Fix collection generator length distribution regression ([PR #6543](https://github.com/ponylang/ponyc/pull/6543))
- Fix float shrinking stopping short of the target ([PR #6542](https://github.com/ponylang/ponyc/pull/6542))
- Fix http_client sending bare CR and LF from Location headers into redirect requests ([PR #6545](https://github.com/ponylang/ponyc/pull/6545))
- Fix Format.int with FormatUTF32 ignoring width, fill, and align ([PR #6577](https://github.com/ponylang/ponyc/pull/6577))
- Fix `Path.rel` returning wrong results when the base is `"."` or `""` ([PR #6578](https://github.com/ponylang/ponyc/pull/6578))
- Fix cli `CommandSpec` accepting empty command names and names starting with `-` ([PR #6594](https://github.com/ponylang/ponyc/pull/6594))
- Fix cli `OptionSpec` and `ArgSpec` accepting unvalidated names ([PR #6613](https://github.com/ponylang/ponyc/pull/6613))
- Fix JSONPath parser accepting integers outside RFC 9535 range ([PR #6581](https://github.com/ponylang/ponyc/pull/6581))
- Fix Format AlignCenter with a multibyte fill character dropping right-hand padding ([PR #6584](https://github.com/ponylang/ponyc/pull/6584))
- Fix Random.int and Random.int_unbiased for U128 bounds above 2^64 ([PR #6582](https://github.com/ponylang/ponyc/pull/6582))
- Fix http_client sending Content-Length alongside a caller-set Transfer-Encoding ([PR #6583](https://github.com/ponylang/ponyc/pull/6583))
- Fix Path.split and Path.dir dropping the root from absolute paths ([PR #6585](https://github.com/ponylang/ponyc/pull/6585))
- Fix `ParseURIAuthority` accepting `:::` before an embedded IPv4 address ([PR #6593](https://github.com/ponylang/ponyc/pull/6593))
- Fix File/CreateFile callers leaving stale tails when writing shorter content ([PR #6580](https://github.com/ponylang/ponyc/pull/6580))
- Fix Iter.nth and Iter.find to error when n is 0 ([PR #6597](https://github.com/ponylang/ponyc/pull/6597))
- Fix `Iter.intersperse` looping forever when `n` is 0 ([PR #6602](https://github.com/ponylang/ponyc/pull/6602))
- Fix `Pbkdf2Sha256` raising on LibreSSL when the password is an empty `Array[U8]` ([PR #6603](https://github.com/ponylang/ponyc/pull/6603))
- Fix FrameDecoder looping forever on sub-byte frames and misplacing non-byte-aligned frames ([PR #6604](https://github.com/ponylang/ponyc/pull/6604))
- Fix http_client treating partial Transfer-Encoding matches as chunked ([PR #6614](https://github.com/ponylang/ponyc/pull/6614))
- Fix http_client request builder appending a second `?` when the path already has a query string ([PR #6601](https://github.com/ponylang/ponyc/pull/6601))
- Fix Path.clean stripping trailing separator from volume roots ([PR #6610](https://github.com/ponylang/ponyc/pull/6610))
- Fix `ParseFormURLEncoded` producing spurious pairs from empty `&`-separated sequences ([PR #6609](https://github.com/ponylang/ponyc/pull/6609))
- Fix http_client omitting port from Host header regardless of scheme ([PR #6618](https://github.com/ponylang/ponyc/pull/6618))
- Fix FrameDecoder repeating the same MalformedData error on every received() call ([PR #6620](https://github.com/ponylang/ponyc/pull/6620))
- Fix binary_codec silently dropping fields at non-byte-aligned positions ([PR #6625](https://github.com/ponylang/ponyc/pull/6625))
- Fix http_client crashing or misrouting on cross-origin redirects ([PR #6628](https://github.com/ponylang/ponyc/pull/6628))
- Fix Path.is_abs treating bare drive letters as absolute on Windows ([PR #6629](https://github.com/ponylang/ponyc/pull/6629))
- Fix HashMap performance degradation under insert/remove churn ([PR #6615](https://github.com/ponylang/ponyc/pull/6615))
- Fix http_client accepting malformed status codes with extra characters ([PR #6626](https://github.com/ponylang/ponyc/pull/6626))
- Fix Path.clean treating drive-relative paths as rooted on Windows ([PR #6631](https://github.com/ponylang/ponyc/pull/6631))
- Fix ProcessMonitor writev and printv writing to the child after done_writing ([PR #6633](https://github.com/ponylang/ponyc/pull/6633))
- Fix http_client accepting underscores and empty chunk sizes in chunked responses ([PR #6635](https://github.com/ponylang/ponyc/pull/6635))
- Fix Path.abs and Path.rel not resolving drive-relative paths on Windows ([PR #6636](https://github.com/ponylang/ponyc/pull/6636))
- Fix binary_codec Conditional encoding None as empty when flag is true ([PR #6638](https://github.com/ponylang/ponyc/pull/6638))
- Fix undefined memory read for overlong paths on Windows ([PR #6639](https://github.com/ponylang/ponyc/pull/6639))
- Fix http_client rejecting at-limit status lines and chunk sizes on split reads ([PR #6640](https://github.com/ponylang/ponyc/pull/6640))
- Fix http_client IPv6 host handling in redirects and Host header ([PR #6642](https://github.com/ponylang/ponyc/pull/6642))
- Fix VariableSize body codec seeing the full buffer instead of the declared size ([PR #6641](https://github.com/ponylang/ponyc/pull/6641))
- Fix SkipBits encoding the wrong number of padding bits for counts above 255 ([PR #6643](https://github.com/ponylang/ponyc/pull/6643))
- Fix the argument buffer leak when ponyc exits during option parsing ([PR #6680](https://github.com/ponylang/ponyc/pull/6680))
- Preserve inherited `iftype` specializations when composing traits ([PR #6681](https://github.com/ponylang/ponyc/pull/6681))
- Reduce PonyTest memory use for passing assertions ([PR #6689](https://github.com/ponylang/ponyc/pull/6689))
- Speed up sending objects between actors ([PR #6697](https://github.com/ponylang/ponyc/pull/6697))
- Fix garbage collection when a tag aliases a val or iso reference ([PR #6696](https://github.com/ponylang/ponyc/pull/6696))
- Fix GC freeing the other fields of a struct whose first field is embedded ([PR #7085](https://github.com/ponylang/ponyc/pull/7085))
- Fix tracing that never finishes when a reference cycle runs through embedded objects ([PR #7085](https://github.com/ponylang/ponyc/pull/7085))
- Fix an actor being collected while another actor holds its embedded field ([PR #7085](https://github.com/ponylang/ponyc/pull/7085))
- Fix GC freeing a struct's fields when a Pointer points at its start ([PR #7085](https://github.com/ponylang/ponyc/pull/7085))
- Fix garbage collection of an embedded struct with no size ([PR #7085](https://github.com/ponylang/ponyc/pull/7085))
- Speed up GC for string and array literals ([PR #7085](https://github.com/ponylang/ponyc/pull/7085))
- Preserve signaling NaNs in Pony float returns on 32-bit x86 ([PR #6701](https://github.com/ponylang/ponyc/pull/6701))
- Fix narrow integer C FFI calls on RISC-V ([PR #6702](https://github.com/ponylang/ponyc/pull/6702))
- Preserve `iftype` narrowing in inherited methods ([PR #6705](https://github.com/ponylang/ponyc/pull/6705))
- Fix `iftype` specialization selected for non-matching types when parameter names differ ([PR #6706](https://github.com/ponylang/ponyc/pull/6706))
- Fix inherited method using receiver's type argument for same-named method type parameter ([PR #6707](https://github.com/ponylang/ponyc/pull/6707))
- Fix JSONPath stack overflow on deeply nested `@`-relative filter chains ([PR #6708](https://github.com/ponylang/ponyc/pull/6708))
- Fix non-empty array literals in embedded fields ([PR #6719](https://github.com/ponylang/ponyc/pull/6719))
- Fix result typing for `break` from a nested loop's `else` ([PR #6719](https://github.com/ponylang/ponyc/pull/6719))
- Fix type parameter bugs in generic methods ([PR #6721](https://github.com/ponylang/ponyc/pull/6721))
- Reduce memory use, build time, and binary size of optimized builds ([PR #6747](https://github.com/ponylang/ponyc/pull/6747))
- Use less memory while linking ([PR #6748](https://github.com/ponylang/ponyc/pull/6748))
- Fix ponyc requiring the macOS version it was built on ([PR #6769](https://github.com/ponylang/ponyc/pull/6769))
- Fix names in inherited default methods resolving in the inheriting type's scope ([PR #6751](https://github.com/ponylang/ponyc/pull/6751))
- Fix several compiler crashes and false errors ([PR #6751](https://github.com/ponylang/ponyc/pull/6751))
- Fix object literals and lambdas in trait default methods ([PR #6751](https://github.com/ponylang/ponyc/pull/6751))
- Fix generic code instantiated with unions ([PR #6751](https://github.com/ponylang/ponyc/pull/6751))
- Fix debug info for inherited methods ([PR #6751](https://github.com/ponylang/ponyc/pull/6751))
- Fix errors in a trait's code being reported again for each inheriting type ([PR #6751](https://github.com/ponylang/ponyc/pull/6751))
- Fix compiler crash on a default argument that uses itself ([PR #6751](https://github.com/ponylang/ponyc/pull/6751))
- Fix compiler crash on a call through a type parameter whose constraint has a wider result type ([PR #6751](https://github.com/ponylang/ponyc/pull/6751))
- Fix `_final` rejected for calling a generic method whose sending branch can't run ([PR #6751](https://github.com/ponylang/ponyc/pull/6751))
- Fix cycle detector crash when actors form overlapping reference cycles ([PR #6796](https://github.com/ponylang/ponyc/pull/6796))
- Fix a debug ponyc crash when printing a string in the AST ([PR #6809](https://github.com/ponylang/ponyc/pull/6809))
- Fix compiler crash on an operator in `runtime_override_defaults` ([PR #6808](https://github.com/ponylang/ponyc/pull/6808))
- Fix compiler crash when `runtime_override_defaults` calls a primitive function that uses private code ([PR #6821](https://github.com/ponylang/ponyc/pull/6821))
- Fix `runtime_override_defaults` accepting calls to non-primitives through method chains ([PR #6829](https://github.com/ponylang/ponyc/pull/6829))
- Fix `can't reuse name` for a trait method's parameter or local named like a provider's method ([PR #6831](https://github.com/ponylang/ponyc/pull/6831))
- Move a boxed number to the stack when a match tests it ([PR #6832](https://github.com/ponylang/ponyc/pull/6832))
- Fix compiler crash on a method chain on a literal number ([PR #6833](https://github.com/ponylang/ponyc/pull/6833))
- Fix `FilePath.mkdtemp` hanging when it can't create the directory ([PR #6843](https://github.com/ponylang/ponyc/pull/6843))
- Fix a compiler optimization bug that could make a loop read the wrong object ([PR #6835](https://github.com/ponylang/ponyc/pull/6835))
- Fix debug info for a default argument declared in another file ([PR #6845](https://github.com/ponylang/ponyc/pull/6845))
- Fix a default argument overwriting a caller's local of the same name ([PR #6858](https://github.com/ponylang/ponyc/pull/6858))
- Fix ponyc writing through a link at some of its output file names ([PR #6876](https://github.com/ponylang/ponyc/pull/6876))
- Fix compiler crash when a function returns a parameter whose type can't be consumed ([PR #6879](https://github.com/ponylang/ponyc/pull/6879))
- Fix a generic method's own type parameter used as its class's type argument ([PR #6886](https://github.com/ponylang/ponyc/pull/6886))
- Fix ponyc not reporting a failed write of a C export header ([PR #6887](https://github.com/ponylang/ponyc/pull/6887))
- Fix ponyc deleting files outside the output directory on macOS ([PR #6854](https://github.com/ponylang/ponyc/pull/6854))
- Fix type argument inference errors that described the wrong cause ([PR #6891](https://github.com/ponylang/ponyc/pull/6891))
- Check `\noalloc\` methods in default release builds ([PR #6861](https://github.com/ponylang/ponyc/pull/6861))
- Fix child processes inheriting the program's open files and sockets ([PR #6870](https://github.com/ponylang/ponyc/pull/6870))
- Fix misleading errors and a crash when type arguments can't be inferred ([PR #6905](https://github.com/ponylang/ponyc/pull/6905))
- Fix a compiler crash when an object literal provides a trait that has an error ([PR #6916](https://github.com/ponylang/ponyc/pull/6916))
- Fix `or` `iftype` guards on a method's own type parameter ([PR #6934](https://github.com/ponylang/ponyc/pull/6934))
- Fix partial application of type alias constructors through package aliases ([PR #6938](https://github.com/ponylang/ponyc/pull/6938))
- Fix consumed-field check missing methods on union receivers ([PR #6940](https://github.com/ponylang/ponyc/pull/6940))
- Reject unconsumable union and intersection types ([PR #6947](https://github.com/ponylang/ponyc/pull/6947))
- Fix duplicate scope errors in lambdas and object literals ([PR #6952](https://github.com/ponylang/ponyc/pull/6952))
- Fix array literal element type inference with unconsumable candidates ([PR #6954](https://github.com/ponylang/ponyc/pull/6954))
- Fix crash when capturing parameters or fields in default arguments or bare methods ([PR #6957](https://github.com/ponylang/ponyc/pull/6957))
- Fix tuple assignment duplicating iso references and double-evaluating receivers ([PR #6943](https://github.com/ponylang/ponyc/pull/6943))
- Reject don't-care local declarations in value position ([PR #6961](https://github.com/ponylang/ponyc/pull/6961))
- Fix compiler crash on consumed-field check with parameter or expression receiver ([PR #6964](https://github.com/ponylang/ponyc/pull/6964))
- Fix a trait's abstract method default argument being checked again in every subtrait ([PR #6981](https://github.com/ponylang/ponyc/pull/6981))
- Fix compiler crash on uninitialized var in while conditions, tuple destructuring, and tuple matches ([PR #6978](https://github.com/ponylang/ponyc/pull/6978))
- Fix unreachable specialization check for `iftype` guards ([PR #6985](https://github.com/ponylang/ponyc/pull/6985))
- Fix ephemeral intersection compatibility and viewpoint-adapted generic checks ([PR #7009](https://github.com/ponylang/ponyc/pull/7009))
- Fix compiler abort when accessing nested fields on a type, package, or `__loc` ([PR #7010](https://github.com/ponylang/ponyc/pull/7010))
- Fix branch-order-dependent union types for control flow with untyped `_` ([PR #6994](https://github.com/ponylang/ponyc/pull/6994))
- Fix consumed-field parent check allowing iso duplication and falsely rejecting unrelated fields ([PR #6993](https://github.com/ponylang/ponyc/pull/6993))
- Fix unsound consume capability conversions on aliased references ([PR #7011](https://github.com/ponylang/ponyc/pull/7011))
- Fix subtyping of intersections with `\nosupertype\`, struct, or bare lambda members ([PR #7022](https://github.com/ponylang/ponyc/pull/7022))
- Apply capability overrides on type aliases to type parameters ([PR #7048](https://github.com/ponylang/ponyc/pull/7048))
- Fix `break` computing its value after the `then` clauses run ([PR #7076](https://github.com/ponylang/ponyc/pull/7076))
- Fix a compiler crash, a hang, and a rejected valid program with type aliases ([PR #7080](https://github.com/ponylang/ponyc/pull/7080))
- Fix match patterns that are sequences of more than one expression ([PR #7081](https://github.com/ponylang/ponyc/pull/7081))
- Only accept a tuple as `Any` when each of its elements is ([PR #7084](https://github.com/ponylang/ponyc/pull/7084))
- Fix compiler crash on `as` with a tuple of only `_` ([PR #7086](https://github.com/ponylang/ponyc/pull/7086))
- Fix false "this pattern can never match" for type arguments that hold type parameters ([PR #7097](https://github.com/ponylang/ponyc/pull/7097))
- Fix file descriptor leak in Directory.entries ([PR #7107](https://github.com/ponylang/ponyc/pull/7107))
- Fix sending a union of tuples to a behaviour that takes a tuple ([PR #7140](https://github.com/ponylang/ponyc/pull/7140))
- Fix `\noalloc\` checks and chained calls for generic methods ([PR #7149](https://github.com/ponylang/ponyc/pull/7149))
- Fix `--ponygcfactor` accepting NaN, infinity, and malformed numbers ([PR #7154](https://github.com/ponylang/ponyc/pull/7154))
- Record the SDK version in macOS programs ([PR #7158](https://github.com/ponylang/ponyc/pull/7158))
- Fix compiler crash on a receiver error through a `tag` viewpoint ([PR #7161](https://github.com/ponylang/ponyc/pull/7161))
- Stop the LLVM target triple warning with a darwin `--triple` ([PR #7163](https://github.com/ponylang/ponyc/pull/7163))
- Fix `and` and `or` not short-circuiting on an alias of `Bool` ([PR #7164](https://github.com/ponylang/ponyc/pull/7164))
- Fix `Platform.riscv()` and `ifdef riscv` ([PR #7170](https://github.com/ponylang/ponyc/pull/7170))
- Fix integer runtime options accepting malformed values ([PR #7174](https://github.com/ponylang/ponyc/pull/7174))
- Reject an out-of-range ponygcinitial set through RuntimeOptions ([PR #7179](https://github.com/ponylang/ponyc/pull/7179))
- Fix --ponynoscale having no effect and accepting ponyminthreads in RuntimeOptions ([PR #7181](https://github.com/ponylang/ponyc/pull/7181))
- Fix the pool_memalign allocator continuing after an allocation fails ([PR #7187](https://github.com/ponylang/ponyc/pull/7187))
- Fix lost errors inside bad named arguments during type argument inference ([PR #7189](https://github.com/ponylang/ponyc/pull/7189))
- Fix missing stack guard pages on pinned runtime threads ([PR #7188](https://github.com/ponylang/ponyc/pull/7188))
- Fix constructor and Platform calls skipping their receiver expression ([PR #7191](https://github.com/ponylang/ponyc/pull/7191))
- Report private type and constructor errors when constructor type argument inference fails ([PR #7193](https://github.com/ponylang/ponyc/pull/7193))
- Fix a lambda capture of a field being rejected when a later capture value consumes `this` ([PR #7196](https://github.com/ponylang/ponyc/pull/7196))
- Report constructor chaining and missing member errors on generic types ([PR #7199](https://github.com/ponylang/ponyc/pull/7199))
- Fix building ponyc with gcc 10 ([PR #7201](https://github.com/ponylang/ponyc/pull/7201))
- Fix a memory leak when a process fails to start on Windows ([PR #7204](https://github.com/ponylang/ponyc/pull/7204))
- Fix a false second error after a default argument that doesn't type-check ([PR #7205](https://github.com/ponylang/ponyc/pull/7205))
- Fix a crash on a lambda capture with no type and a literal value ([PR #7206](https://github.com/ponylang/ponyc/pull/7206))
- Keep untyped lambda parameter inference when a generic call fails ([PR #7210](https://github.com/ponylang/ponyc/pull/7210))
- Fix rejection of a default method declared after two or more `iftype` specializations ([PR #7214](https://github.com/ponylang/ponyc/pull/7214))
- Fix some rejected calls, crashes and lost messages with intersection types ([PR #8261](https://github.com/ponylang/ponyc/pull/8261))
- Fix compiler crash when a `fun tag` implements an interface's `fun iso` or `fun trn` ([PR #8261](https://github.com/ponylang/ponyc/pull/8261))
- Fix wrong values and crashes when two interfaces pass different unions of tuples to one method ([PR #8261](https://github.com/ponylang/ponyc/pull/8261))
- Fix a crash when a method has the same name as a field declared before it ([PR #7221](https://github.com/ponylang/ponyc/pull/7221))
- Fix a crash when assigning a type-parameter field read through a receiver that isn't `ref` ([PR #7217](https://github.com/ponylang/ponyc/pull/7217))
- Fix bare types being accepted as union or intersection types ([PR #7218](https://github.com/ponylang/ponyc/pull/7218))
- Fix `break` and `continue` in a loop's condition ([PR #7233](https://github.com/ponylang/ponyc/pull/7233))
- Fix `then` clauses and `dispose()` running the wrong number of times on an error ([PR #7240](https://github.com/ponylang/ponyc/pull/7240))
- Fix lambda captures of `this` and fields in `box` methods ([PR #7153](https://github.com/ponylang/ponyc/pull/7153))
- Fix a crash on a type alias to an arrow type in a constraint ([PR #7150](https://github.com/ponylang/ponyc/pull/7150))
- Fix `consume` and `recover` through a viewpoint ([PR #7157](https://github.com/ponylang/ponyc/pull/7157))
- Fix compiler crashes on method chaining with `iso` and `trn` receivers ([PR #7162](https://github.com/ponylang/ponyc/pull/7162))
- Fix `iftype` expressions that narrow a type parameter's capabilities ([PR #7168](https://github.com/ponylang/ponyc/pull/7168))
- Fix reading a field through a `tag` typed as a viewpoint ([PR #7151](https://github.com/ponylang/ponyc/pull/7151))
- Fix a single `iftype` specialization ignoring its guard ([PR #7249](https://github.com/ponylang/ponyc/pull/7249))
- Fix false syntax errors in lambdas and partial application ([PR #7159](https://github.com/ponylang/ponyc/pull/7159))
- Fix partial application of methods with `this->` parameter or result types ([PR #7167](https://github.com/ponylang/ponyc/pull/7167))
- Fix a variable left unassigned by a `break` with a value ([PR #7259](https://github.com/ponylang/ponyc/pull/7259))
- Reject a `for` loop over an iterator with a partial `has_next` ([PR #7266](https://github.com/ponylang/ponyc/pull/7266))
- Reject a name that differs from `this` only by case ([PR #7267](https://github.com/ponylang/ponyc/pull/7267))
- Reject `?` on a call to a behaviour or actor constructor ([PR #7272](https://github.com/ponylang/ponyc/pull/7272))
- Fix building ponyc with GCC on Alpine Linux ([PR #7273](https://github.com/ponylang/ponyc/pull/7273))
- Link `pony-dep` on Windows against a supported LibreSSL ([PR #7274](https://github.com/ponylang/ponyc/pull/7274))
- Fix a compiler crash on `addressof` through `this` in a `box` method ([PR #7284](https://github.com/ponylang/ponyc/pull/7284))
- Fix mixed-case FFI calls breaking later case-differing FFI calls ([PR #7289](https://github.com/ponylang/ponyc/pull/7289))
- Fix compiler crashes and dropped methods on inherited trait method clashes ([PR #7292](https://github.com/ponylang/ponyc/pull/7292))
- Check the receiver's capability when taking a method's address ([PR #7287](https://github.com/ponylang/ponyc/pull/7287))
- Fix actors left unrun in programs that use pinned actors ([PR #7303](https://github.com/ponylang/ponyc/pull/7303))
- Fix variable state in a try's else and then clauses ([PR #7304](https://github.com/ponylang/ponyc/pull/7304))
- Spread work across scheduler threads faster ([PR #7306](https://github.com/ponylang/ponyc/pull/7306))
- Fix a `break` or `continue` in a `then` clause that a jump runs ([PR #7345](https://github.com/ponylang/ponyc/pull/7345))
- Reject `?` on a partial application ([PR #7357](https://github.com/ponylang/ponyc/pull/7357))
- Fix capturing a local alias of `this` in a `box` method ([PR #7359](https://github.com/ponylang/ponyc/pull/7359))
- Fix iftype conditions in an object literal or lambda in a trait's default method ([PR #7377](https://github.com/ponylang/ponyc/pull/7377))
- Fix a compiler crash when a lambda or array literal's expected type is an unconstrained type parameter ([PR #7378](https://github.com/ponylang/ponyc/pull/7378))
- Fix capturing a non-sendable variable from outside a `recover` block ([PR #7398](https://github.com/ponylang/ponyc/pull/7398))
- Sanitizers now check the Pony runtime in compiled programs ([PR #7355](https://github.com/ponylang/ponyc/pull/7355))
- Fix an `iftype` in an inherited default argument always taking its `then` branch ([PR #7420](https://github.com/ponylang/ponyc/pull/7420))
- Fix a hang at exit when a pinned actor receives an I/O event during shutdown ([PR #7435](https://github.com/ponylang/ponyc/pull/7435))
- Fix macOS programs killed when they start a process while they make their first request for random bytes ([PR #7443](https://github.com/ponylang/ponyc/pull/7443))
- Name the type parameter in a capability error ([PR #7446](https://github.com/ponylang/ponyc/pull/7446))
- Fix a crash compiling a local used in a nested `iftype` in a trait's default method ([PR #7447](https://github.com/ponylang/ponyc/pull/7447))
- Fix garbage collection that never finished on a reference cycle through memory Pony didn't allocate ([PR #7448](https://github.com/ponylang/ponyc/pull/7448))
- Fix `F64.i128()` and `F64.u128()` for NaN on 32-bit and Windows targets ([PR #7450](https://github.com/ponylang/ponyc/pull/7450))
- Fix a guard's narrowing not reaching an `iftype`, object literal, or lambda in a default argument ([PR #7459](https://github.com/ponylang/ponyc/pull/7459))
- Fix crashes on a type parameter default that names its own type ([PR #7444](https://github.com/ponylang/ponyc/pull/7444))
- Fix the recursive type alias check ([PR #7451](https://github.com/ponylang/ponyc/pull/7451))
- Fix exponential compile time for a type parameter constrained by a nested generic type alias ([PR #7458](https://github.com/ponylang/ponyc/pull/7458))
- Fix a crash when a `try ... then` without `else` is used as a value ([PR #7461](https://github.com/ponylang/ponyc/pull/7461))
- Fix misleading errors for an `iftype` subject that isn't a type parameter ([PR #7469](https://github.com/ponylang/ponyc/pull/7469))
- Fix runtime functions not inlining into Pony programs on OpenBSD ([PR #7478](https://github.com/ponylang/ponyc/pull/7478))
- Apply `!` and `^` on a tuple type alias to each element ([PR #7472](https://github.com/ponylang/ponyc/pull/7472))
- Fix type aliases on either side of a viewpoint arrow ([PR #7483](https://github.com/ponylang/ponyc/pull/7483))
- Fix `embed` fields whose type is a type alias ([PR #7482](https://github.com/ponylang/ponyc/pull/7482))
- Fix a crash when an earlier `iftype` specialization in a subtype runs in place of the supertype's specialization ([PR #7491](https://github.com/ponylang/ponyc/pull/7491))
- Fix a crash when a call is typed from an `iftype` specialization that doesn't run ([PR #7503](https://github.com/ponylang/ponyc/pull/7503))
- Stop child processes from inheriting descriptors Pony opens ([PR #7462](https://github.com/ponylang/ponyc/pull/7462))
- Fix a crash when a union receiver's members select different `iftype` specializations ([PR #7510](https://github.com/ponylang/ponyc/pull/7510))
- Fix destructuring a union of tuples that goes through a type alias ([PR #7509](https://github.com/ponylang/ponyc/pull/7509))
- Fix viewpoints such as `box->A` letting a `val` or `iso` hold mutable data ([PR #7514](https://github.com/ponylang/ponyc/pull/7514))
- Fix checking an intersection against an interface ([PR #7517](https://github.com/ponylang/ponyc/pull/7517))
- Fix parallel work staying on one scheduler thread ([PR #7485](https://github.com/ponylang/ponyc/pull/7485))
- Stop StartProcess children from inheriting the runtime's signal handling ([PR #7463](https://github.com/ponylang/ponyc/pull/7463))
- Fix a recursive interface accepting a class whose method returns the wrong capability ([PR #7528](https://github.com/ponylang/ponyc/pull/7528))
- Fix a use-after-free when a Pony program exits ([PR #7512](https://github.com/ponylang/ponyc/pull/7512))
- Fix subtype checks that rejected recursive intersections ([PR #7552](https://github.com/ponylang/ponyc/pull/7552))
- Fix crashes when finalisers create objects whose finalisers allocate ([PR #7551](https://github.com/ponylang/ponyc/pull/7551))
- Stop Pony programs from waiting up to a second to exit ([PR #7508](https://github.com/ponylang/ponyc/pull/7508))
- Fix checks that ignored `iftype` method specializations ([PR #7546](https://github.com/ponylang/ponyc/pull/7546))
- Fix `-` being rejected as the value of a long option ([PR #7557](https://github.com/ponylang/ponyc/pull/7557))
- Fix recursive types whose type arguments rotate through an invariant type argument ([PR #7559](https://github.com/ponylang/ponyc/pull/7559))
- Fix thread pinning on Windows ([PR #7560](https://github.com/ponylang/ponyc/pull/7560))
- Fix an empty option value being left in the program's arguments ([PR #7563](https://github.com/ponylang/ponyc/pull/7563))
- Fix programs restricted to later hyperthreads getting too few schedulers ([PR #7562](https://github.com/ponylang/ponyc/pull/7562))
- Fix calling a primitive's `_init` through a trait ([PR #7566](https://github.com/ponylang/ponyc/pull/7566))
- Fix subscribing to SIGCHLD breaking `StartProcess` on macOS and the BSDs ([PR #7569](https://github.com/ponylang/ponyc/pull/7569))
- Fix `recover` letting code mutate a `val` ([PR #7581](https://github.com/ponylang/ponyc/pull/7581))
- Fix process start and dispose signaling an unrelated process on Linux ([PR #7584](https://github.com/ponylang/ponyc/pull/7584))
- Fix large allocations freed on another thread staying unusable ([PR #7587](https://github.com/ponylang/ponyc/pull/7587))
- Fix `recover` lifting an outer reference through a tuple element or `.>` ([PR #7589](https://github.com/ponylang/ponyc/pull/7589))
- Fix a crash when clearing a String that has no allocated memory ([PR #7602](https://github.com/ponylang/ponyc/pull/7602))
- Fix `match` letting a later case alias an `iso` that an earlier case exposed ([PR #7614](https://github.com/ponylang/ponyc/pull/7614))
- Fix garbage collection of tuples in unions ([PR #7613](https://github.com/ponylang/ponyc/pull/7613))
- Fix memory corruption when reading a Unix domain socket's address ([PR #7626](https://github.com/ponylang/ponyc/pull/7626))
- Reject `this->` viewpoints in behaviours and constructors ([PR #7623](https://github.com/ponylang/ponyc/pull/7623))
- Fix `RuntimeBackend.sendv` sending uninitialized memory for an out-of-range `from` and `count` ([PR #7627](https://github.com/ponylang/ponyc/pull/7627))
- Fix use of freed memory when you take a tuple out of an `Any tag` ([PR #7630](https://github.com/ponylang/ponyc/pull/7630))
- Fix crashes when socket calls are given `AsioEvent.none()` ([PR #7629](https://github.com/ponylang/ponyc/pull/7629))
- Allow calling a bare method directly from a `\noalloc\` method ([PR #7632](https://github.com/ponylang/ponyc/pull/7632))
- Fix a timer cancel that could read from an unrelated file on Linux ([PR #7635](https://github.com/ponylang/ponyc/pull/7635))
- Fix `is` for the same object seen through different types ([PR #7633](https://github.com/ponylang/ponyc/pull/7633))
- Reject calling a behaviour from a `\noalloc\` method ([PR #7636](https://github.com/ponylang/ponyc/pull/7636))
- Fix a process monitor reporting another process's exit status on Linux ([PR #7637](https://github.com/ponylang/ponyc/pull/7637))
- Reject private constructors on interfaces ([PR #7638](https://github.com/ponylang/ponyc/pull/7638))
- Reject constructing an `embed` field in a loop body or a `try` ([PR #7640](https://github.com/ponylang/ponyc/pull/7640))
- Don't run `_final` on an object whose partial constructor failed ([PR #7643](https://github.com/ponylang/ponyc/pull/7643))
- Fix release builds rejecting `\noalloc\` behaviours reached through a trait ([PR #7645](https://github.com/ponylang/ponyc/pull/7645))
- Keep the viewpoint in a type alias with a capability set on the alias ([PR #7649](https://github.com/ponylang/ponyc/pull/7649))
- Fix calls and matches through an interface that a value reached through another type ([PR #7651](https://github.com/ponylang/ponyc/pull/7651))
- Reject an interface that inherits a `\noalloc\` method ([PR #7634](https://github.com/ponylang/ponyc/pull/7634))
- Fix ponyc looking for glibc in the wrong directory on Debian i386 ([PR #7660](https://github.com/ponylang/ponyc/pull/7660))
- Check type arguments against each capability of a viewpoint constraint ([PR #7674](https://github.com/ponylang/ponyc/pull/7674))
- Fix `is` returning true for values of two different integer types ([PR #7677](https://github.com/ponylang/ponyc/pull/7677))
- Reject structs and bare types as members of union and intersection types ([PR #7680](https://github.com/ponylang/ponyc/pull/7680))
- Fix garbage collection of a NullablePointer element of a tuple in a union ([PR #7684](https://github.com/ponylang/ponyc/pull/7684))
- Fix `is` and calls through a union for a value that reached an interface through another type ([PR #7685](https://github.com/ponylang/ponyc/pull/7685))
- Fix scheduler timing on Windows on ARM64 ([PR #7641](https://github.com/ponylang/ponyc/pull/7641))
- Fix rejection of constructors that return or raise an error on every path ([PR #7689](https://github.com/ponylang/ponyc/pull/7689))
- Fix control-flow expressions that choose between bare lambdas ([PR #7686](https://github.com/ponylang/ponyc/pull/7686))
- Fix CompileSession leaking its compilation state when it is never disposed ([PR #7704](https://github.com/ponylang/ponyc/pull/7704))
- Fix bare calls to an object literal's inherited methods and synthesized `eq` and `ne` ([PR #7717](https://github.com/ponylang/ponyc/pull/7717))
- Pick a Pony runtime built for the target's C library and ABI ([PR #7603](https://github.com/ponylang/ponyc/pull/7603))
- Reject type parameters that shadow an unused enclosing type parameter ([PR #7721](https://github.com/ponylang/ponyc/pull/7721))
- Reject two package aliases for the same package that match or differ only by case ([PR #7723](https://github.com/ponylang/ponyc/pull/7723))
- Fix wrong results from `%%` and `%%~` on signed integers ([PR #7716](https://github.com/ponylang/ponyc/pull/7716))
- Fix false "identity comparison with a new object" error on `Pointer` and `NullablePointer` constructors ([PR #7724](https://github.com/ponylang/ponyc/pull/7724))
- Fix `--triple` builds failing for short target triples such as `x86_64-linux-musl` ([PR #7729](https://github.com/ponylang/ponyc/pull/7729))
- Fix names in a program clashing with parameters of methods the compiler adds ([PR #7734](https://github.com/ponylang/ponyc/pull/7734))
- Fix `--immerr` dropping `Info:` lines, and a `^` line read from past the source line shown ([PR #7733](https://github.com/ponylang/ponyc/pull/7733))
- Fix a partial method being rejected when it calls another method of its own method group ([PR #7743](https://github.com/ponylang/ponyc/pull/7743))
- Fix a field read through a parenthesised receiver being rejected inside `recover` ([PR #7745](https://github.com/ponylang/ponyc/pull/7745))
- Fix a variable assigned before a loop's only exit being reported as undefined after the loop ([PR #7762](https://github.com/ponylang/ponyc/pull/7762))
- Fix `--triple` builds failing on a musl host for the host's own target ([PR #7767](https://github.com/ponylang/ponyc/pull/7767))
- Check tuple assignment targets left to right ([PR #7773](https://github.com/ponylang/ponyc/pull/7773))
- Evaluate call arguments, defaults, and partial applications in defined order ([PR #7779](https://github.com/ponylang/ponyc/pull/7779))
- Fix variable state tracking for `repeat` loop breaks and `else` clauses ([PR #7783](https://github.com/ponylang/ponyc/pull/7783))
- Reject assigning an unconsumed `trn` to a `trn` receiver's field whose type is not safe to write ([PR #7792](https://github.com/ponylang/ponyc/pull/7792))
- Evaluate tuple patterns left to right in match expressions ([PR #7794](https://github.com/ponylang/ponyc/pull/7794))
- Fix definite assignment check when a branch assigns and consumes a local ([PR #7802](https://github.com/ponylang/ponyc/pull/7802))
- Fix automatic constructor recovery accepting non-constructor expressions ([PR #7777](https://github.com/ponylang/ponyc/pull/7777))
- Restrict capabilities of destructive reads of `ref` and `trn` fields through `iso` and `trn` receivers ([PR #7805](https://github.com/ponylang/ponyc/pull/7805))
- Check tuple and parenthesized field assignments against declared field types ([PR #7815](https://github.com/ponylang/ponyc/pull/7815))
- Fix `is` and `isnt` on bare lambda values ([PR #7819](https://github.com/ponylang/ponyc/pull/7819))
- Fix compiler crash when a generic iftype branch jumps away ([PR #7838](https://github.com/ponylang/ponyc/pull/7838))
- Fix definite assignment for `var` locals assigned on the right-hand side of `and` or `or` ([PR #7839](https://github.com/ponylang/ponyc/pull/7839))
- Fix `is` and `isnt` on tuples with a bare lambda element ([PR #7842](https://github.com/ponylang/ponyc/pull/7842))
- Fix compiler crashes and false rejections for tuple literals in unions ([PR #7828](https://github.com/ponylang/ponyc/pull/7828))
- Fix matching tuples against empty interfaces such as `Any` ([PR #7843](https://github.com/ponylang/ponyc/pull/7843))
- Fix break values in discarded loops being treated as needed ([PR #7854](https://github.com/ponylang/ponyc/pull/7854))
- Fix the garbage collector freeing live data with `iso!` and `trn!` type arguments ([PR #7864](https://github.com/ponylang/ponyc/pull/7864))
- Fix soundness bug in ephemeral tuple viewpoint adaptation ([PR #7863](https://github.com/ponylang/ponyc/pull/7863))
- Fix definite assignment for uninitialised var locals in match guards ([PR #7873](https://github.com/ponylang/ponyc/pull/7873))
- Fix constructor shorthand on a consumed field ([PR #7884](https://github.com/ponylang/ponyc/pull/7884))
- Fix type argument inference when a default type argument violates its constraint ([PR #7885](https://github.com/ponylang/ponyc/pull/7885))
- Fix match capture soundness checks for viewpoint-adapted types ([PR #7889](https://github.com/ponylang/ponyc/pull/7889))
- Fix soundness bug when aliasing occurs between chained viewpoint adaptations ([PR #7893](https://github.com/ponylang/ponyc/pull/7893))
- Fix type argument inference choosing the wrong type when a type parameter has a default ([PR #7911](https://github.com/ponylang/ponyc/pull/7911))
- Fix definite assignment for uninitialised var locals in scopes with no normal exit ([PR #7912](https://github.com/ponylang/ponyc/pull/7912))
- Fix pony-dep not starting on macOS without Homebrew's OpenSSL ([PR #7876](https://github.com/ponylang/ponyc/pull/7876))
- Fix type argument inference for a call with an untyped bare lambda argument ([PR #7922](https://github.com/ponylang/ponyc/pull/7922))
- Fix aliasing and capability checks on type parameter constraints ([PR #7930](https://github.com/ponylang/ponyc/pull/7930))
- Fix type argument inference for a call with an untyped lambda as a `break` value ([PR #7937](https://github.com/ponylang/ponyc/pull/7937))
- Reject `return`, `break`, and `continue` that leave a field consumed ([PR #7945](https://github.com/ponylang/ponyc/pull/7945))
- Fix unsound match captures that need an ephemeral operand ([PR #7933](https://github.com/ponylang/ponyc/pull/7933))
- Reject generic match patterns that can be `iso^` or `trn^` ([PR #7955](https://github.com/ponylang/ponyc/pull/7955))
- Fix matching a type parameter's alias as the type parameter ([PR #7951](https://github.com/ponylang/ponyc/pull/7951))
- Fix missing debug information in Windows programs ([PR #7897](https://github.com/ponylang/ponyc/pull/7897))
- Fix type parameters constrained by `X!` being usable as `X` ([PR #7961](https://github.com/ponylang/ponyc/pull/7961))
- Reject generic local and field types that can be `iso^` or `trn^` ([PR #7971](https://github.com/ponylang/ponyc/pull/7971))
- Fix compiler crash on a match with refcap viewpoints in type arguments ([PR #7967](https://github.com/ponylang/ponyc/pull/7967))
- Fix the garbage collector freeing the fields of objects held as a trait or interface in a union ([PR #7975](https://github.com/ponylang/ponyc/pull/7975))
- Fix a compile error when a program declares `pony_asio_event_setnsec` correctly ([PR #7979](https://github.com/ponylang/ponyc/pull/7979))
- Fix crashes and freed fields with union members that are `box`, `ref`, `trn`, `iso!` or `trn!` ([PR #7995](https://github.com/ponylang/ponyc/pull/7995))
- Fix accepting type arguments that fit only one capability of a type parameter's capability set ([PR #7982](https://github.com/ponylang/ponyc/pull/7982))
- Allow consuming a field in a `with` initialiser of an assignment that reassigns it ([PR #8007](https://github.com/ponylang/ponyc/pull/8007))
- Reduce generated code size for sends to union-typed behaviour parameters ([PR #8019](https://github.com/ponylang/ponyc/pull/8019))
- Fix use of consumed variables after branches, loops, and `match` guards and patterns ([PR #8023](https://github.com/ponylang/ponyc/pull/8023))
- Fix cleanup and the `_final` check being skipped for a default argument of a partial application ([PR #8026](https://github.com/ponylang/ponyc/pull/8026))
- Fix use of freed memory in tuples held as `tag` ([PR #8027](https://github.com/ponylang/ponyc/pull/8027))
- Fix type parameters constrained by other type parameters ([PR #8018](https://github.com/ponylang/ponyc/pull/8018))
- Fix a `let` or `embed` field that a constructor could assign twice ([PR #8032](https://github.com/ponylang/ponyc/pull/8032))
- Fix nested `_` wildcards in tuple `as` casts ([PR #8039](https://github.com/ponylang/ponyc/pull/8039))
- Fix `pony-dep add` failing on bare config filenames ([PR #8044](https://github.com/ponylang/ponyc/pull/8044))
- Fix compiler crash when a local declaration without an initialiser is used as a value ([PR #8045](https://github.com/ponylang/ponyc/pull/8045))
- Reject ephemeral receivers and `fun iso`/`fun trn` methods in `addressof` ([PR #8050](https://github.com/ponylang/ponyc/pull/8050))
- Reject `^` in a type parameter constraint that comes through a type alias or is written on a lambda type ([PR #8051](https://github.com/ponylang/ponyc/pull/8051))
- Stop applying outer type constraint rules inside lambda types ([PR #8056](https://github.com/ponylang/ponyc/pull/8056))
- Fix GC tracing of an object held through an intersection in a union ([PR #8058](https://github.com/ponylang/ponyc/pull/8058))
- Fix `this->` viewpoints in lambda types ([PR #8063](https://github.com/ponylang/ponyc/pull/8063))
- Fix GC tracing of the struct a NullablePointer points to ([PR #8071](https://github.com/ponylang/ponyc/pull/8071))
- Fix a false "not assigned" error caused by code that can't run ([PR #8073](https://github.com/ponylang/ponyc/pull/8073))
- Fix GC tracing of tuples held through union types ([PR #8078](https://github.com/ponylang/ponyc/pull/8078))
- Fix `consume <cap>` keeping the viewpoint of a viewpoint-adapted type ([PR #8082](https://github.com/ponylang/ponyc/pull/8082))
- Fix compiler crash on a number literal operator whose right operand jumps away ([PR #8085](https://github.com/ponylang/ponyc/pull/8085))
- Fix File.dispose dropping queued writes and misreporting write errors ([PR #8089](https://github.com/ponylang/ponyc/pull/8089))
- Name the field in errors for assigning a `let` or `embed` field ([PR #8095](https://github.com/ponylang/ponyc/pull/8095))
- Fix File.read and File.read_string returning uninitialized memory on read error ([PR #8097](https://github.com/ponylang/ponyc/pull/8097))
- Fix false "all fields must be defined" errors for early returns from constructors ([PR #8112](https://github.com/ponylang/ponyc/pull/8112))
- Fix ProcessMonitor dropping stdout reads shorter than expect ([PR #8113](https://github.com/ponylang/ponyc/pull/8113))
- Fix File.read(0) and File.read_string(0) setting FileEOF ([PR #8118](https://github.com/ponylang/ponyc/pull/8118))
- Fix Directory.open not raising an error when opening fails ([PR #8119](https://github.com/ponylang/ponyc/pull/8119))
- Fix File.position and File.size returning USize.max_value() on seek error ([PR #8127](https://github.com/ponylang/ponyc/pull/8127))
- Fix `Directory.open_file` and `Directory.create_file` error and directory handling across platforms ([PR #8138](https://github.com/ponylang/ponyc/pull/8138))
- Fix `File.open` blocking forever when a named pipe replaces the file ([PR #8157](https://github.com/ponylang/ponyc/pull/8157))
- Fix `Directory.set_time_at` and `Directory.touchat` checking the wrong capability ([PR #8160](https://github.com/ponylang/ponyc/pull/8160))
- Fix `File.create` emptying an existing file ([PR #8163](https://github.com/ponylang/ponyc/pull/8163))
- Fix `File.create` reporting an error for a file it opened ([PR #8166](https://github.com/ponylang/ponyc/pull/8166))
- Fix `Path.rel` hanging on Windows ([PR #8168](https://github.com/ponylang/ponyc/pull/8168))
- Fix writing a buffer of 2 GiB or more to a `File` on Windows ([PR #8169](https://github.com/ponylang/ponyc/pull/8169))
- Fix `ProcessMonitor` pipe reads and writes of 4 GiB or more on Windows ([PR #8171](https://github.com/ponylang/ponyc/pull/8171))
- Fix `FilePath.from` accepting a path on another volume ([PR #8184](https://github.com/ponylang/ponyc/pull/8184))
- Fix auto-recovery accepting `box` method calls on `iso` fields in `box` methods ([PR #8187](https://github.com/ponylang/ponyc/pull/8187))
- Fix `.>` letting you change a `val` after a `fun trn` call on an `iso` ([PR #8195](https://github.com/ponylang/ponyc/pull/8195))
- Fix `Directory.rename` failing on FreeBSD ([PR #8177](https://github.com/ponylang/ponyc/pull/8177))
- Fix compiler crash on `addressof` a generic method inside generic code ([PR #8201](https://github.com/ponylang/ponyc/pull/8201))
- Fix string literal folding changing calls to `add` and `add_partial` ([PR #8202](https://github.com/ponylang/ponyc/pull/8202))
- Fix `.>` using one member's method for a whole intersection or union ([PR #8208](https://github.com/ponylang/ponyc/pull/8208))
- Fix crashes and wrong arguments for some pairs of methods ([PR #8211](https://github.com/ponylang/ponyc/pull/8211))
- Fix some crashes and wrong values when a type implements a trait's method with a different signature ([PR #8223](https://github.com/ponylang/ponyc/pull/8223))
- Fix segfaults and failed matches with traits and interfaces for some type and method names ([PR #8228](https://github.com/ponylang/ponyc/pull/8228))
- Fix named arguments going to the wrong parameters on intersection types ([PR #8233](https://github.com/ponylang/ponyc/pull/8233))
- Fix wrong code when a type alias is declared after code that depends on it ([PR #8237](https://github.com/ponylang/ponyc/pull/8237))
- Fix `iftype` method specializations in object literals ([PR #8247](https://github.com/ponylang/ponyc/pull/8247))
- Fix ponyc crashing or hanging on some intersection and union types ([PR #8252](https://github.com/ponylang/ponyc/pull/8252))
- Fix `\c_api\` functions that don't match the generated header ([PR #8256](https://github.com/ponylang/ponyc/pull/8256))
- Fix `addressof` errors on methods whose signatures use type arguments ([PR #8254](https://github.com/ponylang/ponyc/pull/8254))
- Fix error when overriding an inherited behavior that has an `iftype` specialization ([PR #8257](https://github.com/ponylang/ponyc/pull/8257))
- Fix different types getting mixed up because of package names ([PR #8266](https://github.com/ponylang/ponyc/pull/8266))
- Fix some `\noalloc\` violations going unreported depending on the order of calls ([PR #8269](https://github.com/ponylang/ponyc/pull/8269))
- Fix unions in constraints and `iftype` conditions losing members ([PR #8271](https://github.com/ponylang/ponyc/pull/8271))
- Fix `iftype` method specializations when another type parameter's constraint mentions the guarded one ([PR #8274](https://github.com/ponylang/ponyc/pull/8274))
- Fix pony-doc dropping parentheses in nested viewpoint types ([PR #8283](https://github.com/ponylang/ponyc/pull/8283))
- Fix C code calling the wrong method of a `\c_api\` type ([PR #8279](https://github.com/ponylang/ponyc/pull/8279))
- Fix rejection of valid generic calls that need a concrete type argument ([PR #8281](https://github.com/ponylang/ponyc/pull/8281))
- Fix pony-lsp signature help missing on reordered named arguments ([PR #8294](https://github.com/ponylang/ponyc/pull/8294))
- Fix `is` and `isnt` on a tuple with a type alias ([PR #8290](https://github.com/ponylang/ponyc/pull/8290))
- Speed up parsing ([PR #8303](https://github.com/ponylang/ponyc/pull/8303))
- Fix `\likely\` and `\unlikely\` on match cases ([PR #8292](https://github.com/ponylang/ponyc/pull/8292))
- Fix wrong values passed to C for numbers in unions and interfaces ([PR #8291](https://github.com/ponylang/ponyc/pull/8291))
- Fix swapped type labels in `as` errors ([PR #8293](https://github.com/ponylang/ponyc/pull/8293))
- Fix crash or wrong result when calling a bare function through a trait ([PR #8299](https://github.com/ponylang/ponyc/pull/8299))
- Fix wrong and missing hints when a receiver can't call a method ([PR #8301](https://github.com/ponylang/ponyc/pull/8301))
- Fix wrong advice to use `fun ref` when a field can't be written ([PR #8304](https://github.com/ponylang/ponyc/pull/8304))
- Fix compiler crash on recover blocks with don't-care expressions ([PR #6969](https://github.com/ponylang/ponyc/pull/6969))
- Fix consumed-field check falsely rejecting same-named types from other packages ([PR #6972](https://github.com/ponylang/ponyc/pull/6972))
- Fix miscompilation when destructuring a union of tuples or matching a tuple ([PR #6971](https://github.com/ponylang/ponyc/pull/6971))
- Fix extra errors after a bad argument to a call that infers type arguments ([PR #6927](https://github.com/ponylang/ponyc/pull/6927))
- Fix a child process getting no stdin when your program had closed its own stdin ([PR #6925](https://github.com/ponylang/ponyc/pull/6925))
- Fix `iftype` mishandling package-qualified types named like a type parameter ([PR #6883](https://github.com/ponylang/ponyc/pull/6883))
- Show the method name of a lambda type in errors ([PR #8302](https://github.com/ponylang/ponyc/pull/8302))
- Fix pony-lsp finding nothing in projects opened through a symlink ([PR #8317](https://github.com/ponylang/ponyc/pull/8317))
- Fix wrong results of `is` and `isnt` for numbers and tuples ([PR #8318](https://github.com/ponylang/ponyc/pull/8318))
- Fix pony-lsp compiling the directory of files that aren't Pony source ([PR #8330](https://github.com/ponylang/ponyc/pull/8330))
- Fix wrong types in the C header for `\c_api\` types ([PR #8311](https://github.com/ponylang/ponyc/pull/8311))
- Fix spurious viewpoint errors from captures, partial applications, and default type arguments ([PR #8312](https://github.com/ponylang/ponyc/pull/8312))
- Fix compile errors when a directory is named `builtin` ([PR #8324](https://github.com/ponylang/ponyc/pull/8324))
- Fix wrong values passed to C for small integers ([PR #8329](https://github.com/ponylang/ponyc/pull/8329))
- Fix `--sysroot` builds linking against the build machine's libraries ([PR #8325](https://github.com/ponylang/ponyc/pull/8325))
- Fix generic calls on intersections failing because of code that never runs ([PR #8332](https://github.com/ponylang/ponyc/pull/8332))
- Fix pony-lsp losing files and errors when it compiles more than once ([PR #8339](https://github.com/ponylang/ponyc/pull/8339))
- Fix crashes and wrong values from tuples and numbers in methods called through a trait or interface ([PR #8340](https://github.com/ponylang/ponyc/pull/8340))
- Fix the `\noalloc\` check missing methods and rejecting valid ones ([PR #8343](https://github.com/ponylang/ponyc/pull/8343))
- Fix compiler crashes when using a tuple as an interface ([PR #8346](https://github.com/ponylang/ponyc/pull/8346))
- Fix pony-lsp not starting with a missing workspace folder or with projects that link to each other ([PR #8354](https://github.com/ponylang/ponyc/pull/8354))
- Fix compiler errors and crashes for `\by_value\` FFI calls ([PR #8335](https://github.com/ponylang/ponyc/pull/8335))
- Fix linking a runtime for the wrong word size on Linux ([PR #8345](https://github.com/ponylang/ponyc/pull/8345))
- Fix a listener accepting after it closes itself in `_on_accept` ([PR #8348](https://github.com/ponylang/ponyc/pull/8348))
- Fix compiler crash on a viewpoint through a type parameter with an invalid constraint ([PR #8336](https://github.com/ponylang/ponyc/pull/8336))
- Fix slow compilation of nested type aliases that repeat an alias in an intersection ([PR #8356](https://github.com/ponylang/ponyc/pull/8356))
- Fix field initialisers using the type parameters of constructors ([PR #8357](https://github.com/ponylang/ponyc/pull/8357))
- Fix partial applications clashing with the names in a file ([PR #8358](https://github.com/ponylang/ponyc/pull/8358))
- Fix FFI calls in object literals and lambdas ignoring the `ifdef` around them ([PR #8363](https://github.com/ponylang/ponyc/pull/8363))
- Fix pony-lsp and other tools running out of memory on some compile errors ([PR #8368](https://github.com/ponylang/ponyc/pull/8368))
- Fix `--thin-lto` rejecting `\noalloc\` methods that call another package ([PR #8365](https://github.com/ponylang/ponyc/pull/8365))
- Fix `pony-lint` skipping most rules in subdirectories ([PR #8342](https://github.com/ponylang/ponyc/pull/8342))
- Fix bare lambdas and `__loc` clashing with `use` aliases ([PR #8375](https://github.com/ponylang/ponyc/pull/8375))
- Fix a missing `else` counting when nothing can reach it ([PR #8374](https://github.com/ponylang/ponyc/pull/8374))
- Fix pony-lsp leaving out parts of types and signatures ([PR #8379](https://github.com/ponylang/ponyc/pull/8379))
- Fix pony-lsp scanning your home directory when Kate starts it ([PR #8364](https://github.com/ponylang/ponyc/pull/8364))
- Fix `--sysroot` builds linking the build machine's file when the sysroot lacks one ([PR #8371](https://github.com/ponylang/ponyc/pull/8371))
- Fix equivalent types being treated as different types, and different types as one ([PR #8370](https://github.com/ponylang/ponyc/pull/8370))
- Fix C passing wrong arguments to Pony methods on RISC-V ([PR #8382](https://github.com/ponylang/ponyc/pull/8382))
- Fix pony-lsp not finding some dependencies in corral.json ([PR #8391](https://github.com/ponylang/ponyc/pull/8391))
- Fix pony-lsp not compiling anything for some editors ([PR #8392](https://github.com/ponylang/ponyc/pull/8392))
- Fix RISC-V programs that never exit ([PR #8389](https://github.com/ponylang/ponyc/pull/8389))
- Fix pony-doc leaving out #any and #alias ([PR #8400](https://github.com/ponylang/ponyc/pull/8400))
- Fix signature help in pony-lsp for partial applications and default values ([PR #8394](https://github.com/ponylang/ponyc/pull/8394))
- Fix crashes when a function provides a behavior ([PR #8401](https://github.com/ponylang/ponyc/pull/8401))
- Fix pony-lsp treating default values as part of the methods that use them ([PR #8412](https://github.com/ponylang/ponyc/pull/8412))
- Fix valid method calls on intersection types being rejected ([PR #8384](https://github.com/ponylang/ponyc/pull/8384))
- Fix pony-lsp leaving guards and default values out of signatures ([PR #8417](https://github.com/ponylang/ponyc/pull/8417))
- Fix C code compiled by ponyc using the wrong calling convention on Apple silicon ([PR #8414](https://github.com/ponylang/ponyc/pull/8414))
- Fix release builds rejecting some `\noalloc\` calls through a trait ([PR #8406](https://github.com/ponylang/ponyc/pull/8406))
- Fix compiling object literals and lambdas for another platform ([PR #8421](https://github.com/ponylang/ponyc/pull/8421))
- Fix compiler crash on a field whose type is a union with a redundant member ([PR #8419](https://github.com/ponylang/ponyc/pull/8419))
- Fix pony-lsp ranges of methods that reach into other methods ([PR #8425](https://github.com/ponylang/ponyc/pull/8425))
- Fix lambda types missing their type parameters in errors ([PR #8426](https://github.com/ponylang/ponyc/pull/8426))
- Fix parentheses around a receiver changing what an expression means ([PR #8438](https://github.com/ponylang/ponyc/pull/8438))
- Fix release builds rejecting some valid `\noalloc\` methods ([PR #8435](https://github.com/ponylang/ponyc/pull/8435))
- Fix C shims compiled with the wrong defaults for the platform ([PR #8439](https://github.com/ponylang/ponyc/pull/8439))
- Fix `match` and `as` mixing up structs in tuples ([PR #8418](https://github.com/ponylang/ponyc/pull/8418))
- Fix pony-lsp call hierarchy showing the wrong caller ([PR #8447](https://github.com/ponylang/ponyc/pull/8447))
- Fix wrong matches and crashes when a method's types differ from its trait's ([PR #8444](https://github.com/ponylang/ponyc/pull/8444))
- Fix pony-lsp rename overwriting code and missing methods ([PR #8455](https://github.com/ponylang/ponyc/pull/8455))
- Fix `File.sync` and `File.datasync` reporting an error on success on Windows ([PR #8450](https://github.com/ponylang/ponyc/pull/8450))
- Fix `_final` being rejected when it can't send a message ([PR #8454](https://github.com/ponylang/ponyc/pull/8454))
- Fix an error in the type of an `iftype` condition being reported twice ([PR #8452](https://github.com/ponylang/ponyc/pull/8452))
- Fix `match` and `as` reading a tuple with the wrong layout ([PR #8437](https://github.com/ponylang/ponyc/pull/8437))
- Fix compiler crash on a method call on a union with `this->` in a parameter ([PR #8453](https://github.com/ponylang/ponyc/pull/8453))
- Fix C code calling the wrong function instead of a `\c_api\` method ([PR #8432](https://github.com/ponylang/ponyc/pull/8432))
- Fix calling a generic `apply` on a type parameter ([PR #8458](https://github.com/ponylang/ponyc/pull/8458))
- Fix `is` for tuples with different structs or pointers ([PR #8459](https://github.com/ponylang/ponyc/pull/8459))
- Fix pony-lsp ranges of methods that end with a lambda or an object literal ([PR #8457](https://github.com/ponylang/ponyc/pull/8457))
- Fix rejected `iftype` specializations on type parameters with a capability set or no constraint ([PR #8460](https://github.com/ponylang/ponyc/pull/8460))
- Fix false errors for code that runs before a field's `consume` ([PR #8462](https://github.com/ponylang/ponyc/pull/8462))
- Fix pony-lsp using the wrong columns after a character that isn't ASCII ([PR #8471](https://github.com/ponylang/ponyc/pull/8471))
- Fix pony-lsp hover marking the wrong text ([PR #8475](https://github.com/ponylang/ponyc/pull/8475))
- Fix pony-lsp ranges that end in the wrong place ([PR #8478](https://github.com/ponylang/ponyc/pull/8478))
- Fix compiler crash when a call infers its type argument and leaves out a `__loc` argument ([PR #8482](https://github.com/ponylang/ponyc/pull/8482))
- Fix `addressof` passing C a function with the wrong signature ([PR #8490](https://github.com/ponylang/ponyc/pull/8490))
- Fix pony-lsp and pony-lint ignoring some specialized methods ([PR #8498](https://github.com/ponylang/ponyc/pull/8498))
- Fix compiler crash on `this->` written in a bare lambda ([PR #8492](https://github.com/ponylang/ponyc/pull/8492))
- Fix call that passed arguments to the wrong parameters on a union of equivalent types ([PR #8483](https://github.com/ponylang/ponyc/pull/8483))
- Fix wrong numbers passed to C after `...` ([PR #8501](https://github.com/ponylang/ponyc/pull/8501))
- Fix valid object literals rejected when they use an outer variable or field ([PR #8513](https://github.com/ponylang/ponyc/pull/8513))
- Show the call in errors for the use of a consumed field ([PR #8512](https://github.com/ponylang/ponyc/pull/8512))
- Fix programs crashing at startup on OpenBSD on recent CPUs ([PR #8514](https://github.com/ponylang/ponyc/pull/8514))
- Fix captures that lost the alias of a type parameter ([PR #8527](https://github.com/ponylang/ponyc/pull/8527))
- Accept `this` in a `repeat` condition that can't run during construction ([PR #8536](https://github.com/ponylang/ponyc/pull/8536))
- Fix false compile errors on deeply nested types ([PR #8540](https://github.com/ponylang/ponyc/pull/8540))
- Fix compiler crash when calling a bare method on an intersection ([PR #8546](https://github.com/ponylang/ponyc/pull/8546))
- Fix rejected calls on unions in generic code ([PR #8554](https://github.com/ponylang/ponyc/pull/8554))
- Fix missing inlay hints in pony-lsp ([PR #8502](https://github.com/ponylang/ponyc/pull/8502))
- Fix pony-lsp ranges that end before the last of several joined strings ([PR #8517](https://github.com/ponylang/ponyc/pull/8517))
- Fix valid specializations rejected when a type parameter is constrained by a narrowed one ([PR #8553](https://github.com/ponylang/ponyc/pull/8553))
- Fix valid partial applications rejected when a method uses `this->` ([PR #8566](https://github.com/ponylang/ponyc/pull/8566))
- Rename overriding methods in pony-lsp ([PR #8572](https://github.com/ponylang/ponyc/pull/8572))
- Fix lambdas and object literals rejected when they use a field that every path has set ([PR #8577](https://github.com/ponylang/ponyc/pull/8577))
- Fix valid values and calls rejected for a type parameter with a union constraint ([PR #8575](https://github.com/ponylang/ponyc/pull/8575))
- Fix wrong memory access with a union that repeats a number type ([PR #8580](https://github.com/ponylang/ponyc/pull/8580))
- Fix `this->` letting a `val` object hand out mutable data ([PR #8581](https://github.com/ponylang/ponyc/pull/8581))
- Fix valid programs rejected because of a `repeat` condition that can't run ([PR #8591](https://github.com/ponylang/ponyc/pull/8591))
- Fix slow type checking of values whose type comes from nested type aliases ([PR #8600](https://github.com/ponylang/ponyc/pull/8600))
- Fix `pony-agent-server` crash when inspecting an expression without a value ([PR #8595](https://github.com/ponylang/ponyc/pull/8595))
- Fix valid uses of `this` rejected in constructors that set every field ([PR #8605](https://github.com/ponylang/ponyc/pull/8605))
- Fix compiler crash when an `iftype` condition rules out a type parameter's capability ([PR #8604](https://github.com/ponylang/ponyc/pull/8604))
- Fix `pony-agent-server` exporting the types of object literals and lambdas ([PR #8613](https://github.com/ponylang/ponyc/pull/8613))
- Fix pony-lsp ranges of constructors and of fields with an initializer ([PR #8610](https://github.com/ponylang/ponyc/pull/8610))
- Fix valid calls rejected after a field's `consume` ([PR #8617](https://github.com/ponylang/ponyc/pull/8617))
- Fix `pony-agent-server` leaving out private implementors in the trait's own package ([PR #8630](https://github.com/ponylang/ponyc/pull/8630))
- Fix pony-lsp leaving out the field when you expand the selection in an object literal ([PR #8625](https://github.com/ponylang/ponyc/pull/8625))
- Improve the errors for a local used in its own initialiser and for tuples of fields that can't be assigned ([PR #8627](https://github.com/ponylang/ponyc/pull/8627))
- Fix pony-lsp ranges that end before the capability of a lambda ([PR #8632](https://github.com/ponylang/ponyc/pull/8632))
- Fix numbers getting a type from an assignment that might not have a value ([PR #8636](https://github.com/ponylang/ponyc/pull/8636))
- Fix pony-lsp selection steps that end in the middle of an expression ([PR #8640](https://github.com/ponylang/ponyc/pull/8640))
- Fix wrong matches and freed memory with types that differ only in a `^` ([PR #8476](https://github.com/ponylang/ponyc/pull/8476))
- Fix value patterns in inherited methods that take more values than they should ([PR #8664](https://github.com/ponylang/ponyc/pull/8664))
- Fix slow compilation of calls on type parameters when type aliases repeat ([PR #8656](https://github.com/ponylang/ponyc/pull/8656))
- Fix `ponyc` missing some `iftype` guards that can never hold ([PR #8653](https://github.com/ponylang/ponyc/pull/8653))
- Allow a viewpoint in the type of a `\c_api\` type alias ([PR #8666](https://github.com/ponylang/ponyc/pull/8666))
- Fix C headers for `\c_api\` methods with parameter names that C can't use ([PR #8665](https://github.com/ponylang/ponyc/pull/8665))
- Fix `ponyc` exiting with 0 after an error when `--pass` stops it early ([PR #8645](https://github.com/ponylang/ponyc/pull/8645))
- Fix crashes and rejected programs from wrong subtype checks ([PR #8674](https://github.com/ponylang/ponyc/pull/8674))
- Fix slow compilation of default arguments that call methods with default arguments ([PR #8672](https://github.com/ponylang/ponyc/pull/8672))
- Fix slow compilation of type arguments when type aliases repeat ([PR #8689](https://github.com/ponylang/ponyc/pull/8689))
- Fix errors and extra code for a `repeat` condition that can't be reached ([PR #8699](https://github.com/ponylang/ponyc/pull/8699))
- Fix a crash with generic lambdas that leave out types ([PR #8708](https://github.com/ponylang/ponyc/pull/8708))
- Fix `--thin-lto` builds rejecting some `\noalloc\` calls on an intersection ([PR #8707](https://github.com/ponylang/ponyc/pull/8707))
- Fix the capability of `this->` in the `_init` and the `_final` of a primitive ([PR #8709](https://github.com/ponylang/ponyc/pull/8709))
- Fix rejection of `this` in a constructor when an argument sets the last field ([PR #8720](https://github.com/ponylang/ponyc/pull/8720))
- Fix the `type_api` query of `pony-agent-server` for an `iso` and a `trn` ([PR #8727](https://github.com/ponylang/ponyc/pull/8727))
- Reject an `addressof` in `_final` on a method that can send a message ([PR #8724](https://github.com/ponylang/ponyc/pull/8724))
- Reject a bare lambda that can send a message as an FFI argument in `_final` ([PR #8733](https://github.com/ponylang/ponyc/pull/8733))
- Fix matches that could give two `iso` references to one object ([PR #8729](https://github.com/ponylang/ponyc/pull/8729))
- Report an error in a shared `match` case body only once ([PR #8737](https://github.com/ponylang/ponyc/pull/8737))
- Fix a `match` with a type parameter not being exhaustive ([PR #8730](https://github.com/ponylang/ponyc/pull/8730))
- Fix rejection of a `_final` that calls a generic method which can't send a message ([PR #8740](https://github.com/ponylang/ponyc/pull/8740))
- Fix wrong subtype answers for types with `iftype` specializations ([PR #8721](https://github.com/ponylang/ponyc/pull/8721))
- Fix `ponyc` rejecting some functions that return `None` ([PR #8751](https://github.com/ponylang/ponyc/pull/8751))
- Fix release builds misapplying \noalloc\ across intersections and unions ([PR #8754](https://github.com/ponylang/ponyc/pull/8754))
- Fix compiler crash with a lambda or an object literal in an inherited method ([PR #8742](https://github.com/ponylang/ponyc/pull/8742))
- Fix rejection of `this` in a constructor when it goes through another expression ([PR #8759](https://github.com/ponylang/ponyc/pull/8759))
- Fix wrong errors, crashes and slow compiles in match checks ([PR #8758](https://github.com/ponylang/ponyc/pull/8758))
- Fix rejection of literals with several lambda types in a constraint ([PR #8762](https://github.com/ponylang/ponyc/pull/8762))
- Fix wrong default type arguments made from a type alias ([PR #8766](https://github.com/ponylang/ponyc/pull/8766))
- Fix viewpoint types behind type aliases being accepted in constraints ([PR #8767](https://github.com/ponylang/ponyc/pull/8767))
- Fix wrong default type arguments with a generic type alias ([PR #8778](https://github.com/ponylang/ponyc/pull/8778))
- Fix lost objects and wrong method calls with types that differ only in a `^` ([PR #8775](https://github.com/ponylang/ponyc/pull/8775))
- Fix wrong type parameter bounds in generic methods ([PR #8682](https://github.com/ponylang/ponyc/pull/8682))
- Fix an intersection not being a subtype of an interface with `iftype` specializations ([PR #8793](https://github.com/ponylang/ponyc/pull/8793))
- Reject a bare lambda that uses a consumed field as an FFI argument ([PR #8789](https://github.com/ponylang/ponyc/pull/8789))
- Fix StartProcess racing on reused process ids on Linux ([PR #8792](https://github.com/ponylang/ponyc/pull/8792))
- Fix capability soundness and target-type preservation in `as` casts ([PR #8795](https://github.com/ponylang/ponyc/pull/8795))
- Fix release builds rejecting bare `\noalloc\` calls on intersections ([PR #8799](https://github.com/ponylang/ponyc/pull/8799))
- Fix slow compilation of behavior parameters with nested type aliases ([PR #8803](https://github.com/ponylang/ponyc/pull/8803))
- Reject inherited methods with conflicting type-alias capabilities ([PR #8806](https://github.com/ponylang/ponyc/pull/8806))
- Fix unsound types in an `iftype` on `A!` or `A^` ([PR #8809](https://github.com/ponylang/ponyc/pull/8809))
- Fix rejection of `this` in a constructor when call arguments set the last field ([PR #8813](https://github.com/ponylang/ponyc/pull/8813))
- Fix `ponyc` rejecting valid `iftype` arguments to fixed FFI parameters ([PR #8816](https://github.com/ponylang/ponyc/pull/8816))
- Fix release builds rejecting classes that implement a `\noalloc\` trait behaviour ([PR #8819](https://github.com/ponylang/ponyc/pull/8819))
- Fix a crash on a call after a field's `consume` when a constraint rules out a type ([PR #8826](https://github.com/ponylang/ponyc/pull/8826))
- Alias non-last tuple elements so earlier elements cannot mutate a `val` ([PR #8833](https://github.com/ponylang/ponyc/pull/8833))
- Fix `_final` rejecting calls on capability unions of one concrete type ([PR #8834](https://github.com/ponylang/ponyc/pull/8834))
- Fix rejection of `\noalloc\` calls when a constraint rules out a type ([PR #8837](https://github.com/ponylang/ponyc/pull/8837))
- Fix match and as capability checks on non-ephemeral iso and trn operands ([PR #8846](https://github.com/ponylang/ponyc/pull/8846))
- Fix compiler crash when an object literal provides a type parameter or concrete type ([PR #8843](https://github.com/ponylang/ponyc/pull/8843))
- Fix `String` methods that read or write memory outside of the string ([PR #8866](https://github.com/ponylang/ponyc/pull/8866))
- Fix `Array.concat` writing outside of the array ([PR #8869](https://github.com/ponylang/ponyc/pull/8869))
- Accept `USize` type parameters for `Pointer[None]` in FFI calls ([PR #8870](https://github.com/ponylang/ponyc/pull/8870))
- Report a `\c_api\` method with a union that can't be compiled ([PR #8875](https://github.com/ponylang/ponyc/pull/8875))
- Reject bare lambdas that can't run in `runtime_override_defaults` ([PR #8876](https://github.com/ponylang/ponyc/pull/8876))
- Fix a large count making `Count` stop the program or write outside of its memory ([PR #8873](https://github.com/ponylang/ponyc/pull/8873))
- Fix `Array` using memory that it doesn't have after a very large length ([PR #8872](https://github.com/ponylang/ponyc/pull/8872))
- Fix broken source links for inherited methods in `pony-doc` ([PR #8879](https://github.com/ponylang/ponyc/pull/8879))
- Fix garbage collection of objects beside a bare lambda in a union of tuples ([PR #8878](https://github.com/ponylang/ponyc/pull/8878))
- Fix a crash when actors use the same program with `pony_compiler` ([PR #8882](https://github.com/ponylang/ponyc/pull/8882))
- Fix a `CompileSession` that succeeds for a program with an error ([PR #8881](https://github.com/ponylang/ponyc/pull/8881))
- Fix losing data that a peer sent before it reset a TCP connection ([PR #8889](https://github.com/ponylang/ponyc/pull/8889))
- Fix a compiler crash and a repeated error for a `try` with a jump in it ([PR #8886](https://github.com/ponylang/ponyc/pull/8886))
- Fix `RemoveDotSegments` taking very long for a long path ([PR #8888](https://github.com/ponylang/ponyc/pull/8888))
- Fix a crash and very long times when compiling an I-Regexp pattern ([PR #8891](https://github.com/ponylang/ponyc/pull/8891))
- Fix wrong results when copying a `String` or an `Array` into itself ([PR #8892](https://github.com/ponylang/ponyc/pull/8892))
- Fix a rejected `struct` that inherits a method with `this` at the end of a sequence ([PR #8896](https://github.com/ponylang/ponyc/pull/8896))
- Fix an error for an object literal that provides a trait through an alias with a viewpoint ([PR #8897](https://github.com/ponylang/ponyc/pull/8897))
- Show which code can leave a variable undefined ([PR #8901](https://github.com/ponylang/ponyc/pull/8901))
- Let nested lambdas and object literals use variables from further out ([PR #8902](https://github.com/ponylang/ponyc/pull/8902))
- Fix `Readline` losing or misplacing what you type before the prompt ([PR #8907](https://github.com/ponylang/ponyc/pull/8907))
- Fix escape sequences missing from redirected output on Windows ([PR #8909](https://github.com/ponylang/ponyc/pull/8909))
- Fix `pony-dep clean` removing dependencies that only a subpackage uses ([PR #8911](https://github.com/ponylang/ponyc/pull/8911))
- Fix wrong results of `String.compare_sub` and `String.count` ([PR #8913](https://github.com/ponylang/ponyc/pull/8913))
- Fix a compiler crash for a struct type that a program never makes ([PR #8914](https://github.com/ponylang/ponyc/pull/8914))
- Fix `Path.rel` returning a wrong path for an absolute and a relative path ([PR #8917](https://github.com/ponylang/ponyc/pull/8917))
- Fix `pony-dep` waiting 60 seconds when a server closes the connection early ([PR #8930](https://github.com/ponylang/ponyc/pull/8930))
- Fix `Promise.flatten_next` never resolving after its reject function returns a promise ([PR #8934](https://github.com/ponylang/ponyc/pull/8934))
- Fix `pony-dep` failing for a URL with an IPv6 address ([PR #8931](https://github.com/ponylang/ponyc/pull/8931))
- Fix a rejected `for` loop over `this` in an inherited method ([PR #8898](https://github.com/ponylang/ponyc/pull/8898))
- Fix `Format` cutting a string off at a null byte ([PR #8920](https://github.com/ponylang/ponyc/pull/8920))
- Fix `http_client` accepting a chunked body larger than `max_body_size` ([PR #8926](https://github.com/ponylang/ponyc/pull/8926))
- Fix a TCP client using a full CPU core after a dual-stack connect ([PR #8921](https://github.com/ponylang/ponyc/pull/8921))
- Fix `TCPListener` in `net/notifier` keeping closed connections in memory ([PR #8936](https://github.com/ponylang/ponyc/pull/8936))
- Fix a TCP listener with a limit that stops accepting after TLS sessions can't start ([PR #8939](https://github.com/ponylang/ponyc/pull/8939))
- Fix a `DTLS` session being unusable after a write of more than 16 KiB ([PR #8941](https://github.com/ponylang/ponyc/pull/8941))
- Fix `Timers` keeping timers that have finished ([PR #8950](https://github.com/ponylang/ponyc/pull/8950))
- Fix `Promise.add` not waiting for both promises if a type is `Any` ([PR #8955](https://github.com/ponylang/ponyc/pull/8955))
- Fix compiler crash on an error inside a parenthesised `match` pattern ([PR #8965](https://github.com/ponylang/ponyc/pull/8965))
- Fix `Iter` returning elements that don't exist if their type is `Any` ([PR #8960](https://github.com/ponylang/ponyc/pull/8960))
- Fix `DTLS` sessions splitting long messages and losing some ([PR #8943](https://github.com/ponylang/ponyc/pull/8943))
- Fix `VariableSize` waiting for more data if its size is too small ([PR #8953](https://github.com/ponylang/ponyc/pull/8953))
- Fix `pony_bench` reporting a wrong median ([PR #8963](https://github.com/ponylang/ponyc/pull/8963))
- Fix `cli` rejecting help and options after a subcommand ([PR #8954](https://github.com/ponylang/ponyc/pull/8954))
- Fix `match` patterns whose type has a bare `eq` ([PR #8966](https://github.com/ponylang/ponyc/pull/8966))
- Check `\noalloc\` calls against the one type that a constraint leaves ([PR #8969](https://github.com/ponylang/ponyc/pull/8969))
- Fix a closing TCP connection ignoring its idle timeout or using a full CPU ([PR #8883](https://github.com/ponylang/ponyc/pull/8883))
- Fix `Timer.abs` never firing for some times in the past ([PR #8952](https://github.com/ponylang/ponyc/pull/8952))
- Fix `Time.perf_begin` and `Time.perf_end` letting other code into the measured block in release builds ([PR #8985](https://github.com/ponylang/ponyc/pull/8985))
- Fix type aliases being rejected in the subject of an `iftype` ([PR #8977](https://github.com/ponylang/ponyc/pull/8977))
- Accept more uses of objects that a `recover` block makes ([PR #8940](https://github.com/ponylang/ponyc/pull/8940))
- Follow virtual calls in the check for `\noalloc\` methods ([PR #8987](https://github.com/ponylang/ponyc/pull/8987))
- Infer the capability of a lambda from a viewpoint-adapted type ([PR #8986](https://github.com/ponylang/ponyc/pull/8986))
- Fix `pony_bench` reporting processor cycles as nanoseconds ([PR #8994](https://github.com/ponylang/ponyc/pull/8994))
- Fix a new TCP connection taking over the socket of the one it replaces ([PR #8993](https://github.com/ponylang/ponyc/pull/8993))
- Fix `VariableSize` rejecting some data that isn't aligned to bytes ([PR #8990](https://github.com/ponylang/ponyc/pull/8990))
- Fix a `.>` chain on a field allowing a `val` to be changed ([PR #8998](https://github.com/ponylang/ponyc/pull/8998))
- Fix valid matches rejected when a constraint combines a union with a capability set ([PR #9005](https://github.com/ponylang/ponyc/pull/9005))
- Fix timers with an interval firing too often ([PR #9003](https://github.com/ponylang/ponyc/pull/9003))
- Find the definition of members on more kinds of receivers in `pony-lsp` ([PR #9002](https://github.com/ponylang/ponyc/pull/9002))
- Fix `pony_bench` printing `nan` for the standard deviation and warming up for too long ([PR #9009](https://github.com/ponylang/ponyc/pull/9009))
- Fix `http_client` using a connection that the server ended, and accepting responses it didn't ask for ([PR #9010](https://github.com/ponylang/ponyc/pull/9010))
- Fix `\noalloc\` methods that allocate after LTO inlines them into another package ([PR #9011](https://github.com/ponylang/ponyc/pull/9011))
- Reject `match` patterns whose `eq` breaks a rule for calls ([PR #9012](https://github.com/ponylang/ponyc/pull/9012))
- Highlight `this` in `pony-lsp` ([PR #9033](https://github.com/ponylang/ponyc/pull/9033))
- Fix false errors for inherited methods with a viewpoint in the signature ([PR #9028](https://github.com/ponylang/ponyc/pull/9028))
- Fix `RedirectFollower` losing a timer when it moves to a new connection ([PR #9032](https://github.com/ponylang/ponyc/pull/9032))
- Fix DTLS sessions ending after a damaged record with LibreSSL ([PR #9026](https://github.com/ponylang/ponyc/pull/9026))
- Fix slow compilation of code that uses type aliases that repeat ([PR #8999](https://github.com/ponylang/ponyc/pull/8999))
- Fix contextual element-type inference for array literals ([PR #9038](https://github.com/ponylang/ponyc/pull/9038))
- Fix `pony-doc` overwriting the pages of a package with a similar name ([PR #9050](https://github.com/ponylang/ponyc/pull/9050))
- Fix false `match` conflicts between a tuple case and a case of another type ([PR #9029](https://github.com/ponylang/ponyc/pull/9029))
- Fix `Directory.entries` leaving out entries if the directory can't be read ([PR #9047](https://github.com/ponylang/ponyc/pull/9047))
- Accept a type that combines traits with different default arguments ([PR #9045](https://github.com/ponylang/ponyc/pull/9045))
- Fix a compiler crash when matching a view of a view ([PR #9052](https://github.com/ponylang/ponyc/pull/9052))
- Fix errors and crashes with a type alias in a default type argument ([PR #9054](https://github.com/ponylang/ponyc/pull/9054))
- Don't use a certificate's common name if its DNS name can't be used ([PR #9060](https://github.com/ponylang/ponyc/pull/9060))
- Fix valid type arguments rejected in an `iftype` branch that never runs ([PR #9057](https://github.com/ponylang/ponyc/pull/9057))
- Fix slow type checking of type aliases that nest through tuples ([PR #9061](https://github.com/ponylang/ponyc/pull/9061))
- Fix certificates being accepted for the wrong host because of how their common name is stored ([PR #9067](https://github.com/ponylang/ponyc/pull/9067))
- Fix a compiler crash with a default type argument and a class that has one too ([PR #9070](https://github.com/ponylang/ponyc/pull/9070))
- Fix valid code rejected in an `iftype` when a constraint names the tested type parameter ([PR #9072](https://github.com/ponylang/ponyc/pull/9072))
- Fix wrong capabilities for viewpoints ([PR #9079](https://github.com/ponylang/ponyc/pull/9079))
- Fix recursive type aliases losing a viewpoint on themselves ([PR #9088](https://github.com/ponylang/ponyc/pull/9088))
- Fix slow compiles when a type parameter's constraint repeats a type ([PR #9091](https://github.com/ponylang/ponyc/pull/9091))
- Fix TCPListener counting replaced connections against its limit forever ([PR #9082](https://github.com/ponylang/ponyc/pull/9082))
- Fix rejection of `this` in generic calls inside a constructor ([PR #9102](https://github.com/ponylang/ponyc/pull/9102))
- Fix slow compilation of calls with named arguments on constrained type parameters ([PR #9093](https://github.com/ponylang/ponyc/pull/9093))
- Fix listeners and UDP sockets that are closed or replaced before they start ([PR #9094](https://github.com/ponylang/ponyc/pull/9094))
- Fix slow compilation of type parameter constraints when type aliases repeat ([PR #9103](https://github.com/ponylang/ponyc/pull/9103))
- Fix valid type aliases behind a viewpoint rejected in an `iftype` branch that never runs ([PR #9104](https://github.com/ponylang/ponyc/pull/9104))
- Fix valid `match` patterns on unions being rejected ([PR #9101](https://github.com/ponylang/ponyc/pull/9101))
- Fix type aliases of tuples being rejected on the right side of an `iftype` ([PR #9130](https://github.com/ponylang/ponyc/pull/9130))
- Fix crashes and wrong errors when a default type argument uses a later type alias ([PR #9122](https://github.com/ponylang/ponyc/pull/9122))
- Fix a compiler crash when calling a constructor on a method result that has the receiver's viewpoint ([PR #9131](https://github.com/ponylang/ponyc/pull/9131))
- Fix compiler crashes and wrong errors for viewpoints that involve an intersection type ([PR #9143](https://github.com/ponylang/ponyc/pull/9143))
- Fix missing reasons in the error for an intersection type that isn't a subtype of an interface ([PR #9148](https://github.com/ponylang/ponyc/pull/9148))
- Fix `ponyc` rejecting capability sets in `iftype` method specialization guards ([PR #9146](https://github.com/ponylang/ponyc/pull/9146))
- Fix capability checks for viewpoint-adapted match operands and patterns ([PR #9163](https://github.com/ponylang/ponyc/pull/9163))
- Fix valid calls rejected when a constraint rules out a type ([PR #9168](https://github.com/ponylang/ponyc/pull/9168))
- Fix `TCPConnection` aborting the program or connecting twice before it has started ([PR #9187](https://github.com/ponylang/ponyc/pull/9187))
- Fix lambdas not getting their types from a union with a type that they can't be ([PR #9186](https://github.com/ponylang/ponyc/pull/9186))
- Recover constructor calls in more positions with a declared type ([PR #9190](https://github.com/ponylang/ponyc/pull/9190))
- Fix a `tag` being accepted as a `val` through the alias of a viewpoint ([PR #9175](https://github.com/ponylang/ponyc/pull/9175))
- Fix reading a field through a type parameter that has an intersection as its constraint or that an `iftype` narrows ([PR #9188](https://github.com/ponylang/ponyc/pull/9188))
- Fix type names for lambda types that use `this->` ([PR #9204](https://github.com/ponylang/ponyc/pull/9204))
- Fix valid nested `iftype` conditions on two type parameters being rejected ([PR #9107](https://github.com/ponylang/ponyc/pull/9107))
- Fix `\noalloc, inline\` methods that allocate ([PR #9207](https://github.com/ponylang/ponyc/pull/9207))
- Report one error for a numeric literal that can't take the type of the other branches ([PR #9214](https://github.com/ponylang/ponyc/pull/9214))
- Fix valid code being rejected in methods with an `iftype` guard ([PR #9241](https://github.com/ponylang/ponyc/pull/9241))
- Fix constructor calls not being recovered in an `iftype` inside other control flow ([PR #9250](https://github.com/ponylang/ponyc/pull/9250))
- Fix valid programs being rejected when a viewpoint depends on a type parameter ([PR #9254](https://github.com/ponylang/ponyc/pull/9254))
- Fix rejection of intersection value patterns when only one member's `eq` returns `Bool` ([PR #9274](https://github.com/ponylang/ponyc/pull/9274))
- Fix `recover` rejecting valid programs when the type is a viewpoint ([PR #9273](https://github.com/ponylang/ponyc/pull/9273))
- Fix struct constructor calls not being recovered in the branches of an argument of a generic call ([PR #9278](https://github.com/ponylang/ponyc/pull/9278))
- Fix default type arguments being dropped for arguments that fit them ([PR #9293](https://github.com/ponylang/ponyc/pull/9293))
- Fix a type parameter being accepted outside its constraint ([PR #9295](https://github.com/ponylang/ponyc/pull/9295))
- Fix lambdas being rejected for type parameters with a capability set ([PR #9297](https://github.com/ponylang/ponyc/pull/9297))
- Fix `iso` and `trn` lambdas not getting their types from a union ([PR #9302](https://github.com/ponylang/ponyc/pull/9302))
- Fix inferred struct type arguments being rejected ([PR #9291](https://github.com/ponylang/ponyc/pull/9291))
- Fix a compiler crash when a recursive type alias passes itself to another alias ([PR #9333](https://github.com/ponylang/ponyc/pull/9333))
- Fix the type of a value leaving an `iftype` that narrows its type parameter's constraint ([PR #9313](https://github.com/ponylang/ponyc/pull/9313))
- Fix timers firing at the wrong time on DragonFly BSD ([PR #9339](https://github.com/ponylang/ponyc/pull/9339))
- Fix false errors for calls on type parameters that can be `iso` or `trn` ([PR #9349](https://github.com/ponylang/ponyc/pull/9349))
- Fix valid programs being rejected when a viewpoint can be more than one type ([PR #9300](https://github.com/ponylang/ponyc/pull/9300))
- Fix a crash when an operator on numbers has a `recover` with another type in it ([PR #9353](https://github.com/ponylang/ponyc/pull/9353))
- Fix a compiler crash on a viewpoint in an alias with a `!` or `^` in an `iftype` condition ([PR #9346](https://github.com/ponylang/ponyc/pull/9346))
- Fix the type of a call that selects an `iftype` specialization ([PR #9383](https://github.com/ponylang/ponyc/pull/9383))
- Fix valid values rejected for a type parameter with another type parameter in its union constraint ([PR #9379](https://github.com/ponylang/ponyc/pull/9379))
- Fix wrong capabilities for a type parameter with an `&` in its constraint ([PR #9360](https://github.com/ponylang/ponyc/pull/9360))
- Fix a `Bool box` field not being accepted as a condition in a `fun box` ([PR #9385](https://github.com/ponylang/ponyc/pull/9385))
- Fix `match` and `as` rejecting tuples with a bare lambda ([PR #9397](https://github.com/ponylang/ponyc/pull/9397))
- Fix calls being rejected on a type parameter with a union as its constraint ([PR #9403](https://github.com/ponylang/ponyc/pull/9403))
- Fix valid values rejected for a type parameter with a class and another type parameter in its constraint ([PR #9408](https://github.com/ponylang/ponyc/pull/9408))
- Fix the check of a match on a type parameter with an `&` and unions in its constraint ([PR #9406](https://github.com/ponylang/ponyc/pull/9406))
- Report more patterns that can never match in a method with type parameters ([PR #9407](https://github.com/ponylang/ponyc/pull/9407))
- Name the method that's wrong in more errors about recursive interfaces ([PR #9410](https://github.com/ponylang/ponyc/pull/9410))
- Accept a type parameter constrained to `Bool` as a condition ([PR #9426](https://github.com/ponylang/ponyc/pull/9426))
- Fix valid programs rejected because of an `iftype` method that is never chosen ([PR #9421](https://github.com/ponylang/ponyc/pull/9421))
- Fix "not enough arguments" when each method that can run has a default ([PR #9425](https://github.com/ponylang/ponyc/pull/9425))
- Move objects passed in tuples to the stack when the called method isn't inlined ([PR #9433](https://github.com/ponylang/ponyc/pull/9433))
- Stop printing tuples the program doesn't contain in viewpoint subtype errors ([PR #9436](https://github.com/ponylang/ponyc/pull/9436))
- Fix the check of a match on a type parameter with another type parameter in its constraint ([PR #9447](https://github.com/ponylang/ponyc/pull/9447))
- Fix valid programs rejected because `ponyc` stopped comparing types too early ([PR #9446](https://github.com/ponylang/ponyc/pull/9446))
- Fix wrong suggestions to consume a value ([PR #9444](https://github.com/ponylang/ponyc/pull/9444))
- Fix valid `iftype` conditions on type parameters that name each other being rejected ([PR #9459](https://github.com/ponylang/ponyc/pull/9459))
- Fix union type inference for lambdas with a written capability and viewpoints ([PR #9456](https://github.com/ponylang/ponyc/pull/9456))
- Keep the default type argument in two more kinds of calls ([PR #9448](https://github.com/ponylang/ponyc/pull/9448))
- Fix valid `match` expressions rejected for a type parameter with large unions ([PR #9465](https://github.com/ponylang/ponyc/pull/9465))
- Fix unsafe captures of a type parameter that can be a union ([PR #9468](https://github.com/ponylang/ponyc/pull/9468))
- Fix the written type of a lambda's `_` parameter being ignored ([PR #9469](https://github.com/ponylang/ponyc/pull/9469))
- Fix valid actor literals rejected when a field initialiser consumes a variable next to a local with the same name ([PR #9471](https://github.com/ponylang/ponyc/pull/9471))
- Fix objects created in a loop having the same `digestof` in release builds ([PR #9478](https://github.com/ponylang/ponyc/pull/9478))
- Fix pony-lsp rename for named arguments and lambda captures ([PR #9490](https://github.com/ponylang/ponyc/pull/9490))
- Fix slow compilation of type aliases whose default type arguments repeat ([PR #9493](https://github.com/ponylang/ponyc/pull/9493))
- Fix duplicate pony-lint diagnostics for field initializers ([PR #9504](https://github.com/ponylang/ponyc/pull/9504))
- Fix wrong errors for code that a `\noalloc\` method doesn't run ([PR #9503](https://github.com/ponylang/ponyc/pull/9503))
- Fix viewpoint-adapted types keeping named receiver types on the left side ([PR #9509](https://github.com/ponylang/ponyc/pull/9509))
- Fix `--thin-lto` rejecting valid `\noalloc\` calls across packages ([PR #9511](https://github.com/ponylang/ponyc/pull/9511))
- Add semantic highlighting and fix references and stale symbols in pony-lsp ([PR #9519](https://github.com/ponylang/ponyc/pull/9519))
- Make `_final`, `\noalloc\`, and consumed-field receiver checks order-independent and enforce a 1024-combination limit ([PR #9517](https://github.com/ponylang/ponyc/pull/9517))
- Enforce constructability in `\noalloc\` checks and reject indeterminate `iftype` specialization guards ([PR #9522](https://github.com/ponylang/ponyc/pull/9522))
- Fix ephemeral iso^ and trn^ viewpoint origins keeping named receiver types ([PR #9525](https://github.com/ponylang/ponyc/pull/9525))
- Fix automatic constructor recovery for intersections, unions, and viewpoints ([PR #9526](https://github.com/ponylang/ponyc/pull/9526))
- Reject constructor calls on non-concrete receivers in `\noalloc\` methods before code generation ([PR #9537](https://github.com/ponylang/ponyc/pull/9537))
- Fix 'this->' viewpoints in lambdas inside non-box methods and field initialisers ([PR #9536](https://github.com/ponylang/ponyc/pull/9536))
- Canonicalize ignored alias type arguments during reification ([PR #9538](https://github.com/ponylang/ponyc/pull/9538))
- Fix missing and misplaced inlay hints in pony-lsp ([PR #9545](https://github.com/ponylang/ponyc/pull/9545))
- Lift object literals that inherit a behaviour to anonymous actors ([PR #9546](https://github.com/ponylang/ponyc/pull/9546))
- Fix order-dependent subtyping for unreachable `iftype` specializations ([PR #9550](https://github.com/ponylang/ponyc/pull/9550))
- Fix automatic constructor recovery for type parameters ([PR #9551](https://github.com/ponylang/ponyc/pull/9551))
- Fix union folding hiding invalid intersections in type aliases and viewpoints ([PR #9565](https://github.com/ponylang/ponyc/pull/9565))
- Fix valid programs rejected because of unions in constraints ([PR #9566](https://github.com/ponylang/ponyc/pull/9566))
- Fix invalid intersections on arrow left sides hidden in type alias bodies ([PR #9570](https://github.com/ponylang/ponyc/pull/9570))
- Fix automatic constructor recovery when another type parameter constrains the target ([PR #9571](https://github.com/ponylang/ponyc/pull/9571))
- Report indeterminate subtype checks when collapsing union and intersection members ([PR #9579](https://github.com/ponylang/ponyc/pull/9579))
- Fix `--thin-lto` rejecting `\noalloc\` methods that forward objects through uninlined methods ([PR #9580](https://github.com/ponylang/ponyc/pull/9580))
- Reject invalid alias intersections in viewpoint-adapted default type arguments ([PR #9575](https://github.com/ponylang/ponyc/pull/9575))
- Fix false complexity errors for recursive type aliases with lambda types and viewpoints ([PR #9585](https://github.com/ponylang/ponyc/pull/9585))
- Fix non-capturing lambda identity with type aliases that discard `this->` ([PR #9586](https://github.com/ponylang/ponyc/pull/9586))
- Fix capability-set bounds on type alias parameters in lambda types ([PR #9587](https://github.com/ponylang/ponyc/pull/9587))
- Fix constructable type parameters in lambda types written through type aliases ([PR #9592](https://github.com/ponylang/ponyc/pull/9592))
- Reject matching empty interfaces against unconstrained or bare capability-set type parameters that can be unsafe tuples ([PR #9547](https://github.com/ponylang/ponyc/pull/9547))
- Fix viewpoint-simplified default type arguments ([PR #9600](https://github.com/ponylang/ponyc/pull/9600))
- Fix which variables have a value after a `match` case fails ([PR #9627](https://github.com/ponylang/ponyc/pull/9627))
- Stop simplifying viewpoints with unsatisfiable or undecided origins ([PR #9628](https://github.com/ponylang/ponyc/pull/9628))
- Report an error in the type written for an object literal's field or a lambda capture once ([PR #9640](https://github.com/ponylang/ponyc/pull/9640))
- Fix pony-lint, pony-lsp, and other tools crashing on deeply nested expressions ([PR #9650](https://github.com/ponylang/ponyc/pull/9650))
- Fix crashes on macOS with some stack size limits ([PR #9656](https://github.com/ponylang/ponyc/pull/9656))
- Fix valid `\noalloc\` methods rejected when the receiver of a call is fixed ([PR #9664](https://github.com/ponylang/ponyc/pull/9664))
- Fix equal `iftype` guards rejected for a viewpoint with no effect ([PR #9657](https://github.com/ponylang/ponyc/pull/9657))
- Recover more constructor calls when the declared type is a type parameter ([PR #9669](https://github.com/ponylang/ponyc/pull/9669))
- Fix valid matches rejected for a union with an `iso^` or `trn^` member ([PR #9684](https://github.com/ponylang/ponyc/pull/9684))
- Include C headers in Windows archives ([PR #9692](https://github.com/ponylang/ponyc/pull/9692))
- Fix false errors for a `match` on a tuple element read through a consumed `iso` or `trn` ([PR #9687](https://github.com/ponylang/ponyc/pull/9687))
- Fix compiler crash when a variable without a type gets no value ([PR #9685](https://github.com/ponylang/ponyc/pull/9685))
- Fix a crash and slow compiles with deeply nested type aliases ([PR #9700](https://github.com/ponylang/ponyc/pull/9700))
- Include license texts in ponyc archives ([PR #9701](https://github.com/ponylang/ponyc/pull/9701))
- Fix crashes when a `match` or `as` binds a whole tuple as another type ([PR #9705](https://github.com/ponylang/ponyc/pull/9705))
- Count each async property sample once in PonyTest ([PR #9707](https://github.com/ponylang/ponyc/pull/9707))
- Accept structs and bare lambdas as type arguments in more places ([PR #9712](https://github.com/ponylang/ponyc/pull/9712))
- Accept a value that fits because of another type parameter ([PR #9706](https://github.com/ponylang/ponyc/pull/9706))
- Keep saved PonyTest inputs when a later replay fails ([PR #9715](https://github.com/ponylang/ponyc/pull/9715))
- Wait for pending unit actions after PonyTest properties pass ([PR #9724](https://github.com/ponylang/ponyc/pull/9724))
- Count each expected action in a PonyTest property ([PR #9728](https://github.com/ponylang/ponyc/pull/9728))
- Keep rejected PonyTest samples separate from retries ([PR #9719](https://github.com/ponylang/ponyc/pull/9719))
- Encode local paths in pony-doc MkDocs links ([PR #9734](https://github.com/ponylang/ponyc/pull/9734))
- Fix errors and crashes when a provides list names an alias with a viewpoint ([PR #9735](https://github.com/ponylang/ponyc/pull/9735))
- Show commands when a stateful PonyTest assertion fails ([PR #9738](https://github.com/ponylang/ponyc/pull/9738))
- Use fresh random draws to mutate PonyTest samples ([PR #9739](https://github.com/ponylang/ponyc/pull/9739))
- Keep failures when PonyTest cannot replay a saved input ([PR #9736](https://github.com/ponylang/ponyc/pull/9736))
- Fix false errors for lambda types that need an `iftype` ([PR #9747](https://github.com/ponylang/ponyc/pull/9747))
- Fix valid `\noalloc\` methods rejected when they match on a new object ([PR #9748](https://github.com/ponylang/ponyc/pull/9748))
- Check the type arguments of an alias in a provides list ([PR #9761](https://github.com/ponylang/ponyc/pull/9761))
- Fix valid type arguments rejected for a constraint that only one type can meet ([PR #9767](https://github.com/ponylang/ponyc/pull/9767))
- Fix memory that `pony-lsp` lost each time it compiled ([PR #9768](https://github.com/ponylang/ponyc/pull/9768))
- Fix valid matches on tuples with many union elements being rejected ([PR #9772](https://github.com/ponylang/ponyc/pull/9772))
- Use both `apply` and `values` of an interface to infer an array literal's type ([PR #9779](https://github.com/ponylang/ponyc/pull/9779))
- Infer a lambda's types only from types that the lambda can have ([PR #9782](https://github.com/ponylang/ponyc/pull/9782))
- Fix `pony-lsp` using more and more memory as you work ([PR #9784](https://github.com/ponylang/ponyc/pull/9784))
- Fix valid `\noalloc\` methods rejected when they match an object against a number ([PR #9790](https://github.com/ponylang/ponyc/pull/9790))
- Give a number literal its type from each of the other branches ([PR #9794](https://github.com/ponylang/ponyc/pull/9794))
- Fix compile time doubling with each level of tuple nesting ([PR #9803](https://github.com/ponylang/ponyc/pull/9803))
- Fix valid `\noalloc\` methods rejected when each branch of an `if` makes the matched object ([PR #9799](https://github.com/ponylang/ponyc/pull/9799))
- Fix compiler crash when a recursive type alias passes itself through several aliases ([PR #9807](https://github.com/ponylang/ponyc/pull/9807))
- Reject a discarded `addressof` in an FFI argument ([PR #9815](https://github.com/ponylang/ponyc/pull/9815))
- Accept a tuple as the condition for a single type parameter ([PR #9811](https://github.com/ponylang/ponyc/pull/9811))
- Accept a tuple for a type parameter whose type argument is a tuple ([PR #9820](https://github.com/ponylang/ponyc/pull/9820))
- Reject unsafe uses of `addressof` while a variable or a field is consumed ([PR #9821](https://github.com/ponylang/ponyc/pull/9821))
- Fix a field of a consumed object that couldn't be read as its type in an `iftype` ([PR #9829](https://github.com/ponylang/ponyc/pull/9829))
- Fix local variables overwriting each other ([PR #9838](https://github.com/ponylang/ponyc/pull/9838))
- Fix false errors for generic methods called while a field is consumed ([PR #9837](https://github.com/ponylang/ponyc/pull/9837))
- Fix valid calls rejected on a union with an `iso` or a `trn` member ([PR #9839](https://github.com/ponylang/ponyc/pull/9839))
- Reject methods that give C the address of a field that a consumed field was reached through ([PR #9842](https://github.com/ponylang/ponyc/pull/9842))
- Fix `--thin-lto` rejecting `\noalloc\` methods because of a match case that can't run ([PR #9854](https://github.com/ponylang/ponyc/pull/9854))
- Fix rejected method calls on a tuple element of a consumed `iso` or `trn` ([PR #9855](https://github.com/ponylang/ponyc/pull/9855))
- Recover constructor calls when unions in several constraints decide the capability ([PR #9858](https://github.com/ponylang/ponyc/pull/9858))
- Reject `addressof` for a field that is ephemeral ([PR #9853](https://github.com/ponylang/ponyc/pull/9853))
- Avoid an allocation when a method's result becomes a wider type ([PR #9865](https://github.com/ponylang/ponyc/pull/9865))
- Reject ephemeral types in unassigned field and local declarations ([PR #9870](https://github.com/ponylang/ponyc/pull/9870))
- Fix rejected match patterns with a union type whose members have different `eq` methods ([PR #9872](https://github.com/ponylang/ponyc/pull/9872))
- Fix false clashes between inherited methods whose types are written differently ([PR #9875](https://github.com/ponylang/ponyc/pull/9875))
- Fix error details that name the wrong member of a union ([PR #9880](https://github.com/ponylang/ponyc/pull/9880))
- Accept `\noalloc\` methods that pass a new object to a `\noalloc, noinline\` method in another package with `--thin-lto` ([PR #9881](https://github.com/ponylang/ponyc/pull/9881))
- Fix type argument inference for unions of equivalent tuples ([PR #9883](https://github.com/ponylang/ponyc/pull/9883))
- Accept a type argument that fits because of another type parameter ([PR #9884](https://github.com/ponylang/ponyc/pull/9884))
- Fix compiler hang on a constructor that creates several objects of its own type ([PR #9873](https://github.com/ponylang/ponyc/pull/9873))
- Fix `iftype` guards that always hold because two type parameters are the same ([PR #9888](https://github.com/ponylang/ponyc/pull/9888))
- Fix the type of a field's old value for some type parameters ([PR #9905](https://github.com/ponylang/ponyc/pull/9905))
- Infer a type argument that fits because of another type parameter ([PR #9908](https://github.com/ponylang/ponyc/pull/9908))
- Fix valid programs rejected because of the order of their methods ([PR #9910](https://github.com/ponylang/ponyc/pull/9910))

### Added

- Check API links in docstrings with pony-doc ([PR #9714](https://github.com/ponylang/ponyc/pull/9714))
- Add `TokenIds.tk_dispatchthis` and `TokenIds.tk_dispatchthis_kept` to `pony_compiler` ([PR #9605](https://github.com/ponylang/ponyc/pull/9605))
- Allow explicit concrete capabilities on type parameters and `val`/`box`/`tag` capabilities on bare types through aliases and type parameters ([PR #9140](https://github.com/ponylang/ponyc/pull/9140))
- Let a method with extra default arguments count as the shorter method ([PR #9062](https://github.com/ponylang/ponyc/pull/9062))
- Add `TokenIds.tk_omittedarg` to `pony_compiler` ([PR #8893](https://github.com/ponylang/ponyc/pull/8893))
- Add the capability sets `#send*` and `#any*` ([PR #8736](https://github.com/ponylang/ponyc/pull/8736))
- Add an `AST` method to identify copied field initialisers ([PR #8596](https://github.com/ponylang/ponyc/pull/8596))
- Add a scope to `CompileSession.is_sendable` in `pony_compiler` ([PR #8681](https://github.com/ponylang/ponyc/pull/8681))
- Add `CompileSession.receiver_cap` to `pony_compiler` ([PR #8668](https://github.com/ponylang/ponyc/pull/8668))
- Add Nix flake package for x86-64 Linux ([PR #6504](https://github.com/ponylang/ponyc/pull/6504))
- Add mutation testing ([PR #6311](https://github.com/ponylang/ponyc/pull/6311))
- Allow garbage collection during a behavior ([PR #6688](https://github.com/ponylang/ponyc/pull/6688))
- Add viewpoint adaptation hint to assignment errors ([PR #6720](https://github.com/ponylang/ponyc/pull/6720))
- Allow using a private type from another package through a public alias ([PR #6751](https://github.com/ponylang/ponyc/pull/6751))
- Add an `AST` method to identify inherited code ([PR #6751](https://github.com/ponylang/ponyc/pull/6751))
- Debian 13 added as a supported platform ([PR #7312](https://github.com/ponylang/ponyc/pull/7312))
- Allow `digestof` on any expression ([PR #7732](https://github.com/ponylang/ponyc/pull/7732))
- Compile C shims with a stack protector on macOS and OpenBSD ([PR #8528](https://github.com/ponylang/ponyc/pull/8528))
- Add an `AST` method for the `^` and `!` on a whole viewpoint type ([PR #8588](https://github.com/ponylang/ponyc/pull/8588))
- Allow a capability set without a type in a type parameter's constraint ([PR #8774](https://github.com/ponylang/ponyc/pull/8774))
- Allow a capability set without a type in an iftype condition ([PR #8805](https://github.com/ponylang/ponyc/pull/8805))
- Allow FFI calls in the default methods of traits and interfaces ([PR #8982](https://github.com/ponylang/ponyc/pull/8982))
- Add `AST.explicit_capability` to `pony_compiler` ([PR #9374](https://github.com/ponylang/ponyc/pull/9374))
- Add semantic highlighting and fix references and stale symbols in pony-lsp ([PR #9519](https://github.com/ponylang/ponyc/pull/9519))
- Add Go to Implementation to pony-lsp ([PR #9535](https://github.com/ponylang/ponyc/pull/9535))
- Add a Starlight backend to pony-doc ([PR #9695](https://github.com/ponylang/ponyc/pull/9695))
- Choose how pony-doc documents external packages ([PR #9703](https://github.com/ponylang/ponyc/pull/9703))
- Find types that match an interface without `is` in pony-lsp's Go to Implementation ([PR #9717](https://github.com/ponylang/ponyc/pull/9717))
- Check fixed inputs in PonyTest properties ([PR #9718](https://github.com/ponylang/ponyc/pull/9718))
- Find implementations of traits and interfaces in pony-doc ([PR #9727](https://github.com/ponylang/ponyc/pull/9727))
- Explain when a box function is the reason that a value is box ([PR #9846](https://github.com/ponylang/ponyc/pull/9846))
- Allow `addressof` and partial application of a union's method if its parameter types combine ([PR #9847](https://github.com/ponylang/ponyc/pull/9847))

### Changed

- Reject undecidable `iftype` expressions and guards in `_final`, consumed-field, and `runtime_override_defaults` checks ([PR #9895](https://github.com/ponylang/ponyc/pull/9895))
- Require a type for more arguments of calls on an intersection with a union in it ([PR #9824](https://github.com/ponylang/ponyc/pull/9824))
- Require a `Bool` from `has_next` in a `for` with more than one iterator ([PR #9680](https://github.com/ponylang/ponyc/pull/9680))
- Keep all members of a union that you write ([PR #9661](https://github.com/ponylang/ponyc/pull/9661))
- Report an error if `ponyc` can't decide on the type of an expression ([PR #9661](https://github.com/ponylang/ponyc/pull/9661))
- Reject an object literal that provides a type alias for a union ([PR #9661](https://github.com/ponylang/ponyc/pull/9661))
- Check a generic `match` or `as` where it's written ([PR #9660](https://github.com/ponylang/ponyc/pull/9660))
- Reject types that are only ephemeral for some type arguments ([PR #9634](https://github.com/ponylang/ponyc/pull/9634))
- Use all distinct types in a union to infer lambdas and array literals ([PR #9634](https://github.com/ponylang/ponyc/pull/9634))
- Keep all members of a type alias when inferring type arguments ([PR #9634](https://github.com/ponylang/ponyc/pull/9634))
- Narrow intersection constraints in `match`, `as`, and overrides ([PR #9599](https://github.com/ponylang/ponyc/pull/9599))
- Renumber `pony_compiler` token IDs after `tk_omittedarg` ([PR #9605](https://github.com/ponylang/ponyc/pull/9605))
- Check `this->` in a primitive for a `ref` receiver ([PR #9845](https://github.com/ponylang/ponyc/pull/9845))
- Keep non-sendable tag-lub viewpoints unchanged under default recover and strip viewpoint origins under explicit recover ([PR #9454](https://github.com/ponylang/ponyc/pull/9454))
- Reject mismatched inherited `iftype` specializations and shadowing or undecidable local specializations ([PR #9428](https://github.com/ponylang/ponyc/pull/9428))
- Reject tuples, viewpoints and ephemeral types as constraints in a type alias's lambda type ([PR #9242](https://github.com/ponylang/ponyc/pull/9242))
- Reject a capability on a tuple through a type alias ([PR #9242](https://github.com/ponylang/ponyc/pull/9242))
- Change how a lambda or an array literal in a tuple gets its type from a union of tuples ([PR #9205](https://github.com/ponylang/ponyc/pull/9205))
- Use the parameter types that you write to choose a lambda's type from a union ([PR #9205](https://github.com/ponylang/ponyc/pull/9205))
- Reject non-`val` capabilities on type parameters whose constraints allow bare types ([PR #9140](https://github.com/ponylang/ponyc/pull/9140))
- Reject cyclic capability or modifier constraints on type parameters, capability sets on type parameters, and explicit capabilities on the left-hand side of an `iftype` condition or guard ([PR #9140](https://github.com/ponylang/ponyc/pull/9140))
- Report ambiguous numeric literals in `iftype` branches when an expected union combines a concrete numeric type with a narrowed type parameter ([PR #9084](https://github.com/ponylang/ponyc/pull/9084))
- Match a type whose method has extra default arguments against a shorter interface ([PR #9062](https://github.com/ponylang/ponyc/pull/9062))
- Reject `iso^` and `trn^` type arguments that a constraint doesn't allow ([PR #8972](https://github.com/ponylang/ponyc/pull/8972))
- Reject generic parameter types that can be `iso^` or `trn^` ([PR #8972](https://github.com/ponylang/ponyc/pull/8972))
- Change `Array.init`, `List.from` and `StatefulContext.create` ([PR #8972](https://github.com/ponylang/ponyc/pull/8972))
- Change the methods of `Iter` that use a value more than once ([PR #8972](https://github.com/ponylang/ponyc/pull/8972))
- Replace `!` and `^` when a type alias has a capability ([PR #8972](https://github.com/ponylang/ponyc/pull/8972))
- Add `SendRequestQueued` to the results of `send_request()` in `http_client` ([PR #8863](https://github.com/ponylang/ponyc/pull/8863))
- Require a default argument in every member of a union for a partial application ([PR #8981](https://github.com/ponylang/ponyc/pull/8981))
- Require matching default arguments in subtypes ([PR #8893](https://github.com/ponylang/ponyc/pull/8893))
- Check every member's default argument when a call on a union or an intersection omits one ([PR #8893](https://github.com/ponylang/ponyc/pull/8893))
- Check the default arguments that can run in `_final` and `\noalloc\` methods ([PR #8893](https://github.com/ponylang/ponyc/pull/8893))
- Change how `pony_compiler` represents an argument that a call leaves out ([PR #8893](https://github.com/ponylang/ponyc/pull/8893))
- Reject impossible matches of a union against an intersection pattern ([PR #8895](https://github.com/ponylang/ponyc/pull/8895))
- Report undecided match and trace checks when a capability-denying intersection member sits beside a stopped member ([PR #8895](https://github.com/ponylang/ponyc/pull/8895))
- Alias the value of a `try`, `with`, or loop when other code runs before its use ([PR #8849](https://github.com/ponylang/ponyc/pull/8849))
- Change the result type of `Iter.last` to `A!` ([PR #8849](https://github.com/ponylang/ponyc/pull/8849))
- Reject calls that only compiled because of an unrelated array literal ([PR #8760](https://github.com/ponylang/ponyc/pull/8760))
- Reject inferred type arguments that depend on the order of types ([PR #8746](https://github.com/ponylang/ponyc/pull/8746))
- Reject calls on unions and intersections whose types can't be combined ([PR #8731](https://github.com/ponylang/ponyc/pull/8731))
- Report unneeded cases and casts on viewpoints of a type parameter with a union constraint ([PR #8684](https://github.com/ponylang/ponyc/pull/8684))
- Store more unions of tuples in place ([PR #8694](https://github.com/ponylang/ponyc/pull/8694))
- Reject `return` in a default argument of a lambda or an object literal's method ([PR #8649](https://github.com/ponylang/ponyc/pull/8649))
- Reject array literals and lambdas that relied on a type expected elsewhere ([PR #8639](https://github.com/ponylang/ponyc/pull/8639))
- Don't count a primitive's case as exhaustive when its `eq` doesn't take the primitive ([PR #8619](https://github.com/ponylang/ponyc/pull/8619))
- Give an error when `ponyc` can't decide whether a case matches ([PR #8619](https://github.com/ponylang/ponyc/pull/8619))
- Require a `?` on calls to a partial constructor through a type parameter ([PR #8309](https://github.com/ponylang/ponyc/pull/8309))
- Change how `ponyc` reports errors for consumed fields ([PR #8270](https://github.com/ponylang/ponyc/pull/8270))
- Require a constructable constraint to call a bare method on a type parameter ([PR #8275](https://github.com/ponylang/ponyc/pull/8275))
- Require a concrete type or a constructable constraint to take the address of a bare method on a type ([PR #8273](https://github.com/ponylang/ponyc/pull/8273))
- Restrict intersection types to traits and interfaces with the same capability ([PR #8226](https://github.com/ponylang/ponyc/pull/8226))
- Require a constructable constraint to call a constructor on a type parameter ([PR #8215](https://github.com/ponylang/ponyc/pull/8215))
- Require methods to agree on whether a type parameter needs a concrete type argument ([PR #8215](https://github.com/ponylang/ponyc/pull/8215))
- Restrict the arguments that a `Pointer[None]` parameter of a bare function or bare lambda accepts ([PR #8190](https://github.com/ponylang/ponyc/pull/8190))
- Change how `ponyc` reports consumed variables ([PR #8181](https://github.com/ponylang/ponyc/pull/8181))
- Untyped locals bound to a read through a consumed `iso` or `trn` get the read's capability in generic code ([PR #8155](https://github.com/ponylang/ponyc/pull/8155))
- Reject a use of a local after the compiler consumes it automatically ([PR #8143](https://github.com/ponylang/ponyc/pull/8143))
- `Directory` methods clean paths by text on Linux and the BSDs ([PR #8132](https://github.com/ponylang/ponyc/pull/8132))
- Reject code that can't run after an exhaustive `match` whose cases all jump away ([PR #8120](https://github.com/ponylang/ponyc/pull/8120))
- Reject a constructor call through an unassigned variable whose type is a type parameter ([PR #8077](https://github.com/ponylang/ponyc/pull/8077))
- Change how `ponyc` compares `iftype` method specialization guards ([PR #7906](https://github.com/ponylang/ponyc/pull/7906))
- Some programs that infer a type from a `.>` chain on an `iso^` or `trn^` receiver now fail to compile or behave differently ([PR #7993](https://github.com/ponylang/ponyc/pull/7993))
- Evaluate infix binary operators left to right ([PR #7791](https://github.com/ponylang/ponyc/pull/7791))
- Restrict short-circuiting `and` and `or` to static `Bool` infix expressions ([PR #7791](https://github.com/ponylang/ponyc/pull/7791))
- Alias infix binary operator receivers before evaluating the right operand ([PR #7791](https://github.com/ponylang/ponyc/pull/7791))
- A tuple of unions is no longer a subtype of the union of its combinations ([PR #7774](https://github.com/ponylang/ponyc/pull/7774))
- Remove the actor argument from asio event creation ([PR #7780](https://github.com/ponylang/ponyc/pull/7780))
- Require one signature for an actor's `_event_notify` ([PR #7780](https://github.com/ponylang/ponyc/pull/7780))
- Run the field initialisers of an object literal that is an actor in the new actor ([PR #7751](https://github.com/ponylang/ponyc/pull/7751))
- Report code that handles the `None` a `repeat` loop without `else` can't produce ([PR #7701](https://github.com/ponylang/ponyc/pull/7701))
- Report unneeded `else` clauses, cases and casts on classes that are an interface through the types they list after `is` ([PR #7696](https://github.com/ponylang/ponyc/pull/7696))
- Change what constructors written in object literals that are actors or primitives return ([PR #7666](https://github.com/ponylang/ponyc/pull/7666))
- Check each tuple element against an empty interface's capability ([PR #7662](https://github.com/ponylang/ponyc/pull/7662))
- Report unreachable code after a `with` block, a `for` loop or a parenthesized sequence that always jumps away ([PR #7664](https://github.com/ponylang/ponyc/pull/7664))
- Restrict what a class's `_final` can do with `this` ([PR #7530](https://github.com/ponylang/ponyc/pull/7530))
- `File` no longer writes queued data or syncs when it is garbage collected ([PR #7530](https://github.com/ponylang/ponyc/pull/7530))
- A match on an intersection-typed value can now be exhaustive ([PR #7356](https://github.com/ponylang/ponyc/pull/7356))
- Some programs that rely on an `iftype` condition after the `iftype` no longer compile or behave differently ([PR #7329](https://github.com/ponylang/ponyc/pull/7329))
- `--features=-cx16` now turns cx16 off on x86-64 ([PR #7225](https://github.com/ponylang/ponyc/pull/7225))
- Make a single capability on a type alias replace the alias's viewpoint in generic code ([PR #7145](https://github.com/ponylang/ponyc/pull/7145))
- Check generic code against every capability a type parameter's value can have ([PR #7122](https://github.com/ponylang/ponyc/pull/7122))
- Make a local in an object literal's field initialiser or a lambda's capture value visible only there ([PR #7029](https://github.com/ponylang/ponyc/pull/7029))
- Directory.remove resolves its target by the text of the path ([PR #6917](https://github.com/ponylang/ponyc/pull/6917))
- FilePath.remove and Directory.remove stop 128 levels down ([PR #6917](https://github.com/ponylang/ponyc/pull/6917))
- Generalize Count and VariableSize length type parameter ([PR #6632](https://github.com/ponylang/ponyc/pull/6632))
- PonyTest regression database encoding has changed ([PR #6530](https://github.com/ponylang/ponyc/pull/6530))
- MultipartFormData uses WHATWG percent-encoding; file() is now partial ([PR #6523](https://github.com/ponylang/ponyc/pull/6523))
- `Generators.utf32_codepoint_string` now rejects values above 0x10FFFF ([PR #6533](https://github.com/ponylang/ponyc/pull/6533))
- Rename `ponyint_futimesat` to `ponyint_utimensat` ([PR #6499](https://github.com/ponylang/ponyc/pull/6499))
- cli `CommandSpec` now requires command names to start with a letter ([PR #6594](https://github.com/ponylang/ponyc/pull/6594))
- cli `OptionSpec` and `ArgSpec` constructors are now partial ([PR #6613](https://github.com/ponylang/ponyc/pull/6613))
- Reject dot segments in URIBuilder.append_path_segment ([PR #6579](https://github.com/ponylang/ponyc/pull/6579))
- Remove unused `separator` parameter from `Path.split` ([PR #6600](https://github.com/ponylang/ponyc/pull/6600))
- cli integer options and args now accept only decimal digits ([PR #6611](https://github.com/ponylang/ponyc/pull/6611))
- NormalizeIRI and IRIEquivalent now reject illegal literal non-ASCII characters ([PR #6622](https://github.com/ponylang/ponyc/pull/6622))
- cli float options and args now accept only decimal notation ([PR #6627](https://github.com/ponylang/ponyc/pull/6627))
- cli bool options and args now accept only lowercase true and false ([PR #6645](https://github.com/ponylang/ponyc/pull/6645))
- Release ponyc's memory before linking ([PR #6749](https://github.com/ponylang/ponyc/pull/6749))
- Calls on `this` in a trait's default methods use the trait's declared types ([PR #6751](https://github.com/ponylang/ponyc/pull/6751))
- Reject a trait's default `_final` that calls a sending method through a local, `if`, or tuple holding `this` ([PR #6751](https://github.com/ponylang/ponyc/pull/6751))
- A struct can no longer take a trait's default method that binds `this` to a local or partially applies a method on it ([PR #6751](https://github.com/ponylang/ponyc/pull/6751))
- Reject inheriting a default method from a trait provided with two sets of type arguments ([PR #6751](https://github.com/ponylang/ponyc/pull/6751))
- `use` aliases in a trait's file no longer leak into inheriting types' files ([PR #6751](https://github.com/ponylang/ponyc/pull/6751))
- Object literals and lambdas in trait methods that capture nothing are one type ([PR #6751](https://github.com/ponylang/ponyc/pull/6751))
- Compiler-generated names of anonymous classes can be numbered differently ([PR #6751](https://github.com/ponylang/ponyc/pull/6751))
- `__loc` default arguments filled in by calls in a trait's default method name the trait ([PR #6751](https://github.com/ponylang/ponyc/pull/6751))
- Tools show each trait default method once ([PR #6751](https://github.com/ponylang/ponyc/pull/6751))
- Numeric literals typed by a trait's type parameter are no longer range-checked for each type argument ([PR #6751](https://github.com/ponylang/ponyc/pull/6751))
- Child processes no longer get descriptors your program passes on ([PR #6870](https://github.com/ponylang/ponyc/pull/6870))
- Update to LLVM 23.1.7 ([PR #7083](https://github.com/ponylang/ponyc/pull/7083))
- Build LLVM from a source archive ([PR #7106](https://github.com/ponylang/ponyc/pull/7106))
- Reject out-of-range runtime options set through RuntimeOptions ([PR #7183](https://github.com/ponylang/ponyc/pull/7183))
- Reject type parameters that shadow visible types by case or when unused ([PR #7290](https://github.com/ponylang/ponyc/pull/7290))
- Reject primitives that clash with synthesized eq or ne ([PR #7293](https://github.com/ponylang/ponyc/pull/7293))
- Align object literal field initialiser and lambda capture scoping with classes ([PR #7373](https://github.com/ponylang/ponyc/pull/7373))
- Fix the recursive type alias check ([PR #7451](https://github.com/ponylang/ponyc/pull/7451))
- Combine a bare `!` or `^` on a type alias with the modifier in its body ([PR #7498](https://github.com/ponylang/ponyc/pull/7498))
- Stop StartProcess children from inheriting the runtime's signal handling ([PR #7463](https://github.com/ponylang/ponyc/pull/7463))
- Fix subtype checks that rejected recursive intersections ([PR #7552](https://github.com/ponylang/ponyc/pull/7552))
- Fix calling a primitive's `_init` through a trait ([PR #7566](https://github.com/ponylang/ponyc/pull/7566))
- Require an exact capability for a concrete capability constraint ([PR #7571](https://github.com/ponylang/ponyc/pull/7571))
- Require an exact capability from a viewpoint type argument ([PR #7574](https://github.com/ponylang/ponyc/pull/7574))
- Remove unsafe `Array.unchop` and `String.unchop` ([PR #7591](https://github.com/ponylang/ponyc/pull/7591))
- Remove unchecked pointer offsets ([PR #7594](https://github.com/ponylang/ponyc/pull/7594))
- Pass the read buffer to net backend receive methods ([PR #7618](https://github.com/ponylang/ponyc/pull/7618))
- Reject partial bare functions, bare lambdas, bare lambda types, and `addressof` of a partial method ([PR #7693](https://github.com/ponylang/ponyc/pull/7693))
- Reject a default argument that can raise an error ([PR #7700](https://github.com/ponylang/ponyc/pull/7700))
- End a local declared in a sub-expression where that sub-expression ends ([PR #7725](https://github.com/ponylang/ponyc/pull/7725))
- Evaluate `with` initialisers left to right ([PR #7765](https://github.com/ponylang/ponyc/pull/7765))
- Reject non-sendable parameters in iso, trn, and val struct constructors ([PR #7766](https://github.com/ponylang/ponyc/pull/7766))
- Check tuple assignment targets left to right ([PR #7773](https://github.com/ponylang/ponyc/pull/7773))
- Reject local assignment and conflicting constructor calls in an initialiser ([PR #7827](https://github.com/ponylang/ponyc/pull/7827))
- Require an auth to make a `net` backend ([PR #8003](https://github.com/ponylang/ponyc/pull/8003))
- Tracing a boxed tuple from C is no longer guaranteed to trace its elements ([PR #8087](https://github.com/ponylang/ponyc/pull/8087))
- Require an unguarded declaration in a trait or interface with `iftype` specializations ([PR #8074](https://github.com/ponylang/ponyc/pull/8074))
- Create new files with mode 0666 before the umask on every platform ([PR #8189](https://github.com/ponylang/ponyc/pull/8189))
- Require a constructor when a program uses a type as a value ([PR #8224](https://github.com/ponylang/ponyc/pull/8224))
- Require inherited method annotations to agree ([PR #8241](https://github.com/ponylang/ponyc/pull/8241))
- Require the same signature when a bare lambda is used as a bare lambda type ([PR #8262](https://github.com/ponylang/ponyc/pull/8262))
- Reject conflicting `iftype` specializations from two provided types ([PR #8260](https://github.com/ponylang/ponyc/pull/8260))
- Check constant shift counts the same way on every platform ([PR #8331](https://github.com/ponylang/ponyc/pull/8331))
- Reject two packages with the same C names ([PR #8349](https://github.com/ponylang/ponyc/pull/8349))
- Make an `else` that a `repeat` loop can never run an error ([PR #8395](https://github.com/ponylang/ponyc/pull/8395))
- Check a trait's default `_final` in the trait ([PR #8420](https://github.com/ponylang/ponyc/pull/8420))
- Reject more uses of expressions that have no value ([PR #8461](https://github.com/ponylang/ponyc/pull/8461))
- Report a `None` that can't be reached ([PR #8480](https://github.com/ponylang/ponyc/pull/8480))
- Require an `iftype` specialization to use the default method's parameter names ([PR #8496](https://github.com/ponylang/ponyc/pull/8496))
- Report more partial functions that can't raise an error ([PR #8522](https://github.com/ponylang/ponyc/pull/8522))
- Reject `consume this` in constructors ([PR #8524](https://github.com/ponylang/ponyc/pull/8524))
- Reject tuples after `...` in FFI calls ([PR #8534](https://github.com/ponylang/ponyc/pull/8534))
- Reject `iso` and `trn` values in `with` blocks ([PR #8523](https://github.com/ponylang/ponyc/pull/8523))
- Compile C shims with more of the platform's defaults ([PR #8541](https://github.com/ponylang/ponyc/pull/8541))
- Give each package its own C headers for `\c_api\` types ([PR #8574](https://github.com/ponylang/ponyc/pull/8574))
- Report an error when a C function has the same name as a `\c_api\` method ([PR #8585](https://github.com/ponylang/ponyc/pull/8585))
- Stop exporting `\c_api\` methods that Pony can't call, and fix `this` in C calls to primitives ([PR #8620](https://github.com/ponylang/ponyc/pull/8620))
- Make the C header for `\c_api\` types match the compiled functions ([PR #8638](https://github.com/ponylang/ponyc/pull/8638))
- Remove `AST.source`, `AST.module_data`, `SymStatus` and `SymStati` from `pony_compiler` ([PR #8663](https://github.com/ponylang/ponyc/pull/8663))
- Reject `\c_api\` methods with a 128-bit integer where C has no matching type ([PR #8667](https://github.com/ponylang/ponyc/pull/8667))
- Rename the completeness pass to flow ([PR #8650](https://github.com/ponylang/ponyc/pull/8650))
- Use one capability for `this` when calling a method on a union ([PR #8726](https://github.com/ponylang/ponyc/pull/8726))
- Reject calls on an intersection with different kinds of methods ([PR #8764](https://github.com/ponylang/ponyc/pull/8764))
- Require type arguments to have the same capabilities ([PR #8800](https://github.com/ponylang/ponyc/pull/8800))
- Alias non-last tuple elements so earlier elements cannot mutate a `val` ([PR #8833](https://github.com/ponylang/ponyc/pull/8833))
- Reject tuples as FFI arguments in generic code ([PR #8857](https://github.com/ponylang/ponyc/pull/8857))
- Use the methods of all members for a call on a union or an intersection ([PR #8860](https://github.com/ponylang/ponyc/pull/8860))
- Reject more patterns that can never match in generic code ([PR #8992](https://github.com/ponylang/ponyc/pull/8992))
- Require a method of your own if you inherit it both with and without a body ([PR #8995](https://github.com/ponylang/ponyc/pull/8995))
- Report an error when `ponyc` can't decide which tuple of a union a bare lambda belongs to ([PR #9036](https://github.com/ponylang/ponyc/pull/9036))
- Reject a call if a part of its result isn't valid ([PR #9077](https://github.com/ponylang/ponyc/pull/9077))
- Require a type parameter used as a viewpoint to be one concrete type ([PR #9096](https://github.com/ponylang/ponyc/pull/9096))
- Require one inferred element type to recover an array literal automatically ([PR #9105](https://github.com/ponylang/ponyc/pull/9105))
- Give an argument on a union a type that all members take ([PR #9127](https://github.com/ponylang/ponyc/pull/9127))
- Change which generic code can read through a consumed `iso` or `trn` ([PR #9110](https://github.com/ponylang/ponyc/pull/9110))
- Join tuples that are subtypes of each other in a union ([PR #9177](https://github.com/ponylang/ponyc/pull/9177))
- Accept more programs with a union inside an `&` in a constraint ([PR #9221](https://github.com/ponylang/ponyc/pull/9221))
- Don't merge generic lambda types that need different type arguments ([PR #9255](https://github.com/ponylang/ponyc/pull/9255))
- Reject a capability on a type parameter when ponyc can't tell what its constraint allows ([PR #9258](https://github.com/ponylang/ponyc/pull/9258))
- Apply a capability on a type alias to the elements of the tuples in it ([PR #9260](https://github.com/ponylang/ponyc/pull/9260))
- Check a `break` value with the type it has outside of the `iftype` it leaves ([PR #9303](https://github.com/ponylang/ponyc/pull/9303))
- Fix numeric literal types in a tuple depending on the order of its elements ([PR #9340](https://github.com/ponylang/ponyc/pull/9340))
- Reject tuples in more `iftype` branches of FFI arguments ([PR #9307](https://github.com/ponylang/ponyc/pull/9307))
- Reject a bare lambda where a `Pointer[None]` is expected ([PR #9371](https://github.com/ponylang/ponyc/pull/9371))
- Use all other branches of an `iftype` to find the type of a number literal ([PR #9364](https://github.com/ponylang/ponyc/pull/9364))
- Report an error if a number literal could have a type that `ponyc` can't check ([PR #9372](https://github.com/ponylang/ponyc/pull/9372))
- Accept overrides and interface matches that fit an intersection constraint as a whole ([PR #9299](https://github.com/ponylang/ponyc/pull/9299))
- Report an error if `ponyc` can't tell what a type argument is ([PR #9422](https://github.com/ponylang/ponyc/pull/9422))
- Stop preferring exact parameter count when inferring lambda types from unions ([PR #9450](https://github.com/ponylang/ponyc/pull/9450))
- Reject inherited methods that disagree on whether a type parameter is constructable ([PR #9455](https://github.com/ponylang/ponyc/pull/9455))
- Reject a union of one type with itself as the receiver of a constructor or a function ([PR #9472](https://github.com/ponylang/ponyc/pull/9472))
- Check each branch of an `iftype` argument in a call on an `iso` ([PR #9505](https://github.com/ponylang/ponyc/pull/9505))
- Make `_final`, `\noalloc\`, and consumed-field receiver checks order-independent and enforce a 1024-combination limit ([PR #9517](https://github.com/ponylang/ponyc/pull/9517))
- Check each branch of an `iftype` in a write to a field of an `iso` or `trn` ([PR #9508](https://github.com/ponylang/ponyc/pull/9508))
- Enforce constructability in `\noalloc\` checks and reject indeterminate `iftype` specialization guards ([PR #9522](https://github.com/ponylang/ponyc/pull/9522))
- Reject constructor calls on non-concrete receivers in `\noalloc\` methods before code generation ([PR #9537](https://github.com/ponylang/ponyc/pull/9537))
- Use box for this when calling a fun box method on a non-ephemeral trn ([PR #9577](https://github.com/ponylang/ponyc/pull/9577))
- Reject matching empty interfaces against unconstrained or bare capability-set type parameters that can be unsafe tuples ([PR #9547](https://github.com/ponylang/ponyc/pull/9547))
- Change how `ListNode` and `Iter` take an optional value ([PR #9625](https://github.com/ponylang/ponyc/pull/9625))
- Give an error when `ponyc` can't decide whether to remove a `this->` ([PR #9674](https://github.com/ponylang/ponyc/pull/9674))
- Require custom pony-doc backends to implement `capabilities` ([PR #9703](https://github.com/ponylang/ponyc/pull/9703))
- Use both `apply` and `values` of an interface to infer an array literal's type ([PR #9779](https://github.com/ponylang/ponyc/pull/9779))
- Reject calls on an intersection if viewpoints leave no single type for the result ([PR #9781](https://github.com/ponylang/ponyc/pull/9781))
- Infer a lambda's types only from types that the lambda can have ([PR #9782](https://github.com/ponylang/ponyc/pull/9782))
- Give a number literal its type from each of the other branches ([PR #9794](https://github.com/ponylang/ponyc/pull/9794))
- Report an error if `ponyc` can't tell whether an `iso` or a `trn` can use a method ([PR #9823](https://github.com/ponylang/ponyc/pull/9823))
- Change what a viewpoint of a viewpoint does to a tuple ([PR #9813](https://github.com/ponylang/ponyc/pull/9813))
- Report an error if `ponyc` can't tell whether tuples in a union are equivalent ([PR #9866](https://github.com/ponylang/ponyc/pull/9866))
- Reject a recursive type alias that contains itself inside an intersection type ([PR #9874](https://github.com/ponylang/ponyc/pull/9874))

## [0.78.2] - 2026-11-12

### Fixed

- Fix building on 32-bit ([PR #6416](https://github.com/ponylang/ponyc/pull/6416))
- Fix PosixDate on 32-bit ([PR #6418](https://github.com/ponylang/ponyc/pull/6418))
- Fix short-circuit `and`/`or` dropping side effects when left operand is a compile-time constant ([PR #6424](https://github.com/ponylang/ponyc/pull/6424))
- Fix F64.min() and F64.max() on ARM32 ([PR #6421](https://github.com/ponylang/ponyc/pull/6421))
- Fix incorrect constant folding of I128 division and shift operations ([PR #6425](https://github.com/ponylang/ponyc/pull/6425))
- Fix `ponyc -r=ir` writing builtin's IR over the program's IR ([PR #6432](https://github.com/ponylang/ponyc/pull/6432))
- Fix user package named `main` colliding with program module at link ([PR #6434](https://github.com/ponylang/ponyc/pull/6434))
- Fix time functions truncating to 32 bits on 32-bit musl Linux ([PR #6444](https://github.com/ponylang/ponyc/pull/6444))
- Fix floating-point arithmetic giving wrong results on 32-bit x86 without SSE2 ([PR #6454](https://github.com/ponylang/ponyc/pull/6454))
- Fix link failure on x86-64 when passing `--features=-cx16` ([PR #6461](https://github.com/ponylang/ponyc/pull/6461))
- Fix misaligned loads and stores in Array[U8] multi-byte accessors ([PR #6464](https://github.com/ponylang/ponyc/pull/6464))
- Fix integer overflow in Array[U8] multi-byte bounds checks ([PR #6472](https://github.com/ponylang/ponyc/pull/6472))
- Report an error for malformed `--features` and invalid `--cpu` values ([PR #6475](https://github.com/ponylang/ponyc/pull/6475))
- Fix integer overflow in Array.copy_from and Array.copy_to bounds arithmetic ([PR #6481](https://github.com/ponylang/ponyc/pull/6481))
- Fix crashes when disabling required x86-64 CPU features ([PR #6482](https://github.com/ponylang/ponyc/pull/6482))
- Fix integer overflow in Array.concat and Array.append bounds arithmetic ([PR #6484](https://github.com/ponylang/ponyc/pull/6484))
- Report fileless compiler errors without invalid diagnostic URIs ([PR #6488](https://github.com/ponylang/ponyc/pull/6488))
- Preserve runtime tracing across thread startup and category changes ([PR #6491](https://github.com/ponylang/ponyc/pull/6491))

### Added

- Add i386 (32-bit x86) support to the embedded LLD linker ([PR #6417](https://github.com/ponylang/ponyc/pull/6417))
- Add NixOS linking support ([PR #6457](https://github.com/ponylang/ponyc/pull/6457))

## [0.78.1] - 2026-11-07

### Fixed

- Fix crash during shutdown with runtime tracing enabled ([PR #6415](https://github.com/ponylang/ponyc/pull/6415))

## [0.78.0] - 2026-11-06

### Fixed

- Improve missing declarations in match captures error ([PR #6169](https://github.com/ponylang/ponyc/pull/6169))
- Switch focus of pony-lsp from workspaces to modules ([PR #5787](https://github.com/ponylang/ponyc/pull/5787))

### Added

- Add byte_order standard library package ([PR #6290](https://github.com/ponylang/ponyc/pull/6290))
- Add binary_codec package ([PR #6284](https://github.com/ponylang/ponyc/pull/6284))
- Add \noalloc\ annotation for methods ([PR #6309](https://github.com/ponylang/ponyc/pull/6309))

### Changed

- Change Stringable.string() to return String val instead of String iso^ ([PR #6308](https://github.com/ponylang/ponyc/pull/6308))
- Change Iter.step_by to yield the first element instead of skipping it ([PR #6410](https://github.com/ponylang/ponyc/pull/6410))
- Improve error message when a variable's capability changes inside a recover block ([PR #6411](https://github.com/ponylang/ponyc/pull/6411))
- Redesign Range API ([PR #6291](https://github.com/ponylang/ponyc/pull/6291))

## [0.77.2] - 2026-10-28

### Fixed

- Fix runtime bitcode not benefiting from target-specific optimisations ([PR #6362](https://github.com/ponylang/ponyc/pull/6362))
- Fix URI.string() producing ambiguous serializations ([PR #6369](https://github.com/ponylang/ponyc/pull/6369))
- Fix compiler crash on unterminated escape sequence at end of file ([PR #6370](https://github.com/ponylang/ponyc/pull/6370))
- Fix F64.f32() and U128.f32() returning inf for values that round to F32.max_value() ([PR #6374](https://github.com/ponylang/ponyc/pull/6374))
- Fix U128 to F32 conversion returning infinity for values near F32.max_value() ([PR #6377](https://github.com/ponylang/ponyc/pull/6377))
- Fix collections.List stack overflow on large lists in debug builds ([PR #6380](https://github.com/ponylang/ponyc/pull/6380))
- Fix Iter.step_by producing errors on short remainders ([PR #6378](https://github.com/ponylang/ponyc/pull/6378))
- Fix String.f64 and String.f32 rejecting subnormal numbers ([PR #6381](https://github.com/ponylang/ponyc/pull/6381))
- Fix JSONParser reading 19-digit integers as F64 ([PR #6383](https://github.com/ponylang/ponyc/pull/6383))
- Fix PosixDate returning wrong fields for very large seconds values ([PR #6384](https://github.com/ponylang/ponyc/pull/6384))
- Fix error message for out-of-range unicode escape printing rest of source file ([PR #6385](https://github.com/ponylang/ponyc/pull/6385))
- Fix triple-quoted string dropping whitespace-only lines shorter than the indentation ([PR #6386](https://github.com/ponylang/ponyc/pull/6386))
- Fix Format.float ignoring PrefixSign and PrefixSpace ([PR #6387](https://github.com/ponylang/ponyc/pull/6387))
- Fix Base64.decode accepting arbitrary bytes after padding ([PR #6388](https://github.com/ponylang/ponyc/pull/6388))
- Fix Flags.apply returning true for a multi-bit flag when only some of its bits are set ([PR #6389](https://github.com/ponylang/ponyc/pull/6389))
- Fix pony-lint blank-lines rule false positive on one-liner entities after multi-line entities ([PR #6389](https://github.com/ponylang/ponyc/pull/6389))
- Fix triple-quoted string preserving \r from CRLF line endings ([PR #6391](https://github.com/ponylang/ponyc/pull/6391))
- Fix repeated overflow errors for long numeric literals ([PR #6392](https://github.com/ponylang/ponyc/pull/6392))
- Fix warnings about unrecognized CPU features on native builds ([PR #6404](https://github.com/ponylang/ponyc/pull/6404))

### Added

- Add runtime lifecycle tracing events ([PR #6368](https://github.com/ponylang/ponyc/pull/6368))
- Add actor scheduling tracing events ([PR #6376](https://github.com/ponylang/ponyc/pull/6376))
- Add scheduler work-stealing tracing events ([PR #6393](https://github.com/ponylang/ponyc/pull/6393))
- Add per-actor batch size change tracing event ([PR #6395](https://github.com/ponylang/ponyc/pull/6395))
- Add per-actor GC threshold change tracing event ([PR #6396](https://github.com/ponylang/ponyc/pull/6396))
- Add runtime tracing toggle API ([PR #6403](https://github.com/ponylang/ponyc/pull/6403))

### Changed

- Compile runtime bitcode with widest CPU features ([PR #6362](https://github.com/ponylang/ponyc/pull/6362))
- Remove `--ponytracingforceactortracing` ([PR #6403](https://github.com/ponylang/ponyc/pull/6403))
- Remove orphaned ASIO thread tracing call ([PR #6403](https://github.com/ponylang/ponyc/pull/6403))

## [0.77.1] - 2026-10-22

### Fixed

- Fix Base64.encode_url emitting NUL bytes instead of stripping padding ([PR #6313](https://github.com/ponylang/ponyc/pull/6313))
- Fix String.find and contains matching past the end of the string ([PR #6314](https://github.com/ponylang/ponyc/pull/6314))
- Fix Format.float with FormatFix truncating output longer than 30 characters ([PR #6315](https://github.com/ponylang/ponyc/pull/6315))
- Fix Sort stack overflow on degenerate inputs ([PR #6316](https://github.com/ponylang/ponyc/pull/6316))
- Fix Base64.decode returning extra bytes for unpadded input with non-zero trailing bits ([PR #6317](https://github.com/ponylang/ponyc/pull/6317))
- Fix JSONParser.parse accepting trailing incomplete tokens ([PR #6318](https://github.com/ponylang/ponyc/pull/6318))
- Fix Format.int with FormatUTF32 printing decimal digits for U8, U16, I8, and I16 ([PR #6319](https://github.com/ponylang/ponyc/pull/6319))
- Fix Format.int producing invalid UTF-8 with multi-byte fill characters ([PR #6320](https://github.com/ponylang/ponyc/pull/6320))
- Fix Format.apply not applying prec for strings ([PR #6322](https://github.com/ponylang/ponyc/pull/6322))
- Fix NormalizeURI host lowercasing order for percent-encoded characters ([PR #6323](https://github.com/ponylang/ponyc/pull/6323))
- Fix IRegexpCompiler.parse rejecting literal ^ ([PR #6324](https://github.com/ponylang/ponyc/pull/6324))
- Fix IsPrime returning wrong results for primes near the type maximum ([PR #6325](https://github.com/ponylang/ponyc/pull/6325))
- Fix List.rvalues() and List.rnodes() yielding only the first element ([PR #6326](https://github.com/ponylang/ponyc/pull/6326))
- Fix signed mod producing wrong results when divisor is min_value ([PR #6328](https://github.com/ponylang/ponyc/pull/6328))
- Fix URITemplate.expand not percent-encoding non-ASCII literal characters ([PR #6330](https://github.com/ponylang/ponyc/pull/6330))
- Fix HashMap.insert_if_absent returning wrong value when insertion triggers resize ([PR #6329](https://github.com/ponylang/ponyc/pull/6329))
- Fix _FormatInt allocation hint overflow when prec defaults to -1 ([PR #6331](https://github.com/ponylang/ponyc/pull/6331))
- Fix Iter.dedup() and Iter.unique() returning has_next() = true when exhausted ([PR #6333](https://github.com/ponylang/ponyc/pull/6333))
- Fix help for nested CLI subcommands ([PR #6337](https://github.com/ponylang/ponyc/pull/6337))
- Fix Iter.take_while() returning rejected elements after has_next() returns false ([PR #6338](https://github.com/ponylang/ponyc/pull/6338))
- Fix Format.float ignoring align and fill parameters ([PR #6341](https://github.com/ponylang/ponyc/pull/6341))
- Fix float-to-integer saturation at the representability boundary ([PR #6332](https://github.com/ponylang/ponyc/pull/6332))
- Fix JSONPathParser rejecting whitespace between segments ([PR #6344](https://github.com/ponylang/ponyc/pull/6344))
- Fix GreatestCommonDivisor returning negative values for signed inputs ([PR #6345](https://github.com/ponylang/ponyc/pull/6345))
- Fix JSONPathParser accepting integers RFC 9535 does not allow ([PR #6347](https://github.com/ponylang/ponyc/pull/6347))
- Fix URITemplate prefix modifier splitting pct-encoded triplets under reserved expansion ([PR #6346](https://github.com/ponylang/ponyc/pull/6346))
- Fix Base64.encode_pem and Base64.encode_mime producing trailing empty lines ([PR #6342](https://github.com/ponylang/ponyc/pull/6342))
- Fix Iter.maybe, dedup, and take_while dropping None elements ([PR #6343](https://github.com/ponylang/ponyc/pull/6343))
- Fix String.utf32 decoding UTF-8-encoded surrogates instead of rejecting them ([PR #6348](https://github.com/ponylang/ponyc/pull/6348))
- Fix CommandParser rejecting negative number positional arguments ([PR #6352](https://github.com/ponylang/ponyc/pull/6352))
- Fix JSONPathParser accepting invalid string literals ([PR #6353](https://github.com/ponylang/ponyc/pull/6353))
- Fix Iter.cycle() reporting has_next() = true on an empty source iterator ([PR #6351](https://github.com/ponylang/ponyc/pull/6351))
- Fix ParseURI accepting hosts containing ':' ([PR #6354](https://github.com/ponylang/ponyc/pull/6354))
- Fix CommandParser accepting malformed short option tokens ([PR #6355](https://github.com/ponylang/ponyc/pull/6355))
- Fix PosixDate.format raising on valid formats whose output is 8192 bytes or longer ([PR #6356](https://github.com/ponylang/ponyc/pull/6356))
- Fix URITemplateParse accepting prefix lengths with leading zeros ([PR #6357](https://github.com/ponylang/ponyc/pull/6357))
- Fix ParseURI accepting malformed IPv6 literals ([PR #6358](https://github.com/ponylang/ponyc/pull/6358))
- Fix IRegexpCompiler.parse crashing on deeply nested group patterns ([PR #6363](https://github.com/ponylang/ponyc/pull/6363))
- Fix JSONPath stack overflow on deeply nested queries ([PR #6365](https://github.com/ponylang/ponyc/pull/6365))

### Added

- Add GNU Info backend to pony-doc ([PR #6310](https://github.com/ponylang/ponyc/pull/6310))

## [0.77.0] - 2026-10-17

### Fixed

- Fix iftype specialization on method-level type parameters ([PR #6292](https://github.com/ponylang/ponyc/pull/6292))
- Fix match without else in trait default method always taking the first arm ([PR #6297](https://github.com/ponylang/ponyc/pull/6297))
- Fix subtype checking for intersections that collectively satisfy an interface ([PR #6304](https://github.com/ponylang/ponyc/pull/6304))
- Detect locals and parameters that shadow inherited methods ([PR #6305](https://github.com/ponylang/ponyc/pull/6305))

### Changed

- Use forward slash as the path separator on all platforms ([PR #6276](https://github.com/ponylang/ponyc/pull/6276))
- Remove Path.from_slash and Path.to_slash ([PR #6276](https://github.com/ponylang/ponyc/pull/6276))
- Use forward slash as the path separator on all platforms ([PR #6276](https://github.com/ponylang/ponyc/pull/6276))
- Remove the classic pool allocator ([PR #6301](https://github.com/ponylang/ponyc/pull/6301))
- Locals and parameters that shadow inherited methods are now a compile error ([PR #6305](https://github.com/ponylang/ponyc/pull/6305))

## [0.76.0] - 2026-10-14

### Fixed

- Fix release build link failure when building with GCC ([PR #6277](https://github.com/ponylang/ponyc/pull/6277))
- Fix I128 constant division by -1 producing wrong result ([PR #6282](https://github.com/ponylang/ponyc/pull/6282))
- Fix backpressure muting cascade ([PR #6285](https://github.com/ponylang/ponyc/pull/6285))

### Changed

- Use forward slash as the path separator on all platforms ([PR #6276](https://github.com/ponylang/ponyc/pull/6276))
- Remove Path.from_slash and Path.to_slash ([PR #6276](https://github.com/ponylang/ponyc/pull/6276))
- Split Seq into ReadSeq, Seq, and ResizableSeq ([PR #6275](https://github.com/ponylang/ponyc/pull/6275))
- Remove compile-time error for constant integer division by zero ([PR #6280](https://github.com/ponylang/ponyc/pull/6280))

## [0.75.0] - 2026-10-11

### Fixed

- Fix getsockopt_u32 failing on platforms that return sub-4-byte socket options ([PR #6229](https://github.com/ponylang/ponyc/pull/6229))
- Fix wrong error codes for socket operations on Windows ([PR #6231](https://github.com/ponylang/ponyc/pull/6231))
- Fix socket option calls failing with WSAEINVAL on Windows ([PR #6236](https://github.com/ponylang/ponyc/pull/6236))
- Fix subtype cache doing unnecessary work on every subtype check ([PR #6243](https://github.com/ponylang/ponyc/pull/6243))
- Speed up the reach pass with method-name pre-filtering ([PR #6247](https://github.com/ponylang/ponyc/pull/6247))
- Fix compilation failure when LLVM detects a CPU name invalid for the target ([PR #6252](https://github.com/ponylang/ponyc/pull/6252))
- Fix --thin-lto crash ([PR #6261](https://github.com/ponylang/ponyc/pull/6261))
- Fix linking Pony programs on openSUSE Tumbleweed ([PR #6266](https://github.com/ponylang/ponyc/pull/6266))

### Added

- Add guarded devirtualization for multi-subtype interface dispatch ([PR #6217](https://github.com/ponylang/ponyc/pull/6217))
- Add multi-failure reporting to PonyCheck ([PR #6215](https://github.com/ponylang/ponyc/pull/6215))
- Add multicast convenience methods to UDPSocket ([PR #6220](https://github.com/ponylang/ponyc/pull/6220))
- Add \inline\, \inline(N)\, and \noinline\ annotations ([PR #6221](https://github.com/ponylang/ponyc/pull/6221))
- Add targeted testing to PonyCheck ([PR #6224](https://github.com/ponylang/ponyc/pull/6224))
- Add connected UDP mode ([PR #6227](https://github.com/ponylang/ponyc/pull/6227))
- Add iftype specialization for method overloading on type parameters ([PR #6222](https://github.com/ponylang/ponyc/pull/6222))
- Add darkmode toggle to pony-doc generated documentation ([PR #6239](https://github.com/ponylang/ponyc/pull/6239))
- Add pony-agent-server ([PR #6264](https://github.com/ponylang/ponyc/pull/6264))

### Changed

- Make HashFn.apply partial so callers can detect OpenSSL failure ([PR #6213](https://github.com/ponylang/ponyc/pull/6213))
- Collection clone methods return iso when element types are val ([PR #6237](https://github.com/ponylang/ponyc/pull/6237))
- Update to LLVM 23.1.3 ([PR #6270](https://github.com/ponylang/ponyc/pull/6270))

## [0.74.0] - 2026-09-30

### Fixed

- Fix ARM64 Windows LTO crash caused by MSVC miscompilation of LLVM ([PR #6189](https://github.com/ponylang/ponyc/pull/6189))
- Fix compiling with runtime tracing on the BSDs ([PR #6192](https://github.com/ponylang/ponyc/pull/6192))
- Fix compiling with runtime tracing on RISC-V ([PR #6194](https://github.com/ponylang/ponyc/pull/6194))
- Fix property test failures not triggering shrinking ([PR #6171](https://github.com/ponylang/ponyc/pull/6171))
- Fix type argument inference through intermediate traits ([PR #6202](https://github.com/ponylang/ponyc/pull/6202))
- Fix assert_no_error returning true on failure ([PR #6204](https://github.com/ponylang/ponyc/pull/6204))
- Fix classification percentages skewed by regression replay ([PR #6205](https://github.com/ponylang/ponyc/pull/6205))
- Fix malformed documentation for constructors with generic-typed default values ([PR #6210](https://github.com/ponylang/ponyc/pull/6210))
- Fix multiple for_all calls sharing first property's timeout ([PR #6211](https://github.com/ponylang/ponyc/pull/6211))

### Added

- Add pluggable test result reporting ([PR #6206](https://github.com/ponylang/ponyc/pull/6206))

### Changed

- Build vendored LLVM libraries with clang-cl on ARM64 Windows ([PR #6189](https://github.com/ponylang/ponyc/pull/6189))
- Merge property testing into PonyTest ([PR #6171](https://github.com/ponylang/ponyc/pull/6171))
- Update to LLVM 23.1.2 ([PR #6168](https://github.com/ponylang/ponyc/pull/6168))
- Reject runtime-reserved signals in HandleableSignalValidator ([PR #6188](https://github.com/ponylang/ponyc/pull/6188))
- Distinguish rejected commands from SUT failures in StatefulProperty.step() ([PR #6203](https://github.com/ponylang/ponyc/pull/6203))
- Make Randomness draw methods non-partial ([PR #6203](https://github.com/ponylang/ponyc/pull/6203))

## [0.73.0] - 2026-09-27

### Fixed

- Fix out-of-memory when compiling large programs on 32-bit platforms ([PR #6109](https://github.com/ponylang/ponyc/pull/6109))
- Fix debug info generation so release builds no longer need to strip DWARF data ([PR #6109](https://github.com/ponylang/ponyc/pull/6109))
- Bound PonyTest concurrent execution to scheduler thread count ([PR #6072](https://github.com/ponylang/ponyc/pull/6072))
- Fix cycle detector memory leak for mutually-referencing actors ([PR #6099](https://github.com/ponylang/ponyc/pull/6099))
- Fix out-of-memory crash on ILP32 Linux from address space fragmentation ([PR #6111](https://github.com/ponylang/ponyc/pull/6111))
- Fix unnecessary per-byte allocation in ToHexString ([PR #6119](https://github.com/ponylang/ponyc/pull/6119))
- ConstantTimeCompare now uses OpenSSL's CRYPTO_memcmp ([PR #6120](https://github.com/ponylang/ponyc/pull/6120))
- Fix Reader crash when appending empty data ([PR #5945](https://github.com/ponylang/ponyc/pull/5945))
- Improve error message when writing to a field in an immutable method ([PR #6123](https://github.com/ponylang/ponyc/pull/6123))
- Fix error message for nested field writes in immutable methods ([PR #6125](https://github.com/ponylang/ponyc/pull/6125))
- Fix File losing data on large writes ([PR #6124](https://github.com/ponylang/ponyc/pull/6124))
- Improve error messages for method lookup on anonymous types ([PR #6127](https://github.com/ponylang/ponyc/pull/6127))
- Fix runtime bitcode performance ([PR #6133](https://github.com/ponylang/ponyc/pull/6133))
- Inline `pony_alloc` and `pony_alloc_small` calls that HeapToStack does not promote ([PR #6133](https://github.com/ponylang/ponyc/pull/6133))
- Export PONY_API symbols on ELF platforms when runtime bitcode is merged ([PR #6146](https://github.com/ponylang/ponyc/pull/6146))
- Fix optimizer attributes lost after runtime linking ([PR #6148](https://github.com/ponylang/ponyc/pull/6148))
- Fix String.copy_cpointer reading one byte past the source buffer ([PR #6158](https://github.com/ponylang/ponyc/pull/6158))
- Fix property test failures not triggering shrinking ([PR #6171](https://github.com/ponylang/ponyc/pull/6171))

### Added

- Add \by_value\ FFI annotation for struct-by-value passing ([PR #6062](https://github.com/ponylang/ponyc/pull/6062))
- Add `--lib-path` / `-L` flag for extra linker library search paths ([PR #6084](https://github.com/ponylang/ponyc/pull/6084))
- Add `is_socket_connected` to `TCPBackend` trait ([PR #6094](https://github.com/ponylang/ponyc/pull/6094))
- Add Generators.f32 and Generators.f64 to PonyTest ([PR #6103](https://github.com/ponylang/ponyc/pull/6103))
- Add classification API to PonyTest ([PR #6107](https://github.com/ponylang/ponyc/pull/6107))
- Add crypto package to the standard library ([PR #6114](https://github.com/ponylang/ponyc/pull/6114))
- Add stateful property testing to PonyTest ([PR #6121](https://github.com/ponylang/ponyc/pull/6121))
- Add health check warnings to PonyTest ([PR #6128](https://github.com/ponylang/ponyc/pull/6128))
- Add inacc_or_arg_mem to pony_send_done and pony_recv_done ([PR #6150](https://github.com/ponylang/ponyc/pull/6150))
- Add regression persistence to PonyTest ([PR #6154](https://github.com/ponylang/ponyc/pull/6154))
- Optimize constant val array literals ([PR #6177](https://github.com/ponylang/ponyc/pull/6177))
- Runtime tracing flags available in all builds ([PR #6182](https://github.com/ponylang/ponyc/pull/6182))

### Changed

- Merge property testing into PonyTest ([PR #6171](https://github.com/ponylang/ponyc/pull/6171))
- `--print_stats` no longer reports heap-to-stack promotion counts ([PR #6109](https://github.com/ponylang/ponyc/pull/6109))
- Release builds no longer strip debug info automatically ([PR #6109](https://github.com/ponylang/ponyc/pull/6109))
- Remove `--extfun` flag ([PR #6109](https://github.com/ponylang/ponyc/pull/6109))
- Replace optimize-then-emit pipeline with per-package codegen ([PR #6109](https://github.com/ponylang/ponyc/pull/6109))
- Remove `--pass asm` and `--pass obj` ([PR #6109](https://github.com/ponylang/ponyc/pull/6109))
- Add AsioBackend trait for mockable ASIO operations ([PR #6071](https://github.com/ponylang/ponyc/pull/6071))
- `TCPBackend` implementations must add `is_socket_connected` ([PR #6094](https://github.com/ponylang/ponyc/pull/6094))
- `HashSet` no longer provides `is Comparable` ([PR #6122](https://github.com/ponylang/ponyc/pull/6122))
- persistent `HashSet` no longer provides `is Comparable` ([PR #6122](https://github.com/ponylang/ponyc/pull/6122))
- `Flags` no longer provides `is Comparable` ([PR #6122](https://github.com/ponylang/ponyc/pull/6122))
- Remove DTrace and SystemTap support ([PR #6136](https://github.com/ponylang/ponyc/pull/6136))
- Make runtime bitcode the default on clang-based platforms ([PR #6137](https://github.com/ponylang/ponyc/pull/6137))
- Remove `--runtimebc` CLI flag ([PR #6137](https://github.com/ponylang/ponyc/pull/6137))
- macOS shared libraries must use `-undefined dynamic_lookup` instead of linking `libponyrt` ([PR #6137](https://github.com/ponylang/ponyc/pull/6137))
- Make runtime bitcode the default ([PR #6137](https://github.com/ponylang/ponyc/pull/6137))
- Remove `runtime_tracing` build option ([PR #6182](https://github.com/ponylang/ponyc/pull/6182))

## [0.72.1] - 2026-09-13

### Fixed

- Fix TCP backpressure stalls on BSDs ([PR #6037](https://github.com/ponylang/ponyc/pull/6037))

### Added

- Add uri package to the standard library ([PR #6034](https://github.com/ponylang/ponyc/pull/6034))
- Add http_client package to the standard library ([PR #6034](https://github.com/ponylang/ponyc/pull/6034))

## [0.72.0] - 2026-09-11

### Fixed

- Speed up the reachability pass on large programs ([PR #6025](https://github.com/ponylang/ponyc/pull/6025))

### Added

- Time the reach and paint passes with --pass-timings ([PR #6022](https://github.com/ponylang/ponyc/pull/6022))

### Changed

- Replace stdlib net package with ponylang/lori ([PR #6016](https://github.com/ponylang/ponyc/pull/6016))
- Change TCPBackend.connect to return Array[AsioEventID] ([PR #6016](https://github.com/ponylang/ponyc/pull/6016))

## [0.71.0] - 2026-09-07

### Fixed

- Fix iftype capability narrowing inside generic return types ([PR #5994](https://github.com/ponylang/ponyc/pull/5994))

### Changed

- Make terminal raw mode opt-in and auth-gated ([PR #5990](https://github.com/ponylang/ponyc/pull/5990))
- PonyCheck: choice-sequence-based internal shrinking ([PR #5995](https://github.com/ponylang/ponyc/pull/5995))

## [0.70.1] - 2026-09-05

### Fixed

- Fix type argument inference for consumed arguments ([PR #5984](https://github.com/ponylang/ponyc/pull/5984))
- Fix lambda parameter type inference regression ([PR #5983](https://github.com/ponylang/ponyc/pull/5983))
- Fix compiler crash on unresolved type names in object literal bodies ([PR #5985](https://github.com/ponylang/ponyc/pull/5985))
- Fix type argument constraint check rejecting capability subtypes ([PR #5989](https://github.com/ponylang/ponyc/pull/5989))
- Fix PonyCheck set and map generators to guarantee requested element counts ([PR #5987](https://github.com/ponylang/ponyc/pull/5987))

### Added

- Add PonyCheck generators for persistent collections ([PR #5980](https://github.com/ponylang/ponyc/pull/5980))

## [0.70.0] - 2026-09-04

### Fixed

- Fix false "declaration appears after use" error with trait default method bodies ([PR #5857](https://github.com/ponylang/ponyc/pull/5857))
- Fix false "this pattern can never match" error for a type parameter inside a type argument ([PR #5858](https://github.com/ponylang/ponyc/pull/5858))
- Fix false "this pattern can never match" error for a type parameter inside a trait or interface type argument ([PR #5861](https://github.com/ponylang/ponyc/pull/5861))
- Fix false "this pattern can never match" error for constraint-overlapping type parameters and union, intersection, or tuple type arguments ([PR #5866](https://github.com/ponylang/ponyc/pull/5866))
- Fix `Vec.slice` and `Vec.reverse` in `collections/persistent` ([PR #5856](https://github.com/ponylang/ponyc/pull/5856))
- Fix false unreachable match for structural interface patterns ([PR #5872](https://github.com/ponylang/ponyc/pull/5872))
- Fix false unreachable match for structural interface patterns with lambda parameters ([PR #5881](https://github.com/ponylang/ponyc/pull/5881))
- Fix deferred stdout output on Windows ([PR #5885](https://github.com/ponylang/ponyc/pull/5885))
- Fix false "unreachable code" error when all branches jump away in a None-returning function ([PR #5887](https://github.com/ponylang/ponyc/pull/5887))
- Fix `repeat` loop field initialization tracking with `break` ([PR #5888](https://github.com/ponylang/ponyc/pull/5888))
- Fix crash when compiling with --runtimebc ([PR #5889](https://github.com/ponylang/ponyc/pull/5889))
- Fix compiler crash from return inside resolved iftype branch ([PR #5890](https://github.com/ponylang/ponyc/pull/5890))
- Fix overly strict consumed-variable check in try/else blocks ([PR #5891](https://github.com/ponylang/ponyc/pull/5891))
- Fix destructuring assignment for unions of same-arity tuples ([PR #5892](https://github.com/ponylang/ponyc/pull/5892))
- Fix `style/blank-lines` false positive on block comments between declarations ([PR #5895](https://github.com/ponylang/ponyc/pull/5895))
- Fix persistent Map iterators reporting items on an empty map ([PR #5877](https://github.com/ponylang/ponyc/pull/5877))
- Fix persistent Map removing the wrong entry for a key it doesn't contain ([PR #5877](https://github.com/ponylang/ponyc/pull/5877))
- Fix data loss in collections/persistent Vec.remove ([PR #5903](https://github.com/ponylang/ponyc/pull/5903))
- Fix object literal compilation with union-constrained type parameters ([PR #5905](https://github.com/ponylang/ponyc/pull/5905))
- Fix iftype narrowing for methods that use `this->` viewpoint ([PR #5907](https://github.com/ponylang/ponyc/pull/5907))
- Fix tuple subtyping for tuples with tag elements ([PR #5900](https://github.com/ponylang/ponyc/pull/5900))
- Fix compiler accepting `?` functions whose only error source is self-recursion ([PR #5911](https://github.com/ponylang/ponyc/pull/5911))
- Fix wrapping division of signed minimum value by -1 ([PR #5918](https://github.com/ponylang/ponyc/pull/5918))
- Fix I128 and U128 divrem_unsafe on native128 platforms ([PR #5922](https://github.com/ponylang/ponyc/pull/5922))
- Fix incorrect `#read->trn` viewpoint adaptation bounds ([PR #5925](https://github.com/ponylang/ponyc/pull/5925))
- Fix stack overflow (SEGV) in persistent List from unbounded recursion ([PR #5909](https://github.com/ponylang/ponyc/pull/5909))
- Fix incorrect viewpoint adaptation bounds for generic capability parameters ([PR #5933](https://github.com/ponylang/ponyc/pull/5933))
- Fix pony-doc displaying default parameter values ([PR #5935](https://github.com/ponylang/ponyc/pull/5935))
- Fix incorrect rounding of float literals near the extremes of F64's range ([PR #5937](https://github.com/ponylang/ponyc/pull/5937))
- Fix lambda type inference failure with generic #share constraints ([PR #5938](https://github.com/ponylang/ponyc/pull/5938))
- Fix overly conservative viewpoint adaptation bounds for ephemeral generic capabilities ([PR #5939](https://github.com/ponylang/ponyc/pull/5939))
- Fix soundness bug with aliased type parameter constraints ([PR #5941](https://github.com/ponylang/ponyc/pull/5941))
- Fix lambda capture types for fields accessed through non-ref receivers ([PR #5942](https://github.com/ponylang/ponyc/pull/5942))
- Fix iftype branches not satisfying type parameter return types ([PR #5944](https://github.com/ponylang/ponyc/pull/5944))
- Fix misleading error for bare lambda captures in tag methods ([PR #5948](https://github.com/ponylang/ponyc/pull/5948))
- Fix compiler crash when instantiating a generic with a union type argument that calls a constructor ([PR #5949](https://github.com/ponylang/ponyc/pull/5949))
- Fix lambda and object literal captures inside iftype bodies losing type parameter narrowing ([PR #5950](https://github.com/ponylang/ponyc/pull/5950))
- Fix compiler crash on array literals passed by name or to a call on a literal ([PR #5959](https://github.com/ponylang/ponyc/pull/5959))
- Fix PropertyRunner double completion on assert-and-error ([PR #5932](https://github.com/ponylang/ponyc/pull/5932))
- Fix stack overflow in itertools Iter methods ([PR #5936](https://github.com/ponylang/ponyc/pull/5936))
- Fix compiler crash on `is` with a constructor call ([PR #5964](https://github.com/ponylang/ponyc/pull/5964))
- Fix type parameter defaults that refer to an earlier type parameter ([PR #5967](https://github.com/ponylang/ponyc/pull/5967))
- Fix compiler crash on a lambda type used as a type parameter default ([PR #5967](https://github.com/ponylang/ponyc/pull/5967))
- Fix compiler crash on a type parameter default naming itself or a later one ([PR #5967](https://github.com/ponylang/ponyc/pull/5967))
- Fix the capability of a partially applied constructor ([PR #5965](https://github.com/ponylang/ponyc/pull/5965))
- Fix compiler crash on generic calls in runtime_override_defaults ([PR #5968](https://github.com/ponylang/ponyc/pull/5968))
- Fix partial application of generic constructors ([PR #5970](https://github.com/ponylang/ponyc/pull/5970))
- Fix type parameters constrained by other type parameters ([PR #5972](https://github.com/ponylang/ponyc/pull/5972))
- Fix segfault in programs with finalizers compiled with --runtimebc ([PR #5975](https://github.com/ponylang/ponyc/pull/5975))

### Added

- Add min parameter to PonyCheck set and map generators ([PR #5973](https://github.com/ponylang/ponyc/pull/5973))
- Add --pass-timings/--pass-timings-json for profiling compiler pass times ([PR #5792](https://github.com/ponylang/ponyc/pull/5792))
- Add multi-iterator for loop sugar ([PR #5896](https://github.com/ponylang/ponyc/pull/5896))
- Add `\c_api\` annotation for C-ABI interop ([PR #5898](https://github.com/ponylang/ponyc/pull/5898))
- Single-subtype devirtualization for interface/trait dispatch ([PR #5901](https://github.com/ponylang/ponyc/pull/5901))
- Improve heap-to-stack promotion for stored objects ([PR #5906](https://github.com/ponylang/ponyc/pull/5906))
- Add generic type argument inference for method and constructor calls ([PR #5974](https://github.com/ponylang/ponyc/pull/5974))

### Changed

- Change PonyCheck set and map generator parameter order from `(gen, max)` to `(gen, min, max)` ([PR #5973](https://github.com/ponylang/ponyc/pull/5973))
- Type parameter constraints now respect the default cap of the named type ([PR #5886](https://github.com/ponylang/ponyc/pull/5886))
- Applying a capability to a tuple type alias is a compile error ([PR #5900](https://github.com/ponylang/ponyc/pull/5900))
- Don't box machine words smaller than 64 bits ([PR #5952](https://github.com/ponylang/ponyc/pull/5952))
- Reject unreachable type annotations with self-referencing defaults ([PR #5967](https://github.com/ponylang/ponyc/pull/5967))
- Rename PonyCheck generator range parameters from min/max to from/to ([PR #5979](https://github.com/ponylang/ponyc/pull/5979))

## [0.69.1] - 2026-08-21

### Fixed

- Fix default type arguments failing to resolve with aliased use packages ([PR #5854](https://github.com/ponylang/ponyc/pull/5854))

## [0.69.0] - 2026-08-21

### Fixed

- Fix potential use-after-free on Windows during socket teardown ([PR #5805](https://github.com/ponylang/ponyc/pull/5805))
- Fix pony-lint running out of memory on repos with many packages ([PR #5809](https://github.com/ponylang/ponyc/pull/5809))
- Readline preserves the in-progress line when browsing history ([PR #5816](https://github.com/ponylang/ponyc/pull/5816))
- Fix slow stdin reads from redirected files on Windows ([PR #5815](https://github.com/ponylang/ponyc/pull/5815))
- Report a process's exit even when its pipes stay open ([PR #5770](https://github.com/ponylang/ponyc/pull/5770))
- ProcessMonitor.dispose no longer risks signaling an unrelated process ([PR #5770](https://github.com/ponylang/ponyc/pull/5770))
- ProcessMonitor no longer leaks file descriptors when a process fails to start ([PR #5770](https://github.com/ponylang/ponyc/pull/5770))
- Fix FilePath.from allowing paths outside the base directory ([PR #5821](https://github.com/ponylang/ponyc/pull/5821))
- Fix trait default method bodies failing to compile with aliased use packages ([PR #5824](https://github.com/ponylang/ponyc/pull/5824))
- Fix TCP and UDP sockets being closed when the system runs low on socket buffers ([PR #5823](https://github.com/ponylang/ponyc/pull/5823))
- Fix compiler crash when combining traits with abstract and default method ([PR #5827](https://github.com/ponylang/ponyc/pull/5827))
- Fix stdin end-of-input and error handling ([PR #5832](https://github.com/ponylang/ponyc/pull/5832))
- Fix compiler crash with multiple traits sharing a method with a default body ([PR #5831](https://github.com/ponylang/ponyc/pull/5831))
- Fix pony-lint false positive on identifiers with multiple trailing primes ([PR #5849](https://github.com/ponylang/ponyc/pull/5849))
- Fix pony-lint false positive on partial operators ([PR #5850](https://github.com/ponylang/ponyc/pull/5850))
- Fix Timer.abs computing wrong expiration time ([PR #5851](https://github.com/ponylang/ponyc/pull/5851))
- Fix stale version and git hash in local rebuilds ([PR #5852](https://github.com/ponylang/ponyc/pull/5852))

### Added

- Add the --ponymemoryprofile runtime option ([PR #5768](https://github.com/ponylang/ponyc/pull/5768))
- Add a streaming JSON parser ([PR #5658](https://github.com/ponylang/ponyc/pull/5658))
- Add the style/testlist-nodoc pony-lint rule ([PR #5830](https://github.com/ponylang/ponyc/pull/5830))

### Changed

- Replace the runtime allocator ([PR #5768](https://github.com/ponylang/ponyc/pull/5768))
- Change how scheduler scaling works ([PR #5768](https://github.com/ponylang/ponyc/pull/5768))
- Change JSONTokenParser to carry values on its tokens ([PR #5658](https://github.com/ponylang/ponyc/pull/5658))
- Starting a process returns a result ([PR #5770](https://github.com/ponylang/ponyc/pull/5770))
- ProcessMonitor requires Linux 5.3 or newer ([PR #5770](https://github.com/ponylang/ponyc/pull/5770))
- Add read_failed to InputNotify ([PR #5832](https://github.com/ponylang/ponyc/pull/5832))
- Exempt triple-quoted string literals from the 80-column lint rule ([PR #5837](https://github.com/ponylang/ponyc/pull/5837))
- pony-lint line-length rule narrows unbreakable-word exemption ([PR #5847](https://github.com/ponylang/ponyc/pull/5847))
- pony-lint: binary operators on continuation lines must now be at the end of the previous line ([PR #5851](https://github.com/ponylang/ponyc/pull/5851))
- pony-lint: `- expr` with a space at the start of a line is now a lint error ([PR #5851](https://github.com/ponylang/ponyc/pull/5851))
- Rename Json prefix to JSON in the json package ([PR #5848](https://github.com/ponylang/ponyc/pull/5848))
- Rename ForAll constructor parameter from testHelper to test_helper ([PR #5848](https://github.com/ponylang/ponyc/pull/5848))

## [0.68.0] - 2026-08-01

### Fixed

- Fix Windows programs never finishing when stdin has ended ([PR #5740](https://github.com/ponylang/ponyc/pull/5740))
- Fix Windows programs stalling while reading stdin from a pipe ([PR #5747](https://github.com/ponylang/ponyc/pull/5747))
- Fix a new Windows stdin notifier getting a read posted for the one it replaced ([PR #5762](https://github.com/ponylang/ponyc/pull/5762))
- Fix `F32.ldexp` linking on Windows ([PR #5775](https://github.com/ponylang/ponyc/pull/5775))
- Fix pony-lsp not working when your editor escapes characters in a file path ([PR #5777](https://github.com/ponylang/ponyc/pull/5777))
- Fix pony-lsp not working when your editor sends your project's location as a URI ([PR #5783](https://github.com/ponylang/ponyc/pull/5783))
- Fix quadratic type checking of large array literals ([PR #5790](https://github.com/ponylang/ponyc/pull/5790))
- Fix spurious 'can't reuse name' errors when a multi-file package has a syntax error ([PR #5147](https://github.com/ponylang/ponyc/pull/5147))
- Fix runtime crash when sending objects through `iso | val` unions ([PR #5799](https://github.com/ponylang/ponyc/pull/5799))

### Changed

- Correct the signature of `FloatingPoint.ldexp` ([PR #5772](https://github.com/ponylang/ponyc/pull/5772))
- Replace the signal handling system ([PR #4984](https://github.com/ponylang/ponyc/pull/4984))
- 32-bit ARM Linux is now a best-effort target ([PR #5795](https://github.com/ponylang/ponyc/pull/5795))

## [0.67.0] - 2026-07-11

### Fixed

- Fix crash when parsing, printing, or querying deeply nested JSON ([PR #5604](https://github.com/ponylang/ponyc/pull/5604))
- Reject an out-of-range --ponygcinitial exponent ([PR #5609](https://github.com/ponylang/ponyc/pull/5609))
- Restore the message send merging optimization ([PR #5602](https://github.com/ponylang/ponyc/pull/5602))
- Fix the start position reported for an empty JSON container's end token ([PR #5624](https://github.com/ponylang/ponyc/pull/5624))
- Fix the start position reported for a JSON String or Key token ([PR #5628](https://github.com/ponylang/ponyc/pull/5628))
- Fix systematic testing being much slower than it should be ([PR #5630](https://github.com/ponylang/ponyc/pull/5630))
- Fix runtime stats build options on Windows ([PR #5635](https://github.com/ponylang/ponyc/pull/5635))
- Fix pooltrack build option on Windows ([PR #5637](https://github.com/ponylang/ponyc/pull/5637))
- Fix delivery of zero-byte UDP datagrams ([PR #5644](https://github.com/ponylang/ponyc/pull/5644))
- Fix executables failing to start on Linux systems with both glibc and musl ([PR #5656](https://github.com/ponylang/ponyc/pull/5656))
- Fix json package emitting invalid JSON for non-finite floating-point values ([PR #5661](https://github.com/ponylang/ponyc/pull/5661))
- Fix `Sig.usr2()` reporting SIGUSR2 availability backwards ([PR #5667](https://github.com/ponylang/ponyc/pull/5667))
- Fix systematic testing occasionally hanging on Windows ([PR #5670](https://github.com/ponylang/ponyc/pull/5670))
- Fix json package losing precision when serializing floating-point values ([PR #5672](https://github.com/ponylang/ponyc/pull/5672))
- Fix TCP connections hanging on Windows ([PR #5683](https://github.com/ponylang/ponyc/pull/5683))
- Fix `term` mishandling of unrecognized escape sequences ([PR #5682](https://github.com/ponylang/ponyc/pull/5682))
- Fix `term` leaving deleted text on screen after ctrl-k ([PR #5686](https://github.com/ponylang/ponyc/pull/5686))
- Fix Windows link failure for `ProcessSocketNotifications` ([PR #5685](https://github.com/ponylang/ponyc/pull/5685))
- Fix `ANSITerm` not fully cleaning up on dispose ([PR #5687](https://github.com/ponylang/ponyc/pull/5687))
- Fix `Readline` nudging the cursor right on an empty line ([PR #5688](https://github.com/ponylang/ponyc/pull/5688))
- Fix `Readline.down` underflow on empty history ([PR #5689](https://github.com/ponylang/ponyc/pull/5689))
- Stop a socket read on a blocking file descriptor from hanging a program ([PR #5718](https://github.com/ponylang/ponyc/pull/5718))
- Stop a socket write on a blocking file descriptor from hanging a program ([PR #5726](https://github.com/ponylang/ponyc/pull/5726))
- Make `ArrayKeys.next()` partial ([PR #5714](https://github.com/ponylang/ponyc/pull/5714))
- Fix crash when disposing stdin input on Windows ([PR #5734](https://github.com/ponylang/ponyc/pull/5734))

### Added

- Add --version and --help support to pony-lsp ([PR #5668](https://github.com/ponylang/ponyc/pull/5668))
- Support runtime tracing on Windows ([PR #5676](https://github.com/ponylang/ponyc/pull/5676))
- Add `rewind()` to ArrayKeys and ArrayPairs ([PR #5645](https://github.com/ponylang/ponyc/pull/5645))
- Add `pony_os_sendv` for writing to a socket ([PR #5726](https://github.com/ponylang/ponyc/pull/5726))
- Add a streaming JSON parser ([PR #5658](https://github.com/ponylang/ponyc/pull/5658))

### Changed

- Stop installing the Pony runtime's C headers and static libraries ([PR #5620](https://github.com/ponylang/ponyc/pull/5620))
- Don't run the ASIO thread under systematic testing ([PR #5647](https://github.com/ponylang/ponyc/pull/5647))
- pony-lsp now rejects unrecognized command-line arguments ([PR #5668](https://github.com/ponylang/ponyc/pull/5668))
- Remove the rest of the library-mode runtime surface ([PR #5729](https://github.com/ponylang/ponyc/pull/5729))
- Change JSONTokenParser to carry values on its tokens ([PR #5658](https://github.com/ponylang/ponyc/pull/5658))

## [0.66.0] - 2026-06-29

### Fixed

- Fix systematic testing build failure under gcc ([PR #5584](https://github.com/ponylang/ponyc/pull/5584))
- Fix an intermittent systematic testing hang ([PR #5585](https://github.com/ponylang/ponyc/pull/5585))
- Improve memory usage ([PR #5594](https://github.com/ponylang/ponyc/pull/5594))

### Changed

- Replace Windows IOCP socket I/O with readiness notifications ([PR #5556](https://github.com/ponylang/ponyc/pull/5556))
- Remove support for Alpine 3.21 ([PR #5598](https://github.com/ponylang/ponyc/pull/5598))
- Remove support for Alpine 3.22 ([PR #5598](https://github.com/ponylang/ponyc/pull/5598))
- Remove support for Ubuntu 22.04 ([PR #5600](https://github.com/ponylang/ponyc/pull/5600))
- Update Docker image base to Alpine 3.24 ([PR #5599](https://github.com/ponylang/ponyc/pull/5599))

## [0.65.0] - 2026-06-27

### Fixed

- Fix `use=dtrace` builds on FreeBSD ([PR #5400](https://github.com/ponylang/ponyc/pull/5400))
- Fix compiler crashes from control expressions that jump away in value positions ([PR #5406](https://github.com/ponylang/ponyc/pull/5406))
- Reject self-referential type parameter constraints ([PR #5403](https://github.com/ponylang/ponyc/pull/5403))
- Report an error for infinitely recursive generic types ([PR #5411](https://github.com/ponylang/ponyc/pull/5411))
- Fix compiler crash on partial application of a method with a literal default argument ([PR #5412](https://github.com/ponylang/ponyc/pull/5412))
- Fix compiler crashes in while and repeat loops that jump away ([PR #5418](https://github.com/ponylang/ponyc/pull/5418))
- Reject tuple types hidden in an intersection within a type constraint ([PR #5439](https://github.com/ponylang/ponyc/pull/5439))
- Fix use=dtrace builds on macOS ([PR #5445](https://github.com/ponylang/ponyc/pull/5445))
- Fix intermittent crashes when compiling on multiple threads at once ([PR #5420](https://github.com/ponylang/ponyc/pull/5420))
- Reject self-referential iftype constraints inside lambdas and object literals ([PR #5423](https://github.com/ponylang/ponyc/pull/5423))
- Fix incorrect rejection and crashes for iftype conditions inside lambdas and object literals ([PR #5443](https://github.com/ponylang/ponyc/pull/5443))
- Fix runtime crash in optimized builds for types with 128-bit fields ([PR #5464](https://github.com/ponylang/ponyc/pull/5464))
- Fix `UDPSocket.set_multicast_interface` not setting the interface ([PR #5481](https://github.com/ponylang/ponyc/pull/5481))
- Fix `UDPSocket.set_multicast_loopback` and `set_multicast_ttl` having no effect ([PR #5481](https://github.com/ponylang/ponyc/pull/5481))
- Fix Windows process crash when a UDP socket fails to listen ([PR #5483](https://github.com/ponylang/ponyc/pull/5483))
- Make `UDPSocket.set_broadcast` a no-op on IPv6 sockets ([PR #5497](https://github.com/ponylang/ponyc/pull/5497))
- Fix crash when a directory is named like a Pony source file ([PR #5514](https://github.com/ponylang/ponyc/pull/5514))
- Fix NetAddress.scope() returning a byte-swapped value on little-endian platforms ([PR #5511](https://github.com/ponylang/ponyc/pull/5511))
- Fix crash when tracing actor behaviors without forced actor tracing ([PR #5522](https://github.com/ponylang/ponyc/pull/5522))
- Fix unnecessary reallocations when building small Strings and Arrays ([PR #5518](https://github.com/ponylang/ponyc/pull/5518))
- Fix linking of Pony programs on 32-bit ARM Linux ([PR #5526](https://github.com/ponylang/ponyc/pull/5526))
- Fix scheduler threads suspending after half the configured idle time ([PR #5535](https://github.com/ponylang/ponyc/pull/5535))
- Fix scheduler timing calculation bugs ([PR #5538](https://github.com/ponylang/ponyc/pull/5538))
- Fix brief scheduler busy-spin after a long idle on 32-bit ARM ([PR #5539](https://github.com/ponylang/ponyc/pull/5539))
- Truncate oversized UDP datagrams on Windows instead of dropping them ([PR #5552](https://github.com/ponylang/ponyc/pull/5552))
- Fix compiler crash when compiling very long expression sequences ([PR #5553](https://github.com/ponylang/ponyc/pull/5553))
- Make systematic testing reproducible with multiple scheduler threads when scheduler scaling is disabled ([PR #5561](https://github.com/ponylang/ponyc/pull/5561))
- Make systematic testing replay independent of memory layout ([PR #5566](https://github.com/ponylang/ponyc/pull/5566))
- Make systematic testing replay independent of memory layout for reference-counting messages ([PR #5570](https://github.com/ponylang/ponyc/pull/5570))
- Fix an intermittent hang when using systematic testing ([PR #5576](https://github.com/ponylang/ponyc/pull/5576))
- Make systematic testing replay independent of memory layout for cycle detector messages ([PR #5580](https://github.com/ponylang/ponyc/pull/5580))

### Added

- Add JsonPrinter for serializing any JsonValue ([PR #5397](https://github.com/ponylang/ponyc/pull/5397))
- Add Alpine 3.24 as a supported platform ([PR #5466](https://github.com/ponylang/ponyc/pull/5466))
- Compile C shims alongside Pony ([PR #5503](https://github.com/ponylang/ponyc/pull/5503))
- Support building with systematic testing on Windows ([PR #5574](https://github.com/ponylang/ponyc/pull/5574))

### Changed

- Use embedded LLD for native Linux sanitizer builds ([PR #5409](https://github.com/ponylang/ponyc/pull/5409))
- Remove serialization methods from JsonObject and JsonArray ([PR #5397](https://github.com/ponylang/ponyc/pull/5397))
- Rename JsonObject and JsonArray serialization methods ([PR #5397](https://github.com/ponylang/ponyc/pull/5397))
- Use embedded LLD for native FreeBSD sanitizer builds ([PR #5426](https://github.com/ponylang/ponyc/pull/5426))
- Use embedded LLD for FreeBSD use=dtrace builds ([PR #5440](https://github.com/ponylang/ponyc/pull/5440))
- Update supported OpenBSD version to 7.9 ([PR #5442](https://github.com/ponylang/ponyc/pull/5442))
- Use embedded LLD for native macOS sanitizer builds ([PR #5444](https://github.com/ponylang/ponyc/pull/5444))
- Reject use=dtrace at configure time on DragonFly and OpenBSD ([PR #5449](https://github.com/ponylang/ponyc/pull/5449))
- Remove the `--linker` and `--link-ldcmd` command line options ([PR #5452](https://github.com/ponylang/ponyc/pull/5452))
- Update supported FreeBSD 15 to 15.1 ([PR #5555](https://github.com/ponylang/ponyc/pull/5555))

## [0.64.0] - 2026-05-30

### Fixed

- Fix LSP range end positions overshooting past source line ends ([PR #5305](https://github.com/ponylang/ponyc/pull/5305))
- Fix LSP hover showing on declaration keywords ([PR #5306](https://github.com/ponylang/ponyc/pull/5306))
- Fix LSP hover showing on capability keywords ([PR #5307](https://github.com/ponylang/ponyc/pull/5307))
- Fix compiler hang and crash on recursive generic types ([PR #5197](https://github.com/ponylang/ponyc/pull/5197))
- LSP: drop behaviour return type from hover and signature help ([PR #5315](https://github.com/ponylang/ponyc/pull/5315))
- Fix LSP parameter hover to show valid Pony syntax ([PR #5319](https://github.com/ponylang/ponyc/pull/5319))
- Fix Windows TCP connection silently leaking state on IOCP errors ([PR #5317](https://github.com/ponylang/ponyc/pull/5317))
- Fix LSP hover for lambda types ([PR #5344](https://github.com/ponylang/ponyc/pull/5344))
- Trim whitespace from INI section names ([PR #5338](https://github.com/ponylang/ponyc/pull/5338))
- Fix spurious LSP inlay hints inside lambda type annotations ([PR #5349](https://github.com/ponylang/ponyc/pull/5349))
- Fix LSP document symbol outline dropping class members after lambda field initialisers ([PR #5350](https://github.com/ponylang/ponyc/pull/5350))
- Fix compiler crash when combining `iftype` and `as` ([PR #5330](https://github.com/ponylang/ponyc/pull/5330))
- Fix missing question mark check for partial calls in trait default bodies ([PR #5333](https://github.com/ponylang/ponyc/pull/5333))
- Fix typecheck assertion failure on loops whose branches all jump away ([PR #5334](https://github.com/ponylang/ponyc/pull/5334))
- Fix compiler crash when a behavior satisfies a non-tag interface method ([PR #5191](https://github.com/ponylang/ponyc/pull/5191))
- Fix duplicate error for partial call with type arguments ([PR #5335](https://github.com/ponylang/ponyc/pull/5335))
- Fix incorrect #any capability for type parameters with union constraints ([PR #5337](https://github.com/ponylang/ponyc/pull/5337))
- Reject adjacent string literals ([PR #5340](https://github.com/ponylang/ponyc/pull/5340))

### Added

- Add LSP call hierarchy support ([PR #5300](https://github.com/ponylang/ponyc/pull/5300))
- LSP now shows docstrings for class fields on hover ([PR #5320](https://github.com/ponylang/ponyc/pull/5320))
- Allow finite recursive type aliases ([PR #5246](https://github.com/ponylang/ponyc/pull/5246))

### Changed

- Replace stack-unwinding error handling with error-flag returns ([PR #5002](https://github.com/ponylang/ponyc/pull/5002))
- Remove the serialise package from the standard library ([PR #5002](https://github.com/ponylang/ponyc/pull/5002))
- Change socket runtime functions to use three-state result type ([PR #5002](https://github.com/ponylang/ponyc/pull/5002))
- Reject identity comparison between distinct concrete types ([PR #5345](https://github.com/ponylang/ponyc/pull/5345))
- Update to LLVM 22.1.6 ([PR #5364](https://github.com/ponylang/ponyc/pull/5364))
- Use embedded LLD for native FreeBSD builds ([PR #5368](https://github.com/ponylang/ponyc/pull/5368))
- Use embedded LLD for native DragonFly builds ([PR #5377](https://github.com/ponylang/ponyc/pull/5377))
- Use embedded LLD for native OpenBSD builds ([PR #5380](https://github.com/ponylang/ponyc/pull/5380))

## [0.63.4] - 2026-05-02

### Fixed

- Fix linking failures on Fedora and other RPM-based distributions ([PR #5262](https://github.com/ponylang/ponyc/pull/5262))
- Reject wrong-architecture libc startup objects on multilib hosts ([PR #5271](https://github.com/ponylang/ponyc/pull/5271))
- Fix spurious pony-lsp inlay hints on primitive types ([PR #5275](https://github.com/ponylang/ponyc/pull/5275))
- Fix match exhaustiveness for Bool value patterns in tuples ([PR #5226](https://github.com/ponylang/ponyc/pull/5226))
- Fix pony-lsp document symbols showing spurious eq/ne for bare primitives ([PR #5278](https://github.com/ponylang/ponyc/pull/5278))

### Added

- Ubuntu 26.04 added as a supported platform ([PR #5256](https://github.com/ponylang/ponyc/pull/5256))
- Add LSP `textDocument/signatureHelp` support ([PR #5259](https://github.com/ponylang/ponyc/pull/5259))
- Add pony-lsp inlay hints for function parameter types ([PR #5274](https://github.com/ponylang/ponyc/pull/5274))
- Add LSP type hierarchy support ([PR #5297](https://github.com/ponylang/ponyc/pull/5297))

### Changed

- Remove binutils-gold from nightly and release Docker images ([PR #5270](https://github.com/ponylang/ponyc/pull/5270))

## [0.63.3] - 2026-04-25

### Fixed

- Fix compiler crash when passing an array literal to `OutStream.writev` ([PR #5192](https://github.com/ponylang/ponyc/pull/5192))
- Fix runtime crash with iso in mixed-capability union type ([PR #4809](https://github.com/ponylang/ponyc/pull/4809))
- Fix LSP symbol range semantics ([PR #5241](https://github.com/ponylang/ponyc/pull/5241))
- Fix LSP definition and type-definition ranges ([PR #5247](https://github.com/ponylang/ponyc/pull/5247))
- Fix LSP outline including synthetic and inherited members ([PR #5249](https://github.com/ponylang/ponyc/pull/5249))

### Added

- Add LSP `textDocument/selectionRange` support ([PR #5236](https://github.com/ponylang/ponyc/pull/5236))
- Add LSP `workspace/symbol` support ([PR #5239](https://github.com/ponylang/ponyc/pull/5239))

### Changed

- Strengthen memory ordering on runtime queue pushes ([PR #5245](https://github.com/ponylang/ponyc/pull/5245))

## [0.63.2] - 2026-04-19

### Added

- Add LSP `workspace/inlayHint/refresh` support ([PR #5224](https://github.com/ponylang/ponyc/pull/5224))
- Extend LSP inlay hints with generic caps, return type caps, and receiver caps ([PR #5222](https://github.com/ponylang/ponyc/pull/5222))
- Add LSP `textDocument/declaration` support ([PR #5229](https://github.com/ponylang/ponyc/pull/5229))
- Add LSP `textDocument/rename` and `textDocument/prepareRename` support ([PR #5228](https://github.com/ponylang/ponyc/pull/5228))
- Add LSP `textDocument/typeDefinition` support ([PR #5231](https://github.com/ponylang/ponyc/pull/5231))

## [0.63.1] - 2026-04-11

### Fixed

- Fix rare silent connection hangs on macOS and BSD ([PR #5121](https://github.com/ponylang/ponyc/pull/5121))
- Fix rare silent connection hangs on Linux ([PR #5131](https://github.com/ponylang/ponyc/pull/5131))
- Fix bug in pony-lsp's goto definition ([PR #5123](https://github.com/ponylang/ponyc/pull/5123))
- Fix pony-lsp failures with some code constructs ([PR #5144](https://github.com/ponylang/ponyc/pull/5144))
- Fix silent timer hangs on Linux ([PR #5151](https://github.com/ponylang/ponyc/pull/5151))
- Fix pony-lsp hanging after shutdown and exit ([PR #5170](https://github.com/ponylang/ponyc/pull/5170))
- Fix pony-lsp hanging on startup on Windows ([PR #5171](https://github.com/ponylang/ponyc/pull/5171))
- Fix type checking failure for interfaces with interdependent type parameters ([PR #3664](https://github.com/ponylang/ponyc/pull/3664))
- Fix incorrect code generation for `this->` in lambda type parameters ([PR #5127](https://github.com/ponylang/ponyc/pull/5127))
- Fix soundness hole in match capture bindings ([PR #4975](https://github.com/ponylang/ponyc/pull/4975))
- Fix segfault when matching tuple elements against unions or interfaces via Any ([PR #5134](https://github.com/ponylang/ponyc/pull/5134))

### Added

- Add style/docstring-leading-blank lint rule ([PR #5122](https://github.com/ponylang/ponyc/pull/5122))
- Add hierarchical configuration for pony-lint ([PR #5135](https://github.com/ponylang/ponyc/pull/5135))
- Protect pony-lint against oversize configuration files ([PR #5138](https://github.com/ponylang/ponyc/pull/5138))
- Protect pony-lint against oversize ignore files ([PR #5140](https://github.com/ponylang/ponyc/pull/5140))
- Add LSP `textDocument/documentHighlight` support ([PR #5111](https://github.com/ponylang/ponyc/pull/5111))
- Add LSP `textDocument/inlayHint` support ([PR #5159](https://github.com/ponylang/ponyc/pull/5159))
- Add LSP `textDocument/references` support ([PR #5165](https://github.com/ponylang/ponyc/pull/5165))
- Add LSP go-to-definition for type aliases ([PR #5163](https://github.com/ponylang/ponyc/pull/5163))
- Add kind to pony-lsp document highlights ([PR #5188](https://github.com/ponylang/ponyc/pull/5188))
- Add generic type parameter highlights to pony-lsp ([PR #5190](https://github.com/ponylang/ponyc/pull/5190))
- Add textDocument/references for generic type parameters in pony-lsp ([PR #5221](https://github.com/ponylang/ponyc/pull/5221))

## [0.63.0] - 2026-04-04

### Fixed

- Fix use-after-free in IOCP ASIO system ([PR #5091](https://github.com/ponylang/ponyc/pull/5091))
- Fix with tuple only processing first binding in build_with_dispose ([PR #5095](https://github.com/ponylang/ponyc/pull/5095))
- Fix memory leak in Windows networking subsystem ([PR #5096](https://github.com/ponylang/ponyc/pull/5096))
- Fix spurious error when assigning to a field on an `as` cast in a try block ([PR #5070](https://github.com/ponylang/ponyc/pull/5070))
- Fix segfault when using Generator.map with PonyCheck shrinking ([PR #5006](https://github.com/ponylang/ponyc/pull/5006))
- Fix pony-lint blank-lines rule false positives on multi-line docstrings ([PR #5109](https://github.com/ponylang/ponyc/pull/5109))
- Fix `FloatingPoint.frexp` returning unsigned exponent ([PR #5113](https://github.com/ponylang/ponyc/pull/5113))
- Fix asymmetric NaN handling in F32/F64 min and max ([PR #5114](https://github.com/ponylang/ponyc/pull/5114))

### Added

- Add --shuffle option to PonyTest ([PR #5076](https://github.com/ponylang/ponyc/pull/5076))

### Changed

- Remove support for Alpine 3.20 ([PR #5094](https://github.com/ponylang/ponyc/pull/5094))
- Remove docgen pass ([PR #5097](https://github.com/ponylang/ponyc/pull/5097))
- Change `FloatingPoint.frexp` exponent return type from `U32` to `I32` ([PR #5113](https://github.com/ponylang/ponyc/pull/5113))
- Use LLVM intrinsics for NaN-propagating float min and max ([PR #5114](https://github.com/ponylang/ponyc/pull/5114))

## [0.62.1] - 2026-03-28

### Fixed

- Fix IOCP use-after-free crash ([PR #5055](https://github.com/ponylang/ponyc/pull/5055))
- Fix pony-lint FileNaming false positives on Windows ([PR #5059](https://github.com/ponylang/ponyc/pull/5059))
- Enforce documented maximum for --ponysuspendthreshold ([PR #5061](https://github.com/ponylang/ponyc/pull/5061))
- Fix compiler crash when calling methods on invalid shift expressions ([PR #5063](https://github.com/ponylang/ponyc/pull/5063))
- Enforce documented bounds for --ponycdinterval ([PR #5065](https://github.com/ponylang/ponyc/pull/5065))
- Fix code generation failure for iftype with union return type ([PR #5066](https://github.com/ponylang/ponyc/pull/5066))
- Add missing NULL checks for gen_expr results in gencall.c ([PR #5067](https://github.com/ponylang/ponyc/pull/5067))
- Fix type system soundness hole ([PR #4963](https://github.com/ponylang/ponyc/pull/4963))
- Fix cap_isect_constraint returning incorrect capability for empty intersections ([PR #4999](https://github.com/ponylang/ponyc/pull/4999))
- Fix POOL_FREE first argument in painter_tidy ([PR #5082](https://github.com/ponylang/ponyc/pull/5082))

## [0.62.0] - 2026-03-21

### Fixed

- Fix incorrect CLOCK_MONOTONIC value on OpenBSD ([PR #5035](https://github.com/ponylang/ponyc/pull/5035))
- Fix illegal instruction crashes in pony-lint, pony-lsp, and pony-doc ([PR #5041](https://github.com/ponylang/ponyc/pull/5041))
- Fix failure to build pony tools with Homebrew ([PR #5042](https://github.com/ponylang/ponyc/pull/5042))
- Fix memory leak and re-enable immutable-send GC optimization ([PR #4944](https://github.com/ponylang/ponyc/pull/4944))
- Fix intermittent hang during runtime shutdown ([PR #5037](https://github.com/ponylang/ponyc/pull/5037))
- Fix tuple literals not matching correctly in union-of-tuples types ([PR #4970](https://github.com/ponylang/ponyc/pull/4970))
- Fix false positive in _final send checking for generic classes ([PR #4982](https://github.com/ponylang/ponyc/pull/4982))
- Fix `#share` capability constraint intersection ([PR #4998](https://github.com/ponylang/ponyc/pull/4998))
- Fix use-after-free crash in IOCP runtime on Windows ([PR #5046](https://github.com/ponylang/ponyc/pull/5046))
- Fix pony_os_ip_string returning NULL for valid IP addresses ([PR #5049](https://github.com/ponylang/ponyc/pull/5049))
- Fix pony-lint ignore matching on Windows ([PR #5050](https://github.com/ponylang/ponyc/pull/5050))
- Fix pony-lsp on Windows ([PR #5050](https://github.com/ponylang/ponyc/pull/5050))

### Changed

- Don't allow --path to override standard library ([PR #5040](https://github.com/ponylang/ponyc/pull/5040))

## [0.61.1] - 2026-03-14

### Fixed

- Fix pool_memalign crash due to insufficient alignment for AVX instructions ([PR #4909](https://github.com/ponylang/ponyc/pull/4909))
- Fix `assignment-indent` to require RHS indented relative to assignment ([PR #4913](https://github.com/ponylang/ponyc/pull/4913))
- Fix tool install with `use` flags ([PR #4915](https://github.com/ponylang/ponyc/pull/4915))
- Fix stack overflow in AST tree checker ([PR #4905](https://github.com/ponylang/ponyc/pull/4905))
- Fix Scheduler Stats output for memory usage ([PR #4916](https://github.com/ponylang/ponyc/pull/4916))
- Fix compiler crash when object literal implements enclosing trait ([PR #4919](https://github.com/ponylang/ponyc/pull/4919))
- Fix TCPListener accept loop spin on persistent errors ([PR #4917](https://github.com/ponylang/ponyc/pull/4917))
- Fix compilation not correctly triggered upon startup with pony-lsp ([PR #4930](https://github.com/ponylang/ponyc/pull/4930))
- Fix compiler crash in HeapToStack optimization pass on Windows ([PR #4938](https://github.com/ponylang/ponyc/pull/4938))
- Fix exhaustive match on tuples of union types ([PR #4939](https://github.com/ponylang/ponyc/pull/4939))
- Fix non-sendable data seen as sendable in generic recover blocks ([PR #4953](https://github.com/ponylang/ponyc/pull/4953))
- Fix SEGV when sending a union of tuples to an actor ([PR #4959](https://github.com/ponylang/ponyc/pull/4959))

### Added

- Compile-time string literal concatenation ([PR #4900](https://github.com/ponylang/ponyc/pull/4900))
- Add `--sysroot` option for cross-compilation ([PR #4964](https://github.com/ponylang/ponyc/pull/4964))
- Support `--sysroot` for native Linux builds ([PR #4971](https://github.com/ponylang/ponyc/pull/4971))
- Add OpenBSD 7.8 as a tier 3 CI target ([PR #5003](https://github.com/ponylang/ponyc/pull/5003))
- Add safety/exhaustive-match lint rule to pony-lint ([PR #4904](https://github.com/ponylang/ponyc/pull/4904))
- Add DragonFly BSD 6.4.2 as a tier 3 CI target ([PR #5009](https://github.com/ponylang/ponyc/pull/5009))
- Add json and iregex packages to the standard library ([PR #4903](https://github.com/ponylang/ponyc/pull/4903))
- Add pony-doc and pony-lint to Windows distribution ([PR #5016](https://github.com/ponylang/ponyc/pull/5016))

### Changed

- Update to LLVM 21.1.8 ([PR #4876](https://github.com/ponylang/ponyc/pull/4876))
- Exempt unsplittable string literals from line length rule ([PR #4923](https://github.com/ponylang/ponyc/pull/4923))
- Use embedded LLD for cross-compilation to Linux targets ([PR #4964](https://github.com/ponylang/ponyc/pull/4964))
- Use embedded LLD for native Linux builds ([PR #4971](https://github.com/ponylang/ponyc/pull/4971))
- Native macOS builds now use embedded LLD ([PR #4993](https://github.com/ponylang/ponyc/pull/4993))
- Native Windows builds now use embedded LLD ([PR #4996](https://github.com/ponylang/ponyc/pull/4996))

## [0.61.0] - 2026-02-28

### Fixed

- Fix pony-lsp inability to find the standard library ([PR #4829](https://github.com/ponylang/ponyc/pull/4829))
- Make pony-lsp version dynamic to match ponyc version ([PR #4830](https://github.com/ponylang/ponyc/pull/4830))
- Fix persistent HashMap returning incorrect results for None values ([PR #4839](https://github.com/ponylang/ponyc/pull/4839))
- Fix stack overflow in reachability pass on deeply nested ASTs ([PR #4858](https://github.com/ponylang/ponyc/pull/4858))

### Added

- Add pony-lint to the ponyc distribution ([PR #4842](https://github.com/ponylang/ponyc/pull/4842))
- Add configuration from lsp-client and improve diagnostics handling ([PR #4837](https://github.com/ponylang/ponyc/pull/4837))
- Add `\exhaustive\` annotation for match expressions ([PR #4863](https://github.com/ponylang/ponyc/pull/4863))

### Changed

- Changed persistent hash map apply signature ([PR #4839](https://github.com/ponylang/ponyc/pull/4839))
- Update Docker image base to Alpine 3.23 ([PR #4887](https://github.com/ponylang/ponyc/pull/4887))

## [0.60.6] - 2026-02-06

### Fixed

- Fix crash when ephemeral type used in parameter with default argument ([PR #4796](https://github.com/ponylang/ponyc/pull/4796))
- Fix incorrect array element type inference for union types ([PR #4794](https://github.com/ponylang/ponyc/pull/4794))
- Fix segfault when lambda captures uninitialized field ([PR #4791](https://github.com/ponylang/ponyc/pull/4791))
- Fix compiler crash when assigning to ephemeral capability type ([PR #4790](https://github.com/ponylang/ponyc/pull/4790))

### Added

- Add Alpine 3.23 support ([PR #4803](https://github.com/ponylang/ponyc/pull/4803))

### Changed

- Update Docker Image Base to Alpine 3.23 ([PR #4804](https://github.com/ponylang/ponyc/pull/4804))

## [0.60.5] - 2026-01-31

### Fixed

- Fix crash when partially applying constructors ([PR #4783](https://github.com/ponylang/ponyc/pull/4783))
- Fix crash when using bare integer literals in array match patterns ([PR #4797](https://github.com/ponylang/ponyc/pull/4797))

### Added

- Add Pony Language Server to the ponyc distribution ([PR #4777](https://github.com/ponylang/ponyc/pull/4777))
- Handle Bool with exhaustive match ([PR #4782](https://github.com/ponylang/ponyc/pull/4782))
- Add support for complex type formatting in LSP hover ([PR #4785](https://github.com/ponylang/ponyc/pull/4785))
- Add hover support for generic types in LSP ([PR #4793](https://github.com/ponylang/ponyc/pull/4793))
- Add extra hover support to LSP ([PR #4795](https://github.com/ponylang/ponyc/pull/4795))
- Add hover support for receiver capability to LSP ([PR #4798](https://github.com/ponylang/ponyc/pull/4798))
- Add support for go to definition for arrow types in LSP ([PR #4792](https://github.com/ponylang/ponyc/pull/4792))

## [0.60.4] - 2025-10-31

### Added

- Add Alpine 3.22 as a supported platform ([PR #4760](https://github.com/ponylang/ponyc/pull/4760))

### Changed

- Stop creating Fedora 41 builds ([PR #4763](https://github.com/ponylang/ponyc/pull/4763))

## [0.60.3] - 2025-10-20

### Added

- Add Multiplatform Versioned Release Docker Images ([PR #4754](https://github.com/ponylang/ponyc/pull/4754))

### Changed

- Stop building -alpine versioned container images ([PR #4751](https://github.com/ponylang/ponyc/pull/4751))
- Stop Creating Generic musl Builds ([PR #4752](https://github.com/ponylang/ponyc/pull/4752))
- Stop Creating "Alpine" Docker Images ([PR #4753](https://github.com/ponylang/ponyc/pull/4753))

## [0.60.2] - 2025-10-18

### Changed

- Add Multiplatform Release Docker Images ([PR #4749](https://github.com/ponylang/ponyc/pull/4749))

## [0.60.1] - 2025-10-15

### Fixed

- Fix Arm64 Linux Releases ([#4748])(https://github.com/ponylang/ponyc/pull/4748)

## [0.60.0] - 2025-10-15

### Fixed

- Make the check for Visual Studio more robust ([PR #4722](https://github.com/ponylang/ponyc/pull/4722))
- Fix linking on Linux arm64 when using musl libc ([PR #4726](https://github.com/ponylang/ponyc/pull/4726))

### Added

- Add Alpine 3.20 as a supported platform ([PR #4709](https://github.com/ponylang/ponyc/pull/4709))
- Add Alpine 3.21 as a supported platform ([PR #4710](https://github.com/ponylang/ponyc/pull/4710))
- Add Ubuntu 24.04 on arm64 as a supported platform ([PR #4714](https://github.com/ponylang/ponyc/pull/4714))
- Add Alpine 3.21 on arm64 as a supported platform ([PR #4716](https://github.com/ponylang/ponyc/pull/4716))
- Support building ponyc natively on arm64 Windows machines ([PR #4689](https://github.com/ponylang/ponyc/pull/4689))
- Add arm64 Windows as a supported platform ([PR #4721](https://github.com/ponylang/ponyc/pull/4721))
- Add Multiplatform Nightly Docker Image ([PR #4731](https://github.com/ponylang/ponyc/pull/4731))

### Changed

- Drop Ubuntu 20.04 Support ([PR #4693](https://github.com/ponylang/ponyc/pull/4693))
- Don't set gold as the default ponyc linker on Linux ([PR #4704](https://github.com/ponylang/ponyc/pull/4704))
- Update to LLVM 18.1.8 ([PR #4701](https://github.com/ponylang/ponyc/pull/4701))
- Update Pony nightly musl Docker image to Alpine 3.21 ([PR #4745](https://github.com/ponylang/ponyc/pull/4745))
- Stop building Windows container images ([PR #4746](https://github.com/ponylang/ponyc/pull/4746))
- Stop building glibc based ponyc images ([PR #4747](https://github.com/ponylang/ponyc/pull/4747))

## [0.59.0] - 2025-04-26

### Fixed

- Prevent memory explosion when using ponynoblock in some programs ([PR #4666](https://github.com/ponylang/ponyc/pull/4666))
- Make GC for an actor more aggressive if an actor GC frees many refs ([PR #4662](https://github.com/ponylang/ponyc/pull/4662))

### Added

- Add ability to trace runtime events in chromium json format ([PR #4649](https://github.com/ponylang/ponyc/pull/4649))

### Changed

- Make pony programs exit on an unrecognized pony runtime option ([PR #4622](https://github.com/ponylang/ponyc/pull/4622))
- Update to LLVM 17.0.1 ([PR #4680](https://github.com/ponylang/ponyc/pull/4680))

## [0.58.13] - 2025-03-09

### Fixed

- Make sure systematic testing doesn't switch to suspended thread ([PR #4647](https://github.com/ponylang/ponyc/pull/4647))
- Fix race condition in epoll ASIO system ([PR #4658](https://github.com/ponylang/ponyc/pull/4658))

## [0.58.12] - 2025-03-01

### Fixed

- Don't duplicate match checks for inherited trait bodies ([PR #4628](https://github.com/ponylang/ponyc/pull/4628))
- Don't duplicate visibility tests for inherited trait bodies ([PR #4640](https://github.com/ponylang/ponyc/pull/4640))

## [0.58.11] - 2025-02-22

### Fixed

- Fix use-after-free triggered by fast actor reaping when the cycle detector is active ([PR #4616](https://github.com/ponylang/ponyc/pull/4616))
- Fix incorrect printing of runtime stats ([PR #4620](https://github.com/ponylang/ponyc/pull/4620))
- Fix memory leak ([PR #4621](https://github.com/ponylang/ponyc/pull/4621))
- Fix being unable to compile programs that use runtime info on Windows ([PR #4625](https://github.com/ponylang/ponyc/pull/4625))

## [0.58.10] - 2025-02-01

### Fixed

- Make sure scheduler threads don't ACK the quiescence protocol CNF messages if they have an actor waiting to be run ([PR #4583](https://github.com/ponylang/ponyc/pull/4583))
- Apply default options for a CLI parent command when a sub command is parsed ([PR #4593](https://github.com/ponylang/ponyc/pull/4593))
- Fix compiler crash from `match` with extra parens around `let` in tuple ([PR #4595](https://github.com/ponylang/ponyc/pull/4595))
- Fix soundness problem when matching `iso` variables ([PR #4588](https://github.com/ponylang/ponyc/pull/4588))

### Changed

- Change stack_depth_t to size_t on OpenBSD ([PR #4575](https://github.com/ponylang/ponyc/pull/4575))

## [0.58.9] - 2024-12-29

### Fixed

- Fixed an issue that caused the `actor_pinning` documentation to not be built

## [0.58.8] - 2024-12-27

### Fixed

- Fix rare termination logic failures that could result in early shutdown ([PR #4556](https://github.com/ponylang/ponyc/pull/4556))

### Added

- Add Fedora 41 as a supported platform ([PR #4557](https://github.com/ponylang/ponyc/pull/4557))
- Add support for pinning actors to a dedicated scheduler thread ([PR #4547](https://github.com/ponylang/ponyc/pull/4547))

### Changed

- Drop Fedora 39 support ([PR #4558](https://github.com/ponylang/ponyc/pull/4558))
- Update Pony musl Docker images to Alpine 3.20 ([PR #4562](https://github.com/ponylang/ponyc/pull/4562))

## [0.58.7] - 2024-11-30

### Fixed

- Correctly find custom-built `llc` ([PR #4537](https://github.com/ponylang/ponyc/pull/4537))
- Fix buffer out of bounds access issue ([PR #4540](https://github.com/ponylang/ponyc/pull/4540))
- Fix bug in ASIO shutdown ([PR #4548](https://github.com/ponylang/ponyc/pull/4548))
- Fix early quiescence/termination bug ([PR #4550](https://github.com/ponylang/ponyc/pull/4550))

### Changed

- Recycle actor heap chunks after GC instead of returning to pool ([PR #4531](https://github.com/ponylang/ponyc/pull/4531))

## [0.58.6] - 2024-10-16

### Fixed

- Fix use after free bug in actor heap finalisation that can lead to a segfault ([PR #4522](https://github.com/ponylang/ponyc/pull/4522))
- Make heap small chunk size setting logic more precise/correct ([PR #4527](https://github.com/ponylang/ponyc/pull/4527))

## [0.58.5] - 2024-06-01

### Changed

- Update the base image for our ponyc images ([PR #4515](https://github.com/ponylang/ponyc/pull/4515))

## [0.58.4] - 2024-05-01

### Fixed

- Fix compiler crash ([PR #4505](https://github.com/ponylang/ponyc/pull/4505))
- Fix generation of invalid LLVM IR  ([PR #4506](https://github.com/ponylang/ponyc/pull/4506))

### Added

- Add prebuilt ponyc binaries for Ubuntu 24.04 ([PR #4508](https://github.com/ponylang/ponyc/pull/4508))

## [0.58.3] - 2024-03-30

### Fixed

- Fix bug in documentation generation ([PR #4502](https://github.com/ponylang/ponyc/pull/4502))

## [0.58.2] - 2024-02-24

### Fixed

- Fix for potential memory corruption in `Array.copy_to` ([PR #4490](https://github.com/ponylang/ponyc/pull/4490))
- Fix bug when serializing bare lambdas ([PR #4486](https://github.com/ponylang/ponyc/pull/4486))

### Added

- Add Fedora 39 as a supported platform ([PR #4485](https://github.com/ponylang/ponyc/pull/4485))
- Add MacOS on Apple Silicon as a supported platform ([PR #4487](https://github.com/ponylang/ponyc/pull/4487))
- Add constrained_types package to the standard library ([PR #4493](https://github.com/ponylang/ponyc/pull/4493))

## [0.58.1] - 2024-01-27

### Fixed

- Fix missing "runtime_info" package documentation ([PR #4476](https://github.com/ponylang/ponyc/pull/4476))
- Use the correct LLVM intrinsics for `powi` on *nix. ([PR #4481](https://github.com/ponylang/ponyc/pull/4481))

## [0.58.0] - 2023-11-24

### Changed

- Disallow `return` at the end of a `with` block ([PR #4467](https://github.com/ponylang/ponyc/pull/4467))
- Make the `verify` pass on by default ([PR #4036](https://github.com/ponylang/ponyc/pull/4036))

## [0.57.1] - 2023-10-29

### Fixed

- Fix compiling Pony programs on X86 MacOS when XCode 15 is the linker ([PR #4466](https://github.com/ponylang/ponyc/pull/4466))

## [0.57.0] - 2023-10-08

### Fixed

- Fix broken DTrace support ([PR #4453](https://github.com/ponylang/ponyc/pull/4453))
- Fix compilation error when building with pool_memalign in release mode ([PR #4455](https://github.com/ponylang/ponyc/pull/4455))
- Fix compiler bug that allows an unsafe data access pattern ([PR #4458](https://github.com/ponylang/ponyc/pull/4458))

### Changed

- Fix compiler bug that allows an unsafe data access pattern ([PR #4458](https://github.com/ponylang/ponyc/pull/4458))

## [0.56.2] - 2023-09-16

### Added

- "No op" release to get Windows release out

## [0.56.1] - 2023-09-16

### Fixed

- Fix "double socket close" issue with Windows version of TCPConnection ([PR #4437](https://github.com/ponylang/ponyc/pull/4437))

## [0.56.0] - 2023-08-30

### Fixed

- Avoid hangs in async pony_check properties when using actions ([PR #4405](https://github.com/ponylang/ponyc/pull/4405))

### Added

- Add macOS on Intel as fully supported platform ([PR #4390](https://github.com/ponylang/ponyc/pull/4390))

### Changed

- Drop support for Alpine versions prior to 3.17 ([PR #4407](https://github.com/ponylang/ponyc/pull/4407))
- Update Pony musl Docker images to Alpine 3.18 ([PR #4407](https://github.com/ponylang/ponyc/pull/4407))
- Drop FreeBSD as a supported platform ([PR #4382](https://github.com/ponylang/ponyc/pull/4382))
- Drop macOS on Apple Silicon as a fully supported platform ([PR #4403](https://github.com/ponylang/ponyc/pull/4403))

## [0.55.1] - 2023-08-16

### Fixed

- Fix broken linking when using a sanitizer ([PR #4393](https://github.com/ponylang/ponyc/pull/4393))
- Fix memory errors with some `--debug` program builds ([PR #4372](https://github.com/ponylang/ponyc/pull/4372))

### Changed

- Stop putting `stable` in ponyc Docker images ([PR #4353](https://github.com/ponylang/ponyc/pull/4353))
- Move heap ownership info from chunk to pagemap ([PR #4371](https://github.com/ponylang/ponyc/pull/4371))

## [0.55.0] - 2023-05-27

### Changed

- Change supported MacOS version from Monterey to Ventura ([PR #4349](https://github.com/ponylang/ponyc/pull/4349))
- Fix a possible resource leak with `with` blocks ([PR #4347](https://github.com/ponylang/ponyc/pull/4347))
- Drop Ubuntu 18.04 support ([PR #4351](https://github.com/ponylang/ponyc/pull/4351))

## [0.54.1] - 2023-04-12

### Fixed

- Fix bug in HeapToStack optimization pass ([PR #4341](https://github.com/ponylang/ponyc/pull/4341))

### Changed

- LLVM 15 ([PR #4327](https://github.com/ponylang/ponyc/pull/4327))

## [0.54.0] - 2023-02-27

### Fixed

- Remove ambiguity from "not safe to write" compiler error message ([PR #4299](https://github.com/ponylang/ponyc/pull/4299))
- Fix waiting on Windows to be sure I/O events can still come in. ([PR #4325](https://github.com/ponylang/ponyc/pull/4325))

### Added

- Create libponyc-standalone on MacOS ([PR #4303](https://github.com/ponylang/ponyc/pull/4303))
- Build ponyc-standalone.lib for windows ([PR #4307](https://github.com/ponylang/ponyc/pull/4307))

### Changed

- Update DTrace probes ([PR #4302](https://github.com/ponylang/ponyc/pull/4302))
- Stop building the "x86-64-unknown-linux-gnu" ponyc package ([PR #4312](https://github.com/ponylang/ponyc/pull/4312))
- Remove json package from the standard library ([PR #4323])(https://github.com/ponylang/ponyc/pull/4323)

## [0.53.0] - 2023-01-04

### Fixed

- Fix infinite loop in compiler ([PR #4293](https://github.com/ponylang/ponyc/pull/4293))
- Fix compiler segfault caused by infinite recursion ([PR #4292](https://github.com/ponylang/ponyc/pull/4292))
- Fix runtime segfault ([PR #4294](https://github.com/ponylang/ponyc/pull/4294))

### Changed

- Implement empty ranges RFC ([PR #4280](https://github.com/ponylang/ponyc/pull/4280))

## [0.52.5] - 2022-12-30

### Fixed

- Fix compiler crash introduced in #4283 ([PR #4288](https://github.com/ponylang/ponyc/pull/4288))

## [0.52.4] - 2022-12-29

### Fixed

- Fix an assert in `call.c` when checking an invalid argument for autorecover ([PR #4278](https://github.com/ponylang/ponyc/pull/4278))
- Fix an issue with infinite loops while typechecking some expressions ([PR #4274](https://github.com/ponylang/ponyc/pull/4274))
- Fix soundness bug introduced in Pony 0.51.2 ([PR #4283](https://github.com/ponylang/ponyc/pull/4283))

## [0.52.3] - 2022-12-16

### Fixed

- Fix segfault caused by unsafe garbage collection optimization ([PR #4256](https://github.com/ponylang/ponyc/pull/4256))
- Fix incorrectly implemented PR #4243 ([PR #4276](https://github.com/ponylang/ponyc/pull/4276))

### Changed

- Remove macOS on Intel as a supported platform ([PR #4270](https://github.com/ponylang/ponyc/pull/4270))

## [0.52.2] - 2022-12-01

### Fixed

- Fix multiple races within actor/cycle detector interactions ([PR #4251](https://github.com/ponylang/ponyc/pull/4251))
- Fix crash when calling `(this.)create()` ([PR #4263](https://github.com/ponylang/ponyc/pull/4263))

### Added

- Don't include "home file" in documentation search ([PR #4243](https://github.com/ponylang/ponyc/pull/4243))
- Add support for erase left and erase line in term.ANSI ([PR #4246](https://github.com/ponylang/ponyc/pull/4246))

### Changed

- Improve TCP backpressure handling on Windows ([PR #4252](https://github.com/ponylang/ponyc/pull/4252))
- Update supported FreeBSD to 13.1 ([PR #4185](https://github.com/ponylang/ponyc/pull/4185))
- Drop Rocky 8 support ([PR #4262](https://github.com/ponylang/ponyc/pull/4262))

## [0.52.1] - 2022-11-14

### Added

- Update docgen to generate source files that are ignored ([PR #4239](https://github.com/ponylang/ponyc/pull/4239))

## [0.52.0] - 2022-11-10

### Fixed

- Avoid fairly easy to trigger overflow in Windows Time.nanos code ([PR #4227](https://github.com/ponylang/ponyc/pull/4227))
- Fix incorrect interaction between String/Array reserve and Pointer realloc ([PR #4223](https://github.com/ponylang/ponyc/pull/4223))
- Fix broken documentation generation on Windows ([PR #4226](https://github.com/ponylang/ponyc/pull/4226))

### Changed

- Sort package types in documentation ([PR #4228](https://github.com/ponylang/ponyc/pull/4228))
- Adapt documentation generation to use the mkdocs material theme ([PR #4226](https://github.com/ponylang/ponyc/pull/4226)

## [0.51.4] - 2022-10-29

### Fixed

- Fix broken readline package ([PR #4199](https://github.com/ponylang/ponyc/pull/4199))

## [0.51.3] - 2022-10-02

### Fixed

- Fix bug in `StdStream.print` ([PR #4180](https://github.com/ponylang/ponyc/pull/4180))
- Fix identity comparison check with desugared creations ([PR #4182](https://github.com/ponylang/ponyc/pull/4182))

## [0.51.2] - 2022-08-26

### Fixed

- Fix for crash when methods with default private type params in remote packages are called  ([PR #4167](https://github.com/ponylang/ponyc/pull/4167))
- Fix incorrect atomics usage ([PR #4159](https://github.com/ponylang/ponyc/pull/4159))

### Added

- Auto-recover constructor expressions ([PR #4124](https://github.com/ponylang/ponyc/pull/4124))
- Support for RISC-V ([PR #3435](https://github.com/ponylang/ponyc/pull/3435))
- Enhance runtime stats tracking ([PR #4144](https://github.com/ponylang/ponyc/pull/4144))

## [0.51.1] - 2022-06-29

### Fixed

- Fix String.f32 and String.f64 errors with non null terminated strings ([PR #4132](https://github.com/ponylang/ponyc/pull/4132))
- Fix for infinite Ranges ([PR #4127](https://github.com/ponylang/ponyc/pull/4127))
- Ensure reachability of types returned by FFI calls ([PR #4149](https://github.com/ponylang/ponyc/pull/4149))
- Support void* (Pointer[None]) parameters in bare lambdas and functions ([PR #4152](https://github.com/ponylang/ponyc/pull/4152))

### Added

- Avoid clearing chunks at start of GC ([PR #4143](https://github.com/ponylang/ponyc/pull/4143))
- Systematic testing for the runtime ([PR #4140](https://github.com/ponylang/ponyc/pull/4140))

### Changed

- Update to basing musl images off of Alpine 3.16 ([PR #4139](https://github.com/ponylang/ponyc/pull/4139))

## [0.51.0] - 2022-05-29

### Fixed

- Disable incorrect runtime assert for ASIO thread shutdown. ([PR #4122](https://github.com/ponylang/ponyc/pull/4122))

### Added

- Add prebuilt ponyc releases on MacOS for Apple Silicon ([PR #4119](https://github.com/ponylang/ponyc/pull/4119))

### Changed

- Update base image for glibc Linux docker images ([PR #4100](https://github.com/ponylang/ponyc/pull/4100))
- Update LLVM to 14.0.3 ([PR #4055](https://github.com/ponylang/ponyc/pull/4055))
- Don't use "mostly debug runtime" with release configurations ([PR #4112](https://github.com/ponylang/ponyc/pull/4112))

## [0.50.0] - 2022-04-30

### Fixed

- Fix crash with exhaustive match and generics ([PR #4057](https://github.com/ponylang/ponyc/pull/4057))
- Fix parameter names not being checked ([PR #4061](https://github.com/ponylang/ponyc/pull/4061))
- Fix compiler crash in HeapToStack optimization pass ([PR #4067](https://github.com/ponylang/ponyc/pull/4067))
- Strengthen the ordering for some atomic operations ([PR #4083](https://github.com/ponylang/ponyc/pull/4083))
- Fix a runtime fault for Windows IOCP w/ memtrack messages. ([PR #4094](https://github.com/ponylang/ponyc/pull/4094))

### Added

- Allow to override the return type of FFI functions ([PR #4060](https://github.com/ponylang/ponyc/pull/4060))
- Add prebuilt ponyc releases for Ubuntu 22.04 ([PR #4097](https://github.com/ponylang/ponyc/pull/4097))

### Changed

- Don't allow FFI calls in default methods or behaviors ([PR #4065](https://github.com/ponylang/ponyc/pull/4065))

## [0.49.1] - 2022-03-13

### Fixed

- Ban unstable variables ([PR #4018](https://github.com/ponylang/ponyc/pull/4018))

## [0.49.0] - 2022-02-26

### Fixed

- Add workaround for compiler assertion failure in Promise.flatten_next ([PR #3991](https://github.com/ponylang/ponyc/pull/3991))
- Take exhaustive match into account when checking for field initialization ([PR #4006](https://github.com/ponylang/ponyc/pull/4006))
- Fix compiler crash related to using tuples as a generic constraint ([PR #4005](https://github.com/ponylang/ponyc/pull/4005))
- Fix incorrect "field not initialized" error with while/else ([PR #4009](https://github.com/ponylang/ponyc/pull/4009))
- Fix incorrect "field not initialized" error with try/else ([PR #4011](https://github.com/ponylang/ponyc/pull/4011))
- Fix compiler crash related to using tuples in a union as a generic constraint ([PR #4017](https://github.com/ponylang/ponyc/pull/4017))
- Fix incorrect code returned by ANSI.erase ([PR #4022](https://github.com/ponylang/ponyc/pull/4022))
- Fix the signature of Iter's map_stateful/map to not require ephemerals ([PR #4026](https://github.com/ponylang/ponyc/pull/4026))
- Use symbol table from definition scope when looking up references from default method bodies ([PR #4027](https://github.com/ponylang/ponyc/pull/4027))
- Fix LLVM IR verification error found via PonyCheck ([PR #4039](https://github.com/ponylang/ponyc/pull/4039))
- Fix failed initialization bug in Process Monitor ([PR #4043](https://github.com/ponylang/ponyc/pull/4043))

### Added

- Add LeastCommonMultiple and GreatestCommonDivisor to math package ([PR #4001](https://github.com/ponylang/ponyc/pull/4001))
- Add PonyCheck to standard library ([PR #4034](https://github.com/ponylang/ponyc/pull/4034))

### Changed

- Reimplement `with` ([PR #4024](https://github.com/ponylang/ponyc/pull/4024))
- Remove `logger` package from the standard library ([PR #4035](https://github.com/ponylang/ponyc/pull/4035))
- Rename `ponybench` to match standard naming conventions. ([PR #4033](https://github.com/ponylang/ponyc/pull/4033))
- Change the standard library pattern for object capabilities ([PR #4031](https://github.com/ponylang/ponyc/pull/4031))
- Update Windows version used as the base for Windows images ([PR #4044](https://github.com/ponylang/ponyc/pull/4044))
- Rename `ponytest` package to conform to naming standards ([PR #4032](https://github.com/ponylang/ponyc/pull/4032))

## [0.48.0] - 2022-02-08

### Fixed

- Fix runtime crash when tracing class iso containing struct val ([PR #3993](https://github.com/ponylang/ponyc/pull/3993))

### Added

- Add a pony primitive that exposes scheduler information ([PR #3984](https://github.com/ponylang/ponyc/pull/3984))
- Expose additional scheduler info via the runtime_info package ([PR #3988](https://github.com/ponylang/ponyc/pull/3988))
- Add additional methods to itertools ([PR #3992](https://github.com/ponylang/ponyc/pull/3992))

### Changed

- Stop creating prebuilt ponyc releases for Ubuntu 21.04 ([PR #3990](https://github.com/ponylang/ponyc/pull/3990))
- Revert "prevent non-opaque structs from being used as behaviour parameters" ([PR #3995](https://github.com/ponylang/ponyc/pull/3995))
- Update LLVM to 13.0.1 ([PR #3994](https://github.com/ponylang/ponyc/pull/3994))
- Remove out parameter from `pony_os_stdin_read` ([PR #4000](https://github.com/ponylang/ponyc/pull/4000))

## [0.47.0] - 2022-02-02

### Fixed

- Fix return checking in behaviours and constructors ([PR #3971](https://github.com/ponylang/ponyc/pull/3971))
- Fix issue that could lead to a muted actor being run ([PR #3974](https://github.com/ponylang/ponyc/pull/3974))
- Fix loophole that allowed interfaces to be used to violate encapsulation ([PR #3973](https://github.com/ponylang/ponyc/pull/3973))
- Fix compiler assertion failure when assigning error to a variable ([PR #3980](https://github.com/ponylang/ponyc/pull/3980))

### Added

- Add "nodoc" annotation ([PR #3978](https://github.com/ponylang/ponyc/pull/3978))

### Changed

- Remove simplebuiltin compiler option ([PR #3965](https://github.com/ponylang/ponyc/pull/3965))
- Remove library mode option from ponyc ([PR #3975](https://github.com/ponylang/ponyc/pull/3975))
- Change `builtin/AsioEventNotify` from an interface to a trait ([PR #3973](https://github.com/ponylang/ponyc/pull/3973))
- Don't allow interfaces to have private methods ([PR #3973](https://github.com/ponylang/ponyc/pull/3973))
- Remove hack that prevented documentation generation for "test classes" ([PR #3978](https://github.com/ponylang/ponyc/pull/3978))

## [0.46.0] - 2022-01-16

### Changed

- Stop creating CentOS 8 prebuilt ponyc releases ([PR #3955](https://github.com/ponylang/ponyc/pull/3955))
- Hide C header implementation details related to actor pad size. ([PR #3960](https://github.com/ponylang/ponyc/pull/3960))
- Change type of Env.root to AmbientAuth ([PR #3962](https://github.com/ponylang/ponyc/pull/3962))

## [0.45.2] - 2021-12-31

### Fixed

- Clarify wording for some subtyping errors ([PR #3933](https://github.com/ponylang/ponyc/pull/3933))
- Fix inability to fully build pony on Raspberry PI 4's with 64-bit Raspbian ([PR #3949](https://github.com/ponylang/ponyc/pull/3949))

### Added

- Add build instructions for 64-bit Raspbian ([PR #3880](https://github.com/ponylang/ponyc/pull/3880))

## [0.45.1] - 2021-12-02

### Fixed

- Fix underlying time source for Time.nanos() on macOS ([PR #3921](https://github.com/ponylang/ponyc/pull/3921))
- Fix `cli` package from mangling option arguments with equal signs ([PR #3925](https://github.com/ponylang/ponyc/pull/3925))

## [0.45.0] - 2021-11-01

### Fixed

- Fix erratic cycle detector triggering on some Arm systems ([PR #3854](https://github.com/ponylang/ponyc/pull/3854))
- Fix non-release build crashes on Arm ([PR #3860](https://github.com/ponylang/ponyc/pull/3860))
- Fix major source of runtime instability on non-x86 based platforms ([PR #3871](https://github.com/ponylang/ponyc/pull/3871))
- Fix segfaults with debug mode code on 64-bit Arm ([PR #3875](https://github.com/ponylang/ponyc/pull/3875))
- Fix incorrect version in nightly ponyc builds ([PR #3895](https://github.com/ponylang/ponyc/pull/3895))

### Added

- Add Ubuntu 21.04 nightly builds and releases builds ([PR #3866](https://github.com/ponylang/ponyc/pull/3866))
- Add 64-bit Arm (Graviton) as a supported platform ([PR #3876](https://github.com/ponylang/ponyc/pull/3876))
- Add build instructions for 32-bit Raspbian ([PR #3879](https://github.com/ponylang/ponyc/pull/3879))
- Add Apple Silicon as a supported platform ([PR #3883](https://github.com/ponylang/ponyc/pull/3883))

### Changed

- Remove options package ([PR #3844](https://github.com/ponylang/ponyc/pull/3844))
- Update to LLVM 13.0.0 ([PR #3837](https://github.com/ponylang/ponyc/pull/3837))

## [0.44.0] - 2021-09-03

### Fixed

- Fix a compile-time crash related to Pony-specific optimizations. ([PR #3831](https://github.com/ponylang/ponyc/pull/3831))

### Changed

- Update FilePath constructors to allow a non-partial way to create a FilePath ([PR #3819](https://github.com/ponylang/ponyc/pull/3819))

## [0.43.2] - 2021-08-28

### Fixed

- Clean up child process exits on Windows ([PR #3817](https://github.com/ponylang/ponyc/pull/3817))
- Cleanup and fixes for Windows sockets ([PR #3816](https://github.com/ponylang/ponyc/pull/3816))
- Stop standalone libponyc from needing zlib ([PR #3827](https://github.com/ponylang/ponyc/pull/3827))

## [0.43.1] - 2021-08-03

### Fixed

- Fixed Makefile for FreeBSD ([PR #3808](https://github.com/ponylang/ponyc/pull/3808))

### Added

- Add FileMode.u32 ([PR #3809](https://github.com/ponylang/ponyc/pull/3809))
- Add FileMode.u32 ([PR #3810](https://github.com/ponylang/ponyc/pull/3810))
- Make working with promises of promises easier  ([PR #3813](https://github.com/ponylang/ponyc/pull/3813))

## [0.43.0] - 2021-07-14

### Fixed

- Fix OOM on MacOS when using xcode 12.5 ([PR #3793](https://github.com/ponylang/ponyc/pull/3793))
- Fix MacOS version mismatch warnings when linking Pony programs ([PR #3798](https://github.com/ponylang/ponyc/pull/3798))
- Fix the calculation of "is prime" for numbers after 1321. ([PR #3799](https://github.com/ponylang/ponyc/pull/3799))
- Prevent non-opaque structs from being used as behaviour parameters ([PR #3781](https://github.com/ponylang/ponyc/pull/3781))

### Added

- Add support for prebuilt Rocky Linux versions ([PR #3783](https://github.com/ponylang/ponyc/pull/3783))

### Changed

- Update to LLVM 12.0.1 ([PR #3745](https://github.com/ponylang/ponyc/pull/3745))

## [0.42.0] - 2021-07-07

### Fixed

- Fix bug where Flags.remove could set flags in addition to unsetting them ([PR #3777](https://github.com/ponylang/ponyc/pull/3777))

### Added

- Allow Flags instances to be created with a set bit encoding ([PR #3778](https://github.com/ponylang/ponyc/pull/3778))

### Changed

- Don't allow PONYPATH to override standard library ([PR #3780](https://github.com/ponylang/ponyc/pull/3780))

## [0.41.2] - 2021-06-29

### Fixed

- Fix "iftype" expressions not being usable in lambdas or object literals ([PR #3763](https://github.com/ponylang/ponyc/pull/3763))
- Fix code generation for variadic FFI functions on arm64 ([PR #3768](https://github.com/ponylang/ponyc/pull/3768))

## [0.41.1] - 2021-05-22

### Fixed

- Fix NullablePointer type constraint check being omitted in FFI declarations ([PR #3758](https://github.com/ponylang/ponyc/pull/3758))

## [0.41.0] - 2021-05-07

### Fixed

- Change to Steed's model of subtyping ([PR #3643](https://github.com/ponylang/ponyc/pull/3643))
- Fix memory corruption with Array.chop and String.chop ([PR #3755](https://github.com/ponylang/ponyc/pull/3755))

### Changed

- Improve error message for match on structs ([PR #3746](https://github.com/ponylang/ponyc/pull/3746))
- RFC 68: Mandatory FFI declarations ([PR #3739](https://github.com/ponylang/ponyc/pull/3739))
- Change return type of String.add to String iso^ ([PR #3752](https://github.com/ponylang/ponyc/pull/3752))
- Improve error message on destructuring of non-tuple types ([PR #3753](https://github.com/ponylang/ponyc/pull/3753))

## [0.40.0] - 2021-05-01

### Fixed

- Use built-in offset argument to cpointer ([PR #3741](https://github.com/ponylang/ponyc/pull/3741))

### Added

- Add `IsPrime` checker to `math` package ([PR #3738](https://github.com/ponylang/ponyc/pull/3738))

### Changed

- Change supported FreeBSD to 13.0 ([PR #3743](https://github.com/ponylang/ponyc/pull/3743))

## [0.39.1] - 2021-03-29

### Fixed

- Fix compiler crash related to type parameter references ([PR #3725](https://github.com/ponylang/ponyc/pull/3725))
- Fix early pipe shutdown with Windows ProcessMonitor ([PR #3726](https://github.com/ponylang/ponyc/pull/3726))
- Fix literal inference through partial function ([PR #3729](https://github.com/ponylang/ponyc/pull/3729))

## [0.39.0] - 2021-02-27

### Fixed

- Fix calculation of # CPU cores (FreeBSD/DragonFly) ([PR #3707](https://github.com/ponylang/ponyc/pull/3707))
- Fix partial FFI declarations ignoring partial annotation ([PR #3713](https://github.com/ponylang/ponyc/pull/3713))
- Fix building ponyc on DragonFly BSD ([PR #3676](https://github.com/ponylang/ponyc/pull/3676))
- Fix symbol table patching for overriding default methods ([PR #3719](https://github.com/ponylang/ponyc/pull/3719))
- Fix tuple related compiler segfaults ([PR #3723](https://github.com/ponylang/ponyc/pull/3723))

### Added

- Create a standalone libponyc on Linux ([PR #3716](https://github.com/ponylang/ponyc/pull/3716))

### Changed

- Update supported FreeBSD to 12.2 ([PR #3706](https://github.com/ponylang/ponyc/pull/3706))

## [0.38.3] - 2021-01-29

### Fixed

- Fix memory safety problem with Array.from_cpointer ([PR #3675](https://github.com/ponylang/ponyc/pull/3675))
- Fix bad package names in generated documentation ([PR #3700](https://github.com/ponylang/ponyc/pull/3700))

## [0.38.2] - 2020-12-26

### Fixed

- Fix race conditions that can lead to a segfault ([PR #3667](https://github.com/ponylang/ponyc/pull/3667))
- Fix compiler crash when an if block ends with an assignment that has no result value. ([PR #3670](https://github.com/ponylang/ponyc/pull/3670))
- Fix link errors on macOS Big Sur ([PR #3686](https://github.com/ponylang/ponyc/pull/3686))
- Fix unhandled null pointer returning from os_addrinfo_intern ([PR #3687](https://github.com/ponylang/ponyc/pull/3687))

## [0.38.1] - 2020-09-26

### Fixed

- Fix race condition in cycle detector block sent handling ([PR #3666](https://github.com/ponylang/ponyc/pull/3666))

## [0.38.0] - 2020-09-24

### Fixed

- Fix build failure under GCC 10.2 ([PR #3630](https://github.com/ponylang/ponyc/pull/3630))
- Fix building libs with Visual Studio 16.7 ([PR #3635](https://github.com/ponylang/ponyc/pull/3635))
- Fix missing Makefile lines to re-enable multiple `use=` options ([PR #3637](https://github.com/ponylang/ponyc/pull/3637))
- Consistent handling of  function calls in consume expressions ([PR #3647](https://github.com/ponylang/ponyc/pull/3647))
- Speed up cycle detector reaping some actors ([PR #3649](https://github.com/ponylang/ponyc/pull/3649))
- Prevent compiler crashes on certain `consume` expressions ([PR #3650](https://github.com/ponylang/ponyc/pull/3650))
- Fix soundness problem with Array.chop ([PR #3657](https://github.com/ponylang/ponyc/pull/3657))
- Allow for building on DragonFlyBSD again ([PR #3654](https://github.com/ponylang/ponyc/pull/3654))

### Added

- Add prebuilt ponyc binaries for CentOS 8 ([PR #3629](https://github.com/ponylang/ponyc/pull/3629))
- Add prebuilt ponyc binaries for Ubuntu 20.04 ([PR #3632](https://github.com/ponylang/ponyc/pull/3632))
- Improvements to garbage collection of short-lived actors ([PR #3653](https://github.com/ponylang/ponyc/pull/3653))

### Changed

- Make Range.next() partial ([PR #3639](https://github.com/ponylang/ponyc/pull/3639))

## [0.37.0] - 2020-08-28

### Fixed

- Fix unsound return types being allowed for autorecover ([PR #3595](https://github.com/ponylang/ponyc/pull/3595))
- Fix compile error with GCC 8.3 ([PR #3618](https://github.com/ponylang/ponyc/pull/3618))
- Always allow field access for objects defined inside a recover block ([PR #3606](https://github.com/ponylang/ponyc/pull/3606))

### Changed

- Update to basing musl images off of Alpine 3.12 ([PR #3609](https://github.com/ponylang/ponyc/pull/3609))
- Revert "Implement RFC0067" ([PR #3619](https://github.com/ponylang/ponyc/pull/3619))

## [0.36.0] - 2020-07-31

### Fixed

- Compile fix for the latest MSVC compiler (MSVC 19.26.28806.0, from Visual Studio 16.6.2) ([PR #3576](https://github.com/ponylang/ponyc/pull/3576))
- Fix with expressions using tuple destructuring. ([PR #3586](https://github.com/ponylang/ponyc/pull/3586))
- Fix typeparam check endless recursion ([PR #3589](https://github.com/ponylang/ponyc/pull/3589))
- Force removing read-only files on Windows with `FilePath.remove()` ([PR #3588](https://github.com/ponylang/ponyc/pull/3588))

### Added

- Added vs2019 preview support for building ponyc ([PR #3587](https://github.com/ponylang/ponyc/pull/3587))
- Implement RFC 66: Iter maybe ([PR #3603](https://github.com/ponylang/ponyc/pull/3603))

### Changed

- Change trn->trn to box to fix a soundness hole ([PR #3591](https://github.com/ponylang/ponyc/pull/3591))
- Add LogLevel as argument to LogFormatter ([PR #3597](https://github.com/ponylang/ponyc/pull/3597))

## [0.35.1] - 2020-05-13

### Fixed

- Fix incorrect Windows process waiting ([PR #3559](https://github.com/ponylang/ponyc/pull/3559))

### Changed

- Rename FreeBSD artifacts ([PR #3556](https://github.com/ponylang/ponyc/pull/3556))

## [0.35.0] - 2020-05-11

### Fixed

- Fix CommandParser incorrectly handling multiple end-of-option delimiters ([PR #3541](https://github.com/ponylang/ponyc/pull/3541))
- Correctly report process termination status in ProcessNotify.dispose() ([PR #3419](https://github.com/ponylang/ponyc/pull/3419))
- Ensure non-blocking process wait and correctly report process exit status ([PR #3419](https://github.com/ponylang/ponyc/pull/3419))
- Fix atomics usage related to actor muting for ARM ([PR #3552](https://github.com/ponylang/ponyc/pull/3552))

### Added

- Add Ubuntu18.04 builds ([PR #3545](https://github.com/ponylang/ponyc/pull/3545))

### Changed

- Ensure that waiting on a child process when using ProcessMonitor is non-blocking ([PR #3419](https://github.com/ponylang/ponyc/pull/3419))

## [0.34.1] - 2020-05-07

### Fixed

- Fix unneeded dependency on Linux glibc systems ([PR #3538](https://github.com/ponylang/ponyc/pull/3538))

## [0.34.0] - 2020-05-03

### Added

- Build Docker images for windows builds ([PR #3492](https://github.com/ponylang/ponyc/pull/3492))
- Added support for VS Preview ([PR #3487](https://github.com/ponylang/ponyc/pull/3487))
- Add nightly FreeBSD 12.1 builds ([PR #3502](https://github.com/ponylang/ponyc/pull/3502))
- Add OSSockOpt constants added by Linux 5.1 kernel ([PR #3515](https://github.com/ponylang/ponyc/pull/3515))
- Add prebuilt FreeBSD 12.1 builds for releases ([PR #3525](https://github.com/ponylang/ponyc/pull/3525))

### Changed

- Build PonyC using CMake ([PR #3234](https://github.com/ponylang/ponyc/pull/3234))
- Update  supported FreeBSD version to 12.1 ([PR #3495](https://github.com/ponylang/ponyc/pull/3495))
- Make clang our default compiler on Linux, macOS, and FreeBSD ([PR #3506](https://github.com/ponylang/ponyc/pull/3506))
- schedule the cycle detector with higher priority using the inject queue ([PR #3507](https://github.com/ponylang/ponyc/pull/3507))
- Update glibc Docker image based to Ubuntu 20 ([PR #3522](https://github.com/ponylang/ponyc/pull/3522))
- Change supported Ubuntu version to Ubuntu 20 ([PR #3522](https://github.com/ponylang/ponyc/pull/3522))
- Let processmonitor chdir before exec ([PR #3530](https://github.com/ponylang/ponyc/pull/3530))
- Removed unused Unsupported error from ProcessMonitor([PR #3530](https://github.com/ponylang/ponyc/pull/3530))
- Update ProcessMonitor errors to contain error messages ([PR #3532](https://github.com/ponylang/ponyc/pull/3532))

## [0.33.2] - 2020-02-03

### Fixed

- fix cli issue when providing --help=false. ([PR #3442](https://github.com/ponylang/ponyc/pull/3442))
- Fix linker error when creating symlinks on Windows ([PR #3444](https://github.com/ponylang/ponyc/pull/3444))
- Fix "not match" and "not if" causing a syntax error ([PR #3449](https://github.com/ponylang/ponyc/pull/3449))

### Added

- LLVM 9.0.x support ([PR #3320](https://github.com/ponylang/ponyc/pull/3320))

### Changed

- Better error message for check_receiver_cap ([PR #3450](https://github.com/ponylang/ponyc/pull/3450))
- Improved error for undefined but used left side of declarations ([PR #3451](https://github.com/ponylang/ponyc/pull/3451))

## [0.33.1] - 2019-12-13

### Fixed

- Fix building ponyc with clang on Ubuntu ([PR #3378](https://github.com/ponylang/ponyc/pull/3378))
- Fix error using latest VS2019 to build ponyc ([PR #3369](https://github.com/ponylang/ponyc/pull/3369))

### Changed

- Update default LLVM 7.1.0 ([PR #3377](https://github.com/ponylang/ponyc/pull/3377))

## [0.33.0] - 2019-11-01

### Fixed

- Building ponyc with GCC 8+ ([PR #3345](https://github.com/ponylang/ponyc/pull/3345))

### Added

- Allow programmatic override of the default runtime options ([PR #3342](https://github.com/ponylang/ponyc/pull/3342))

### Changed

- `--ponythreads` has been renamed to `--ponymaxthreads` ([PR #3334](https://github.com/ponylang/ponyc/pull/3334))
- All `--pony*` options that accept a value, will be checked for minimal values ([PR #3303](https://github.com/ponylang/ponyc/pull/3317))
- Default to statically linking LLVM into ponyc ([PR #3355](https://github.com/ponylang/ponyc/pull/3355))

## [0.32.0] - 2019-09-29

### Added

- Allow fields to be `consume`d (sometimes) ([PR #3304](https://github.com/ponylang/ponyc/pull/3304))
- `--ponynoscale` option ([PR #3303](https://github.com/ponylang/ponyc/pull/3303))
- `--ponyhelp` option to compiled program ([PR #3312](https://github.com/ponylang/ponyc/pull/3312))

### Changed

- Rename MaybePointer to NullablePointer ([PR #3293](https://github.com/ponylang/ponyc/pull/3293))
- `--ponyminthreads` option can't be larger than `--ponythreads` ([PR #3303](https://github.com/ponylang/ponyc/pull/3303))
- `--ponythreads` option can't be larger than cores available ([PR #3303](https://github.com/ponylang/ponyc/pull/3303))

## [0.31.0] - 2019-08-31

### Fixed

- Fix static linking issue by changing the link order ([PR #3259](https://github.com/ponylang/ponyc/pull/3259))

### Added

- Add `--link-ldcmd` command line argument for overriding the `ld` command used for linking ([PR #3259](https://github.com/ponylang/ponyc/pull/3259))
- Make builds with `musl` on `glibc` systems possible ([PR #3263](https://github.com/ponylang/ponyc/pull/3263))
- Add `proxy_via(destination_host, destination_service)` to `TCPConnectionNotify` to allow TCP handlers to change the hostname & service from a TCPConnectionNotify before connecting ([PR #3230](https://github.com/ponylang/ponyc/pull/3230))
- Add `add` and `sub` to `collections/persistent/Map` ([PR #3275](https://github.com/ponylang/ponyc/pull/3275))

### Changed

- Remove unnecessary argument to `Map.sub` ([PR #3275](https://github.com/ponylang/ponyc/pull/3275))
- No longer supply AppImage as a release format ([PR #3288](https://github.com/ponylang/ponyc/pull/3288))

## [0.30.0] - 2019-07-27

### Fixed

- Fix `which dtrace` path check ([PR #3229](https://github.com/ponylang/ponyc/pull/3229))
- Fix segfault due to Cycle Detector viewref inconsistency ([PR #3254](https://github.com/ponylang/ponyc/pull/3254))

### Changed

- Make Map insertion functions total ([PR #3203](https://github.com/ponylang/ponyc/pull/3203))
- Stop building Tumbleweed packages for releases ([PR #3228](https://github.com/ponylang/ponyc/pull/3228))
- Stop creating Debian Buster releases ([PR #3227](https://github.com/ponylang/ponyc/pull/3227))
- Remove `glob` package from standard library ([PR #3220](https://github.com/ponylang/ponyc/pull/3220))
- Remove `regex` package from standard library ([PR #3218](https://github.com/ponylang/ponyc/pull/3218))
- Remove `crypto` package from standard library ([PR #3225](https://github.com/ponylang/ponyc/pull/3225))
- Remove `net/ssl` package from standard library ([PR #3225](https://github.com/ponylang/ponyc/pull/3225))

## [0.29.0] - 2019-07-06

### Fixed

- Do not permit leading zeros in JSON numbers ([PR #3167](https://github.com/ponylang/ponyc/pull/3167))
- Make reading via TCPConnection re-entrant safe ([PR #3175](https://github.com/ponylang/ponyc/pull/3175))
- Cleanup TCPConnection GC-safety mechanism for writev buffers ([PR #3177](https://github.com/ponylang/ponyc/pull/3177))
- Add SSL tests and fix some SSL related bugs ([PR #3174](https://github.com/ponylang/ponyc/pull/3174))
- Fix lib/llvm to support MacOS ([PR #3181](https://github.com/ponylang/ponyc/pull/3181))
- Close Denial of Service issue with TCPConnection.expect ([PR #3197](https://github.com/ponylang/ponyc/pull/3197))
- Fix return type checking to allow aliasing for non-ephemeral return types. ([PR #3201](https://github.com/ponylang/ponyc/pull/3201))

### Added

- Allow use of OpenSSL 1.1.1 when building Pony ([PR #3156](https://github.com/ponylang/ponyc/pull/3156))
- Add `pointer.offset` to get arbitrary pointer tags via offset ([PR #3177](https://github.com/ponylang/ponyc/pull/3177))
- Add DTrace/SystemTap probes for muted & unmuted events ([PR #3196](https://github.com/ponylang/ponyc/pull/3196))
- Add method to AsioEvent to see if an event is a oneshot ([PR #3198](https://github.com/ponylang/ponyc/pull/3198))

### Changed

- Do not permit leading zeros in JSON numbers ([PR #3167](https://github.com/ponylang/ponyc/pull/3167))
- Make TCPConnection yield on writes to not hog cpu ([PR #3176](https://github.com/ponylang/ponyc/pull/3176))
- Change how TCP connection reads data to improve performance ([PR #3178](https://github.com/ponylang/ponyc/pull/3178))
- Allow use of runtime TCP connect without ASIO one shot ([PR #3171](https://github.com/ponylang/ponyc/pull/3171))
- Simplify buffering in TCPConnection ([PR #3185](https://github.com/ponylang/ponyc/pull/3185))
- Allow for fine-grained control of yielding CPU in TCPConnection ([PR #3197](https://github.com/ponylang/ponyc/pull/3187))
- Make TCPConnection.expect partial ([PR #3197](https://github.com/ponylang/ponyc/pull/3197))

## [0.28.1] - 2019-06-01

### Fixed

- Don't turn off Epoll OneShot when resubscribing to events  ([PR #3136](https://github.com/ponylang/ponyc/pull/3136))
- Add unchop to array and unchop, repeat_str and mul to string ([PR #3155](https://github.com/ponylang/ponyc/pull/3155))
- Fix cycle detector issue with checking for blocked actors ([PR #3154](https://github.com/ponylang/ponyc/pull/3154))
- Wake up suspended scheduler threads if there is work for another one ([PR #3153](https://github.com/ponylang/ponyc/pull/3153))

### Added

- Add Docker image based on Alpine ([PR #3138](https://github.com/ponylang/ponyc/pull/3135))
- Added `XorOshiro128StarStar` and `SplitMix64` PRNGs. ([PR #3135](https://github.com/ponylang/ponyc/pull/3135))
- Added function `Random.int_unbiased`. ([PR #3135](https://github.com/ponylang/ponyc/pull/3135))
- Added `from_u64` constructor to 128 bit state PRNGs. ([PR #3135](https://github.com/ponylang/ponyc/pull/3135))
- Add unchop to array and unchop, repeat_str and mul to string ([PR #3155](https://github.com/ponylang/ponyc/pull/3155))

### Changed

- Updated `XorOshiro128Plus` parameters. This PRNG will now produce different values for the same seed as before. ([PR #3135](https://github.com/ponylang/ponyc/pull/3135))
- Use fixed-point inversion for `Random.int` if the platform allows. ([PR #3135](https://github.com/ponylang/ponyc/pull/3135))

## [0.28.0] - 2019-03-22

### Fixed

- Ensure methods reached through a union are detected as reachable. ([PR #3102](https://github.com/ponylang/ponyc/pull/3102))
- Fixed issue with ponyc not being able to find Visual Studio Build Tools in non-standard locations. ([PR #3086](https://github.com/ponylang/ponyc/pull/3086))
- Update TCPConnection docs around local and remote addresses ([PR #3050](https://github.com/ponylang/ponyc/pull/3050))

### Changed

- Stop Supporting Ubuntu Artful ([PR #3100](https://github.com/ponylang/ponyc/pull/3100))
- Upgrade Docker image to use LLVM 7.0.1 ([PR #3079](https://github.com/ponylang/ponyc/pull/3079))
- Stop trying to be clever when finding user's LLVM installation ([PR #3077](https://github.com/ponylang/ponyc/pull/3077))
- Stop supporting Ubuntu Trusty ([PR #3076](https://github.com/ponylang/ponyc/pull/3076))
- Stop supporting Debian Jessie ([PR #3078](https://github.com/ponylang/ponyc/pull/3078))

## [0.27.0] - 2019-03-01

### Fixed

- Fix default arguments not being displayed correctly in generated docs ([PR #3018](https://github.com/ponylang/ponyc/pull/3018))
- Fix linker library version error on MacOS when installed via Homebrew ([PR #2998](https://github.com/ponylang/ponyc/pull/2998))
- Correctly specify linkage on Windows for runtime library backpressure functions. ([PR #2989](https://github.com/ponylang/ponyc/pull/2989))
- Reject Pointer and MaybePointer from being embedded ([PR #3006](https://github.com/ponylang/ponyc/pull/3006))

### Added

- Add FreeBSD 12 with LLVM 7 as supported platform ([PR #3039](https://github.com/ponylang/ponyc/pull/3039))
- Windows implementation of Process and Pipe. ([PR #3019](https://github.com/ponylang/ponyc/pull/3019))
- LLVM 7.0.1 compatibility ([PR #2976](https://github.com/ponylang/ponyc/pull/2976))
- [RFC 61] Add Modulo Operator (and floored division) ([PR #2997](https://github.com/ponylang/ponyc/pull/2997))
- Update Windows build system to handle the latest Visual Studio 2017 version ([PR #2992](https://github.com/ponylang/ponyc/pull/2992))

### Changed

- make String.f32() and String.f64() partial ([PR #3043](https://github.com/ponylang/ponyc/pull/3043))
- Change `--ponyminthreads` default to `0` ([PR #3020](https://github.com/ponylang/ponyc/pull/3020))
- Change default to disable pinning of scheduler threads to CPU cores ([PR #3024](https://github.com/ponylang/ponyc/pull/3024))
- Fix linker library version error on MacOS when installed via Homebrew ([PR #2998](https://github.com/ponylang/ponyc/pull/2998))

## [0.26.0] - 2019-01-25

### Fixed

- Fix signed/unsigned conversion bug in siphash24 implementation ([PR #2979](https://github.com/ponylang/ponyc/pull/2979))
- Fixes for telemetry.stp script ([PR #2983](https://github.com/ponylang/ponyc/pull/2983))
- libponyc: resolve relative paths in use "path:..." statements ([PR #2964](https://github.com/ponylang/ponyc/pull/2964))
- Fix silent crash with incorrect time formats in Windows ([PR #2971](https://github.com/ponylang/ponyc/pull/2971))
- Add whitespace between multiple args on cli help output ([PR #2942](https://github.com/ponylang/ponyc/pull/2942))
- Fix unsafe cases in capability subtyping implementation ([PR #2660](https://github.com/ponylang/ponyc/pull/2660))
- Fix race condition with socket close event from peer ([PR #2923](https://github.com/ponylang/ponyc/pull/2923))
- Link to libexecinfo on BSD always, not just in a debug compiler ([PR #2916](https://github.com/ponylang/ponyc/pull/2916))
- Install libdtrace_probes.a into the right directory on FreeBSD ([PR #2919](https://github.com/ponylang/ponyc/pull/2919))
- Fix scheduler thread wakeup bug ([PR #2926](https://github.com/ponylang/ponyc/pull/2926))
- Correct README.md link to AppImage packaging location ([PR #2927](https://github.com/ponylang/ponyc/pull/2927))
- Fix unsoundness when replacing `this` viewpoint in method calls. ([PR #2503](https://github.com/ponylang/ponyc/pull/2503))

### Added

- [RFC 60] Add binary heaps ([PR #2950](https://github.com/ponylang/ponyc/pull/2950))
- Make _SignedInteger and _UnsignedInteger public ([PR #2939](https://github.com/ponylang/ponyc/pull/2939))

### Changed

- Fix silent crash with incorrect time formats in Windows ([PR #2971](https://github.com/ponylang/ponyc/pull/2971))
- Add before/after iteration hooks to ponybench ([PR #2898](https://github.com/ponylang/ponyc/pull/2898))

## [0.25.0] - 2018-10-13

### Fixed

- Fix invalid allocation bug in runtime that allows for segfaults ([PR #2896](https://github.com/ponylang/ponyc/pull/2896))
- `buffered` performance improvements and bug fix ([PR #2890](https://github.com/ponylang/ponyc/pull/2890))
- Fix hash collision handling in persistent map ([PR #2894](https://github.com/ponylang/ponyc/pull/2894))
- Correctly handle modifier keys for TTY stdin on Windows ([PR #2892](https://github.com/ponylang/ponyc/pull/2892))
- Fix installation of libponyrt.bc on Linux ([PR #2893](https://github.com/ponylang/ponyc/pull/2893))
- Fix compilation warning on windows. ([PR #2877](https://github.com/ponylang/ponyc/pull/2877))
- Fix building on Windows in a directory with spaces in its name ([PR #2879](https://github.com/ponylang/ponyc/pull/2879))
- Fix losing data when reading from STDIN. ([PR #2872](https://github.com/ponylang/ponyc/pull/2872))
- Fix validation of provides lists of object literals. ([PR #2860](https://github.com/ponylang/ponyc/pull/2860))
- Fix `files/Path.clean()` not correctly handling multiple `..` ([PR #2862](https://github.com/ponylang/ponyc/pull/2862))
- Fix skipped try-then clauses on return, break and continue statements ([PR #2853](https://github.com/ponylang/ponyc/pull/2853))
- Fix performance and memory consumption issues with `files.FileLines` ([PR #2707](https://github.com/ponylang/ponyc/pull/2707))
- Fix ASIO one shot lost notifications problem ([PR #2897](https://github.com/ponylang/ponyc/pull/2897))

### Added

- Add ability to get iso array from an iso string. ([PR #2889](https://github.com/ponylang/ponyc/pull/2889))
- Add modc method to integer types ([PR #2883](https://github.com/ponylang/ponyc/pull/2883))
- Add divc method to integer types ([PR #2882](https://github.com/ponylang/ponyc/pull/2882))
- [RFC 58] Add partial arithmetic for integer types ([PR #2865](https://github.com/ponylang/ponyc/pull/2865))
- Added OpenBSD support. ([PR #2823](https://github.com/ponylang/ponyc/pull/2823))
- Added `set_up` method to `ponytest.UnitTest` as equivalent to existing `tear_down` method ([PR #2707](https://github.com/ponylang/ponyc/pull/2707))
- Added `keep_line_breaks` argument to function `buffered.Reader.line` ([PR #2707](https://github.com/ponylang/ponyc/pull/2707))

### Changed

- Rename mod and related operators to rem ([PR #2888](https://github.com/ponylang/ponyc/pull/2888))
- Improved CHAMP map ([PR #2894](https://github.com/ponylang/ponyc/pull/2894))
- Use RLIMIT_STACK's current limit for Pthreads stack size if it is sane ([PR #2852](https://github.com/ponylang/ponyc/pull/2852))
- Remove `File.line` method in favor of using `FileLines` ([PR #2707](https://github.com/ponylang/ponyc/pull/2707))

## [0.24.4] - 2018-07-29

### Fixed

- Fix array and string trim_in_place allocation bounds check ([PR #2840](https://github.com/ponylang/ponyc/pull/2840))

## [0.24.3] - 2018-07-24

### Added

- Nothing - this was purely to fix a problem in the previously release

## [0.24.2] - 2018-07-24

### Fixed

- Fix `make arch=XXXXX` command to be able to correctly find libponyrt.

## [0.24.1] - 2018-07-22

### Fixed

- Add libexecinfo to debug builds for BSD ([PR #2826](https://github.com/ponylang/ponyc/pull/2826))

### Added

- Add SSL APLN support ([PR #2816](https://github.com/ponylang/ponyc/pull/2816))
- Make dynamic scheduler scaling more robust and configurable ([PR #2801](https://github.com/ponylang/ponyc/pull/2801))

## [0.24.0] - 2018-06-29

### Fixed

- Always use "binary" mode when opening files on Windows. ([PR #2811](https://github.com/ponylang/ponyc/pull/2811))
- Do not set File._errno when reading less than requested bytes. ([PR #2785](https://github.com/ponylang/ponyc/pull/2785))
- Correctly allocate memory for linker arguments ([PR #2797](https://github.com/ponylang/ponyc/pull/2797))
- Fix build on DragonFly BSD ([PR #2794](https://github.com/ponylang/ponyc/pull/2794))
- Fix some edge cases in code generation for loops that jump away. ([PR #2791](https://github.com/ponylang/ponyc/pull/2791))
- Fix repeat loop symbol tracking to allow more valid cases. ([PR #2786](https://github.com/ponylang/ponyc/pull/2786))
-  Fix incorrect disposable/destroyed epoll resubscribe handling ([PR #2781](https://github.com/ponylang/ponyc/pull/2781))
- Fix GC-safety issue with writev pointers in File. ([PR #2775](https://github.com/ponylang/ponyc/pull/2775))
- Disable neon for armhf if not supported by C/C++ compiler ([PR #2672](https://github.com/ponylang/ponyc/pull/2672))

### Changed

- Run cycle detector every N ms based on timer ([PR #2709](https://github.com/ponylang/ponyc/pull/2709))
- [RFC 55] Remove package net/http from stdlib ([PR #2795](https://github.com/ponylang/ponyc/pull/2795))
- Change refcap of JsonDoc to ref for better usability ([PR #2747](https://github.com/ponylang/ponyc/pull/2747))
- Change NetAddress class to hide its fields behind functions, fixing cross-platform compatibility. ([PR #2734](https://github.com/ponylang/ponyc/pull/2734))

## [0.23.0] - 2018-06-10

### Fixed

- Fix File.writev and File.flush in cases where the IO vector exceeds IOV_MAX. ([PR #2771](https://github.com/ponylang/ponyc/pull/2771))
- Fix incorrect tuple handling ([PR #2763](https://github.com/ponylang/ponyc/pull/2763))
- Fix Promise bug where join() element's reject doesn't reject the entire join ([PR #2770](https://github.com/ponylang/ponyc/pull/2770))

### Added

- Add Integer.bit_reverse, exposing the llvm.bitreverse intrinsic. ([PR #2710](https://github.com/ponylang/ponyc/pull/2710))

### Changed

- RFC 56: Make buffered.reader.line return String iso^ ([PR #2756](https://github.com/ponylang/ponyc/pull/2756))

## [0.22.6] - 2018-06-07

### Fixed

- Fix compiler segfault caused by dead code removal of tupled variables ([PR #2757](https://github.com/ponylang/ponyc/pull/2757))
- Fix `collections/persistent/Lists.from()` to return elements in the correct order ([PR #2754](https://github.com/ponylang/ponyc/pull/2754))
- Fix performance related to dynamic scheduler scaling ([PR #2751](https://github.com/ponylang/ponyc/pull/2751))
- Fix incorrect disposable/destroyed epoll resubscribe handling ([PR #2744](https://github.com/ponylang/ponyc/pull/2744))
- Fix performance regression in serialization performance ([PR #2752](https://github.com/ponylang/ponyc/pull/2752))

## [0.22.5] - 2018-06-05

### Fixed

- Fix memory overflow when allocating CPUs when numa is enabled ([PR #2745](https://github.com/ponylang/ponyc/pull/2745))

## [0.22.4] - 2018-06-04

### Fixed

- Fix compiler crash related to union types with duplicate members. ([PR #2738](https://github.com/ponylang/ponyc/pull/2738))
- Fix CommandSpec without args and help ([PR #2721](https://github.com/ponylang/ponyc/pull/2721))

## [0.22.3] - 2018-05-31

### Fixed

- Only enable mcx16 for gcc for x86_64 targets ([PR #2725](https://github.com/ponylang/ponyc/pull/2725))
- Fix String.concat ignoring the len parameter ([PR #2723](https://github.com/ponylang/ponyc/pull/2723))

## [0.22.2] - 2018-05-26

### Fixed

- Relax ProcessMonitor checks for execute bits ([PR #2717](https://github.com/ponylang/ponyc/pull/2717))

## [0.22.1] - 2018-05-25

### Fixed

- Broken docker image creation

## [0.22.0] - 2018-05-24

### Fixed

- Incorrect rstrip handling of multibyte characters ([PR #2706](https://github.com/ponylang/ponyc/pull/2706))
- Fix File.flush return value for case of zero bytes to flush. ([PR #2704](https://github.com/ponylang/ponyc/pull/2704))
- Enable virtual terminal color output on Windows. ([PR #2702](https://github.com/ponylang/ponyc/pull/2702))
- Compute File.writeable based on FileWrite instead of FileRead. ([PR #2698](https://github.com/ponylang/ponyc/pull/2698))
- Do not use llvm.smul.with.overflow.i64 anymore ([PR #2693](https://github.com/ponylang/ponyc/pull/2693))
- Change directory.open_file() to use readonly open ([PR #2697](https://github.com/ponylang/ponyc/pull/2697))
- Avoid flattening arrow to type param, fixing typechecking when reified with another type param. ([PR #2692](https://github.com/ponylang/ponyc/pull/2692))
- Fix File.valid() and clarify File behavior in error cases ([PR #2656](https://github.com/ponylang/ponyc/pull/2656))
- Fix tuple pattern matching issue where only some elements would violate caps. ([PR #2658](https://github.com/ponylang/ponyc/pull/2658))
- Fix scheduler suspend edge case assertion ([PR #2641](https://github.com/ponylang/ponyc/pull/2641))
- Fix code generation failure with tuples in recover blocks ([PR #2642](https://github.com/ponylang/ponyc/pull/2642))
- Do not mute sender if sender is under pressure ([PR #2644](https://github.com/ponylang/ponyc/pull/2644))
- Fix FilePath.walk performance issues (issue #2158). ([PR #2634](https://github.com/ponylang/ponyc/pull/2634))
- Fix backpressure-related TCPConnection busy-loop bug (issue #2620). ([PR #2627](https://github.com/ponylang/ponyc/pull/2627))
- Fix off-by-one error in String.cstring ([PR #2616](https://github.com/ponylang/ponyc/pull/2616))
- Fix compiler crash related to array inference. ([PR #2603](https://github.com/ponylang/ponyc/pull/2603))
- Ensure ASIO thread cannot be stopped prematurely ([PR #2612](https://github.com/ponylang/ponyc/pull/2612))
- Handle EAGAIN errors on socket operations ([PR #2611](https://github.com/ponylang/ponyc/pull/2611))
- Properly report type parameter capability errors ([PR #2598](https://github.com/ponylang/ponyc/pull/2598))
- Update the Windows build to support the latest Visual C++ Build Tools ([PR #2594](https://github.com/ponylang/ponyc/pull/2594))
- Fix tracing of boxed tuples through interfaces ([PR #2593](https://github.com/ponylang/ponyc/pull/2593))
- Partially mitigate LLVM's infinite loops bug ([PR #2592](https://github.com/ponylang/ponyc/pull/2592))
- Fix extracting docstring from constructors ([PR #2586](https://github.com/ponylang/ponyc/pull/2586))
- Always unsubscribe process_monitor fds before closing them (#2529) ([PR #2574](https://github.com/ponylang/ponyc/pull/2574))
- Fix two race conditions where an ASIO wakeup notifications can be lost ([PR #2561](https://github.com/ponylang/ponyc/pull/2561))
- Fix compiler crash in alternate name suggestion logic (issue #2508). ([PR #2552](https://github.com/ponylang/ponyc/pull/2552))
- Make the File.open constructor use read-only mode (Issue #2567) ([PR #2568](https://github.com/ponylang/ponyc/pull/2568))
- Correctly typecheck FFI arguments with regard to aliasing ([PR #2550](https://github.com/ponylang/ponyc/pull/2550))
- Allow tuples to match empty interfaces ([PR #2532](https://github.com/ponylang/ponyc/pull/2532))
- Properly report default argument inference errors ([PR #2504](https://github.com/ponylang/ponyc/pull/2504))
- Do not catch foreign exceptions in Pony try blocks. This still doesn't work on Windows, foreign code doesn't catch foreign exceptions if they've traversed a Pony frame. ([PR #2466](https://github.com/ponylang/ponyc/pull/2466))
- Fix LLVM IR verification with DoNotOptimise ([PR #2506](https://github.com/ponylang/ponyc/pull/2506))

### Added

- Add addc, subc and mulc functions to I128 and U128 ([PR #2645](https://github.com/ponylang/ponyc/pull/2645))
- Add mechanism to register (noisy) signal handler ([PR #2631](https://github.com/ponylang/ponyc/pull/2631))
- Added `nosupertype` annotation for subtyping exclusion (RFC 54). ([PR #2678](https://github.com/ponylang/ponyc/pull/2678))
- `SourceLoc.type_name` method ([PR #2643](https://github.com/ponylang/ponyc/pull/2643))
- Update with experimental support for LLVM 6.0.0 ([PR #2595](https://github.com/ponylang/ponyc/pull/2595))
- Improve pattern matching error reporting ([PR #2628](https://github.com/ponylang/ponyc/pull/2628))
- Allow recovering at most one element of a tuple to mutable capability. ([PR #2585](https://github.com/ponylang/ponyc/pull/2585))
- Add full'ish support for network socket get & set options ([PR #2513](https://github.com/ponylang/ponyc/pull/2513))
- Add basic compiler plugins ([PR #2566](https://github.com/ponylang/ponyc/pull/2566))
- [RFC 50] add member docstrings ([PR #2543](https://github.com/ponylang/ponyc/pull/2543))
- Allow user defined help string at CommandSpec.add_help() ([PR #2535](https://github.com/ponylang/ponyc/pull/2535))
- Embed source code into generated documentation. ([PR #2439](https://github.com/ponylang/ponyc/pull/2439))
- Compile error when comparing sugared constructors with 'is' or 'isnt' (#2024) ([PR #2494](https://github.com/ponylang/ponyc/pull/2494))
- Support OpenSSL 1.1.0 ([PR #2415](https://github.com/ponylang/ponyc/pull/2415))
- Add U64 type to `cli` package. ([PR #2488](https://github.com/ponylang/ponyc/pull/2488))
- Allow customisation of `Env.input` and `Env.exitcode` in artificial environments
- `hash64()` function and related helper types in `collections` for 64-bit hashes ([PR #2615](https://github.com/ponylang/ponyc/pull/2615))

### Changed

- `SourceLoc.method` renamed as `SourceLoc.method_name` method ([PR #2643](https://github.com/ponylang/ponyc/pull/2643))
- New Ponybench API (RFC 52) ([PR #2578](https://github.com/ponylang/ponyc/pull/2578))
- Forbid impossible pattern matching on generic capabilities ([PR #2499](https://github.com/ponylang/ponyc/pull/2499))
- Remove case functions ([PR #2542](https://github.com/ponylang/ponyc/pull/2542))
- Rename Date to PosixDate ([PR #2436](https://github.com/ponylang/ponyc/pull/2436))
- Fix and re-enable dynamic scheduler scaling ([PR #2483](https://github.com/ponylang/ponyc/pull/2483))
- Expose OutStream rather than StdStream in Env ([PR #2463](https://github.com/ponylang/ponyc/pull/2463))
- Rename StdinNotify to InputNotify
- `digestof` and `hash()` now return USize instead of U64 ([PR #2615](https://github.com/ponylang/ponyc/pull/2615))

## [0.21.3] - 2018-01-14

### Fixed

- Fix pthread condition variable usage for dynamic scheduler scaling ([PR #2472](https://github.com/ponylang/ponyc/pull/2472))
- Fix various memory leaks ([PR #2479](https://github.com/ponylang/ponyc/pull/2479))
- Fix double free in expr_typeref ([PR #2467](https://github.com/ponylang/ponyc/pull/2467))
- Fix some spurious process manager test failures ([PR #2452](https://github.com/ponylang/ponyc/pull/2452))
- Fix ANTLR definition for char escape sequences ([PR #2440](https://github.com/ponylang/ponyc/pull/2440))

### Added

- Add the pony_try function to receive Pony errors in C code ([PR #2457](https://github.com/ponylang/ponyc/pull/2457))

### Changed

- Disable -avx512f on LLVM < 5.0.0 to avoid LLVM bug 30542 ([PR #2475](https://github.com/ponylang/ponyc/pull/2475))
- Deprecate LLVM 3.7.1 and 3.8.1 support ([PR #2461](https://github.com/ponylang/ponyc/pull/2461))

## [0.21.2] - 2017-12-26

### Fixed

- Don't suspend schedulers if terminating and reset steal_attempts on wake ([PR #2447](https://github.com/ponylang/ponyc/pull/2447))

## [0.21.1] - 2017-12-23

### Added

- Dynamic scheduler thread scaling based on workload ([PR #2386](https://github.com/ponylang/ponyc/pull/2386))
- Support setting the binary executable name with `--bin-name`. ([PR #2430](https://github.com/ponylang/ponyc/pull/2430))

## [0.21.0] - 2017-12-17

### Fixed

- Forbid structs with embed fields with finalisers ([PR #2420](https://github.com/ponylang/ponyc/pull/2420))
- Fix codegen ordering of implicit finalisers ([PR #2419](https://github.com/ponylang/ponyc/pull/2419))
- Fix GC tracing of struct fields ([PR #2418](https://github.com/ponylang/ponyc/pull/2418))
- Remove redundant error message for unhandled partial calls that are actually in a try block. ([PR #2411](https://github.com/ponylang/ponyc/pull/2411))
- Fix allocation sizes in runtime benchmarks ([PR #2383](https://github.com/ponylang/ponyc/pull/2383))
- Fail pony_start if ASIO backend wasn't successfully initialized ([PR #2381](https://github.com/ponylang/ponyc/pull/2381))
- Make windows sleep consistent with non-windows sleep ([PR #2382](https://github.com/ponylang/ponyc/pull/2382))
- Fix Iter.{skip,take,nth} to check '.has_next()' of their inner iterator ([PR #2377](https://github.com/ponylang/ponyc/pull/2377))
- Restart ASIO if needed while runtime is attempting to terminate. ([PR #2373](https://github.com/ponylang/ponyc/pull/2373))
- fix Range with negative or 0 step and allow backward Ranges (having `min > max`) ([PR #2350](https://github.com/ponylang/ponyc/pull/2350))
- Improve work-stealing "scheduler is blocked" logic ([PR #2355](https://github.com/ponylang/ponyc/pull/2355))
- Make take_while short-circuit ([PR #2358](https://github.com/ponylang/ponyc/pull/2358))
- Fix compilation error with 'use=dtrace' for FreeBSD 11 ([PR #2343](https://github.com/ponylang/ponyc/pull/2343))
- Fix Set.intersect ([PR #2361](https://github.com/ponylang/ponyc/pull/2361))
-  Fixed state handling of HTTP client connections ([PR #2273](https://github.com/ponylang/ponyc/pull/2273))
- Fix incorrect detection of exhaustive matches for structural equality comparisons on some primitives. ([PR #2342](https://github.com/ponylang/ponyc/pull/2342))
- Fix poor randomness properties of first call to `Rand.next()`. ([PR #2321](https://github.com/ponylang/ponyc/pull/2321))
- Fully close unspecified family TCP connections on Windows. ([PR #2325](https://github.com/ponylang/ponyc/pull/2325))
- Make ContentsLogger implement the Logger interface ([PR #2330](https://github.com/ponylang/ponyc/pull/2330))
- Fix alloc bug in String/Array trimming functions ([PR #2336](https://github.com/ponylang/ponyc/pull/2336))
- Fix small chunk finaliser premature re-use bug ([PR #2335](https://github.com/ponylang/ponyc/pull/2335))
- Make Payload.respond() send given parameter, not `this`. ([PR #2324](https://github.com/ponylang/ponyc/pull/2324))
- Garbage collect actors when --ponynoblock is in use ([PR #2307](https://github.com/ponylang/ponyc/pull/2307))
- Fix incorrect kevent structure size ([PR #2312](https://github.com/ponylang/ponyc/pull/2312))
- Fix possible repetition in Iter.flat_map ([PR #2304](https://github.com/ponylang/ponyc/pull/2304))

### Added

- Add DTrace probes for all message push and pop operations ([PR #2295](https://github.com/ponylang/ponyc/pull/2295))
- Experimental support for LLVM 4.0.1 (#1592) and 5.0.0. ([PR #2303](https://github.com/ponylang/ponyc/pull/2303))
- Add pony stable to docker image ([PR #2364](https://github.com/ponylang/ponyc/pull/2364))
- Enable CodeView debug information with MSVC on Windows ([PR #2334](https://github.com/ponylang/ponyc/pull/2334))
- Generalized runtime backpressure. ([PR #2264](https://github.com/ponylang/ponyc/pull/2264))
- A microbenchmark for measuring message passing rates in the Pony runtime. ([PR #2347](https://github.com/ponylang/ponyc/pull/2347))
- Add `chop` function for chopping `iso` Strings and Arrays ([PR #2337](https://github.com/ponylang/ponyc/pull/2337))
- Add --ponyversion option to compiled binary ([PR #2318](https://github.com/ponylang/ponyc/pull/2318))
- Implement RFC 47 (Serialise signature) ([PR #2272](https://github.com/ponylang/ponyc/pull/2272))

### Changed

- Remove unused FormatSettings interface and related types. ([PR #2397](https://github.com/ponylang/ponyc/pull/2397))
- Error on unreachable cases in match expressions and illegal as expressions. ([PR #2289](https://github.com/ponylang/ponyc/pull/2289))

## [0.20.0] - 2017-10-17

### Fixed

- Forbid single '_' in case expr and case methods ([PR #2269](https://github.com/ponylang/ponyc/pull/2269))

### Changed

- Turn off LTO by default on OSX ([PR #2284](https://github.com/ponylang/ponyc/pull/2284))
- Replace memory-leak-inciting `Writer.reserve` with more intuitive `Writer.reserve_current` method. ([PR #2260](https://github.com/ponylang/ponyc/pull/2260))

## [0.19.3] - 2017-10-09

### Fixed

- Don't verify partial calls for method bodies inherited from a trait. ([PR #2261](https://github.com/ponylang/ponyc/pull/2261))
- Fix broken method and type headings in generated documentation ([PR #2262](https://github.com/ponylang/ponyc/pull/2262))
- Fix array inference from ReadSeq interface with tuple element type. ([PR #2259](https://github.com/ponylang/ponyc/pull/2259))
- Fix compiler crash related to inferred lambda argument in apply sugar. ([PR #2258](https://github.com/ponylang/ponyc/pull/2258))
- Fix excess work stealing under low loads ([PR #2254](https://github.com/ponylang/ponyc/pull/2254))
- Fix compiler crash on case methods with `_` as a method parameter. ([PR #2252](https://github.com/ponylang/ponyc/pull/2252))
- Fix implicit fallthrough in array inference. ([PR #2251](https://github.com/ponylang/ponyc/pull/2251))
- Fix small chunk finaliser bug. ([PR #2257](https://github.com/ponylang/ponyc/pull/2257))

## [0.19.2] - 2017-09-24

### Fixed

- Fix codegen failure on field access ([PR #2244](https://github.com/ponylang/ponyc/pull/2244))
- Make Windows link step use the command-line `--linker` value if present. ([PR #2231](https://github.com/ponylang/ponyc/pull/2231))
- Fix empty string serialisation ([PR #2247](https://github.com/ponylang/ponyc/pull/2247))

### Added

- Added Array.swap_elements, Random.shuffle and extends Random with methods for generating all Integer types (RFC 46). ([PR #2128](https://github.com/ponylang/ponyc/pull/2128))

## [0.19.1] - 2017-09-14

### Fixed

- Fix broken "make" command ([PR #2220](https://github.com/ponylang/ponyc/pull/2220))
- Fix inconsistencies in multi-line triple-quoted strings ([PR #2221](https://github.com/ponylang/ponyc/pull/2221))
- Fix undersized string buffer for library link command in Windows. ([PR #2223](https://github.com/ponylang/ponyc/pull/2223))
- Fix Iter.take to handle infinite iterator ([PR #2212](https://github.com/ponylang/ponyc/pull/2212))
- Fix handling of empty and multi-byte character literals ([PR #2214](https://github.com/ponylang/ponyc/pull/2214))

### Added

- Inference of lambda type and array element type from an antecedent (RFC 45). ([PR #2168](https://github.com/ponylang/ponyc/pull/2168))

## [0.19.0] - 2017-09-02

### Fixed

- Fix codegen failures on incompatible FFI declarations ([PR #2205](https://github.com/ponylang/ponyc/pull/2205))
- Disallow named arguments for methods of a type union where parameter names differ ([PR #2194](https://github.com/ponylang/ponyc/pull/2194))
- Fix compiler crash on illegal read from '_' ([PR #2201](https://github.com/ponylang/ponyc/pull/2201))
- Fix signals on Sierra ([PR #2195](https://github.com/ponylang/ponyc/pull/2195))
- Fix race condition in kqueue event system implementation ([PR #2193](https://github.com/ponylang/ponyc/pull/2193))

### Added

- `pony_chain` runtime function

### Changed

- The `pony_sendv` and `pony_sendv_single` runtime functions now take a message chain instead of a single message
- Improve the itertools API (RFC 49) ([PR #2190](https://github.com/ponylang/ponyc/pull/2190))
- Forbid struct finalisers ([PR #2202](https://github.com/ponylang/ponyc/pull/2202))

## [0.18.1] - 2017-08-25

### Fixed

- Don't print capabilities for type params when generating docs ([PR #2184](https://github.com/ponylang/ponyc/pull/2184))

### Added

- DragonFly BSD 4.8 support ([PR #2183](https://github.com/ponylang/ponyc/pull/2183))
- Process monitor async write buffering ([PR #2186](https://github.com/ponylang/ponyc/pull/2186))

## [0.18.0] - 2017-08-19

### Fixed

- Fix compiler crash on union-of-tuples to tuple conversions ([PR #2176](https://github.com/ponylang/ponyc/pull/2176))
- Fix compiler error on lambda capture of '_' ([PR #2171](https://github.com/ponylang/ponyc/pull/2171))
- Fix read past the end of a buffer in `pool.c`. ([PR #2139](https://github.com/ponylang/ponyc/pull/2139))

### Changed

- Make actor continuations a build time option ([PR #2179](https://github.com/ponylang/ponyc/pull/2179))
- RFC #48 Change String.join to take Iterable ([PR #2159](https://github.com/ponylang/ponyc/pull/2159))
- Change fallback linker to "gcc" from "gcc-6" on Linux. ([PR #2166](https://github.com/ponylang/ponyc/pull/2166))
- Change the signature of `pony_continuation` and `pony_triggergc` to take a `pony_ctx_t*` instead of a `pony_actor_t*`.

## [0.17.0] - 2017-08-05

### Fixed

- Fix cursor location for displaying compiler errors and info. ([PR #2136](https://github.com/ponylang/ponyc/pull/2136))
- Fix indent detection when lexing docstrings that contain whitespace-only lines. ([PR #2131](https://github.com/ponylang/ponyc/pull/2131))
- Fix compiler crash on typecheck error in FFI call. ([PR #2124](https://github.com/ponylang/ponyc/pull/2124))
- Fix compiler assert on match including structural equality on union type. ([PR #2117](https://github.com/ponylang/ponyc/pull/2117))

### Added

- Support GCC7 on Linux ([PR #2134](https://github.com/ponylang/ponyc/pull/2134))
- Add regex match iterator ([PR #2109](https://github.com/ponylang/ponyc/pull/2109))
- Add more promise methods (RFC 35) ([PR #2084](https://github.com/ponylang/ponyc/pull/2084))
- Add ability to default enable PIC when compiling ponyc ([PR #2113](https://github.com/ponylang/ponyc/pull/2113))

### Changed

- Treat `as` type of array literals as the alias of the element type. ([PR #2126](https://github.com/ponylang/ponyc/pull/2126))
- docgen: ignore test types and add cli flag to only document public types ([PR #2112](https://github.com/ponylang/ponyc/pull/2112))

## [0.16.1] - 2017-07-30

### Fixed

- Fix reachability analysis for intersection types ([PR #2106](https://github.com/ponylang/ponyc/pull/2106))
- Fix compiler assertion failure at code generation ([PR #2099](https://github.com/ponylang/ponyc/pull/2099))
- FreeBSD builds([PR #2107](https://github.com/ponylang/ponyc/pull/2107))

## [0.16.0] - 2017-07-28

### Fixed

- Fix compiler assertion failure on unused reference to `_` ([PR #2091](https://github.com/ponylang/ponyc/pull/2091))
- Destroy all actors on runtime termination ([PR #2058](https://github.com/ponylang/ponyc/pull/2058))
- Fixed compiler segfault on empty triple quote comment. ([PR #2053](https://github.com/ponylang/ponyc/pull/2053))
- Fix compiler crash on exhaustive match where last case is a union subset ([PR #2049](https://github.com/ponylang/ponyc/pull/2049))
- Make pony_os_std_print() write a newline when given empty input. ([PR #2050](https://github.com/ponylang/ponyc/pull/2050))
- Fix boxed tuple identity when type identifiers differ ([PR #2009](https://github.com/ponylang/ponyc/pull/2009))
- Fix crash on interface function pointer generation ([PR #2025](https://github.com/ponylang/ponyc/pull/2025))

### Added

- Alpine Linux compatibility for pony ([PR #1844](https://github.com/ponylang/ponyc/pull/1844))
- Add cli package implementing the CLI syntax ([PR #1897](https://github.com/ponylang/ponyc/pull/1897))
- Update cli package with string-seq types, command fullname, and leaf command checking ([PR #2019](https://github.com/ponylang/ponyc/pull/2019))

### Changed

- Forbid returning and passing tuples to FFI functions ([PR #2012](https://github.com/ponylang/ponyc/pull/2012))
- Deprecate support of Clang 3.3
- Explicit partial calls - a question mark is now required to be at the call site for every call to a partial function ([RFC #39](https://github.com/ponylang/rfcs/blob/main/text/0039-explicit-partial-calls.md))

## [0.15.0] - 2017-07-08

### Fixed

- Fix bug in `as` capture ([PR #1981](https://github.com/ponylang/ponyc/pull/1981))
- Fix assert failure on lambda parameter missing type. ([PR #2011](https://github.com/ponylang/ponyc/pull/2011))
- Fix iftype where the type variable appears as a type parameter. ([PR #2007](https://github.com/ponylang/ponyc/pull/2007))
- Fix support for recursive constraints in iftype conditions. ([PR #1961](https://github.com/ponylang/ponyc/pull/1961))
- Fix segfault in Array.trim_in_place ([PR #1999](https://github.com/ponylang/ponyc/pull/1999))
- Fix segfault in String.trim_in_place ([PR #1997](https://github.com/ponylang/ponyc/pull/1997))
- Assertion failure with directly recursive trait ([PR #1989](https://github.com/ponylang/ponyc/pull/1989))
- Add compile error for generic Main ([PR #1970](https://github.com/ponylang/ponyc/pull/1970))
- Prevent duplicate long_tests from being registered ([PR #1962](https://github.com/ponylang/ponyc/pull/1962))
- Assertion failure on identity comparison of tuples with different cardinalities ([PR #1946](https://github.com/ponylang/ponyc/pull/1946))
- Stop default arguments from using the function scope ([PR #1948](https://github.com/ponylang/ponyc/pull/1948))
- Fix compiler crash when a field is used in a default argument. ([PR #1940](https://github.com/ponylang/ponyc/pull/1940))
- Fix compiler crash on non-existent field reference in constructor. ([PR #1941](https://github.com/ponylang/ponyc/pull/1941))
- Fix compiler crash on "_" as argument in a case expression. ([PR #1924](https://github.com/ponylang/ponyc/pull/1924))
- Fix compiler crash on type argument error inside an early return. ([PR #1923](https://github.com/ponylang/ponyc/pull/1923))
- Correctly generate debug information in forwarding methods ([PR #1914](https://github.com/ponylang/ponyc/pull/1914))
- Resolved compiler segfault on optimization pass (issue #1225) ([PR #1910](https://github.com/ponylang/ponyc/pull/1910))
- Fix a bug in finaliser handling ([PR #1908](https://github.com/ponylang/ponyc/pull/1908))
- Fix compiler crash for type errors in call arguments inside a tuple. ([PR #1906](https://github.com/ponylang/ponyc/pull/1906))
- Fix compiler crash involving "dont care" symbol in an if or try block. ([PR #1907](https://github.com/ponylang/ponyc/pull/1907))
- Don't call TCPConnection backpressure notifies incorrectly ([PR #1904](https://github.com/ponylang/ponyc/pull/1904))
- Fix outdated methods in persistent.Map docstring. ([PR #1901](https://github.com/ponylang/ponyc/pull/1901))
- Fix format for number types (issue #1920) ([PR #1927](https://github.com/ponylang/ponyc/pull/1927))

### Added

- Make tuples be subtypes of empty interfaces (like Any). ([PR #1937](https://github.com/ponylang/ponyc/pull/1937))
- Add Persistent Vec (RFC 42) ([PR #1949](https://github.com/ponylang/ponyc/pull/1949))
- Add support for custom serialisation (RFC 21) ([PR #1839](https://github.com/ponylang/ponyc/pull/1839))
- Add persistent set (RFC 42) ([PR #1925](https://github.com/ponylang/ponyc/pull/1925))
- Bare methods and bare lambdas (RFC 34) ([PR #1858](https://github.com/ponylang/ponyc/pull/1858))
- xoroshiro128+ implementation ([PR #1909](https://github.com/ponylang/ponyc/pull/1909))
- Exhaustive match ([RFC #40](https://github.com/ponylang/rfcs/blob/main/text/0040-exhaustive-match.md)) ([PR #1891](https://github.com/ponylang/ponyc/pull/1891))
- Command line options for printing help ([PR #1899](https://github.com/ponylang/ponyc/pull/1899))
- `Nanos.from_wall_clock` function to convert from a wall clock as obtained from `Time.now()` into number of nanoseconds since "the beginning of time". ([PR #1967](https://github.com/ponylang/ponyc/pull/1967))

### Changed

- Change machine word constructors to have no default argument. ([PR #1938](https://github.com/ponylang/ponyc/pull/1938))
- Change iftype to use elseif instead of elseiftype as next keyword. ([PR #1905](https://github.com/ponylang/ponyc/pull/1905))
- Removed misleading `Time.wall_to_nanos`. ([PR #1967](https://github.com/ponylang/ponyc/pull/1967))

## [0.14.0] - 2017-05-06

### Fixed

- Compiler error instead of crash for invalid this-dot reference in a trait. ([PR #1879](https://github.com/ponylang/ponyc/pull/1879))
- Compiler error instead of crash for too few args to constructor in case pattern. ([PR #1880](https://github.com/ponylang/ponyc/pull/1880))
- Pony runtime hashmap bug that resulted in issues [#1483](https://github.com/ponylang/ponyc/issues/1483), [#1781](https://github.com/ponylang/ponyc/issues/1781), and [#1872](https://github.com/ponylang/ponyc/issues/1872). ([PR #1886](https://github.com/ponylang/ponyc/pull/1886))
- Compiler crash when compiling to a library ([Issue #1881](https://github.com/ponylang/ponyc/issues/1881))([PR #1890](https://github.com/ponylang/ponyc/pull/1890))

### Changed

- TCPConnection.connect_failed, UDPNotify.not_listening, TCPListenNotify.not_listening no longer have default implementation. The programmer is now required to implement error handling or consciously choose to ignore. ([PR #1853](https://github.com/ponylang/ponyc/pull/1853)

## [0.13.2] - 2017-04-29

### Fixed

- Don’t consider type arguments inside a constraint as constraints. ([PR #1870](https://github.com/ponylang/ponyc/pull/1870))
- Disable mcx16 on aarch64 ([PR #1856](https://github.com/ponylang/ponyc/pull/1856))
- Fix assert failure on explicit reference to `this` in constructor. (issue #1865) ([PR #1867](https://github.com/ponylang/ponyc/pull/1867))
- Compiler crash when using unconstrained type parameters in an `iftype` condition (issue #1689)

## [0.13.1] - 2017-04-22

### Fixed

- Reify function references used as addressof operands correctly ([PR #1857](https://github.com/ponylang/ponyc/pull/1857))
- Properly account for foreign objects in GC ([PR #1842](https://github.com/ponylang/ponyc/pull/1842))
- Compiler crash when using the `addressof` operator on a function with an incorrect number of type arguments

### Added

- Iftype conditions (RFC 26) ([PR #1855](https://github.com/ponylang/ponyc/pull/1855))

## [0.13.0] - 2017-04-07

### Fixed

- Do not allow capability subtyping when checking constraint subtyping. ([PR #1816](https://github.com/ponylang/ponyc/pull/1816))
- Allow persistent map to use any hash function ([PR #1799](https://github.com/ponylang/ponyc/pull/1799))

### Changed

- Pass # of times called to TCPConnectionNotify.received ([PR #1777](https://github.com/ponylang/ponyc/pull/1777))

## [0.12.3] - 2017-04-01

### Fixed

- Improve Visual Studio and Microsoft C++ Build Tools detection. ([PR #1794](https://github.com/ponylang/ponyc/pull/1794))

## [0.12.2] - 2017-03-30

### Fixed

- Fix extreme CPU use in scheduler on Windows ([PR #1785](https://github.com/ponylang/ponyc/pull/1785))
- Fix broken ponytest "only" filter ([PR #1780](https://github.com/ponylang/ponyc/pull/1780))

## [0.12.1] - 2017-03-29

### Fixed

- Bug in ponytest resulted in all tests being skipped ([PR #1778](https://github.com/ponylang/ponyc/pull/1778))

## [0.12.0] - 2017-03-29

### Fixed

- Don't ignore buffer length when printing ([PR #1768](https://github.com/ponylang/ponyc/pull/1768))
- Ifdef out ANSITerm signal handler for SIGWINCH ([PR #1763](https://github.com/ponylang/ponyc/pull/1763))
- Fix build error on 32 bits systems ([PR #1762](https://github.com/ponylang/ponyc/pull/1762))
- Fix annotation-related compiler assertion failure (issue #1751) ([PR #1757](https://github.com/ponylang/ponyc/pull/1757))
- Improve packaged Linux binary performance ([PR #1755](https://github.com/ponylang/ponyc/pull/1755))
- Fix false positive test failure on 32 bits ([PR #1749](https://github.com/ponylang/ponyc/pull/1749))

### Added

- Support XCode 8.3 and LLVM 3.9 ([PR #1765](https://github.com/ponylang/ponyc/pull/1765))

### Changed

- Arrays as sequences ([PR #1741](https://github.com/ponylang/ponyc/pull/1741))
- Add ability for ponytest to exclude tests based on name ([PR #1717](https://github.com/ponylang/ponyc/pull/1717))
- Renamed ponytest "filter" flag to "only" ([PR #1717](https://github.com/ponylang/ponyc/pull/1717))

## [0.11.4] - 2017-03-23

### Fixed

- Identity comparison of boxed values ([PR #1726](https://github.com/ponylang/ponyc/pull/1726))
- Reify type refs in inherited method bodies ([PR #1722](https://github.com/ponylang/ponyc/pull/1722))
- Fix compilation error on non-x86 systems ([PR #1718](https://github.com/ponylang/ponyc/pull/1718))
- Call finalisers for embedded fields when parent type has no finalizer. ([PR #1629](https://github.com/ponylang/ponyc/pull/1629))
- Fix compiling errors for 32-bit ([PR #1709](https://github.com/ponylang/ponyc/pull/1709))
- Improved persistent map api (RFC 36) ([PR #1705](https://github.com/ponylang/ponyc/pull/1705))
- Fix compiler assert on arrow to typeparam in constraint. ([PR #1701](https://github.com/ponylang/ponyc/pull/1701))
- Segmentation fault on runtime termination.

## [0.11.3] - 2017-03-16

### Fixed

- Build Linux release binaries correctly ([PR #1699](https://github.com/ponylang/ponyc/pull/1699))

## [0.11.2] - 2017-03-16

### Fixed

- Fix illegal instruction errors on older cpus when using packaged Pony ([PR #1686](https://github.com/ponylang/ponyc/pull/1686))
- Correctly pass `arch=` when building docker image ([PR #1681](https://github.com/ponylang/ponyc/pull/1681))

### Changed

- Make buffered.Reader.append accept any ByteSeq. ([PR #1644](https://github.com/ponylang/ponyc/pull/1644))

## [0.11.1] - 2017-03-14

### Fixed

- Fix AVX/AVX2 issues with prebuilt ponyc ([PR #1663](https://github.com/ponylang/ponyc/pull/1663))
- Fix linking with '--as-needed' (sensitive to linking order) ([PR #1654](https://github.com/ponylang/ponyc/pull/1654))
- Fix FreeBSD 11 compilation

## [0.11.0] - 2017-03-11

### Fixed

- Make HTTPSession type tag by default ([PR #1650](https://github.com/ponylang/ponyc/pull/1650))
- Fix type parameters not being visible to a lambda type in a type alias ([PR #1633](https://github.com/ponylang/ponyc/pull/1633))
- Remove the check for union types on match error ([PR #1630](https://github.com/ponylang/ponyc/pull/1630))
- TCPListener: unsubscribe asio before socket close ([PR #1626](https://github.com/ponylang/ponyc/pull/1626))
- Fix buffer overflow in case method docstring ([PR #1615](https://github.com/ponylang/ponyc/pull/1615))
- Fix capability checking for gencap-constrained type parameters. ([PR #1593](https://github.com/ponylang/ponyc/pull/1593))
- Fix error in ANTLR grammar regarding duplicate '-~'. (#1602) ([PR #1604](https://github.com/ponylang/ponyc/pull/1604))
- Escape special characters in ANLTR strings. (#1600) ([PR #1601](https://github.com/ponylang/ponyc/pull/1601))
- Use LLVM to detect CPU features by default if --features aren't specified. ([PR #1580](https://github.com/ponylang/ponyc/pull/1580))
- Always call finalisers for embedded fields ([PR #1586](https://github.com/ponylang/ponyc/pull/1586))
- Check for null terminator in String._append ([PR #1582](https://github.com/ponylang/ponyc/pull/1582))
- Fix TCP Connection data receive race condition ([PR #1578](https://github.com/ponylang/ponyc/pull/1578))
- Fix Linux epoll event resubscribe performance and race condition. ([PR #1564](https://github.com/ponylang/ponyc/pull/1564))
- Correctly resubscribe TCPConnection to ASIO events after throttling ([PR #1558](https://github.com/ponylang/ponyc/pull/1558))
- Performance fix in the runtime actor schedule ([PR #1521](https://github.com/ponylang/ponyc/pull/1521))
- Disallow type parameter names shadowing other types. ([PR #1526](https://github.com/ponylang/ponyc/pull/1526))
- Don't double resubscribe to asio events in TCPConnection ([PR #1509](https://github.com/ponylang/ponyc/pull/1509))
- Improve Map.get_or_else performance ([PR #1482](https://github.com/ponylang/ponyc/pull/1482))
- Back pressure notifications now given when encountered while sending data during `TCPConnection` pending writes
- Improve efficiency of muted TCPConnection on non Windows platforms ([PR #1477](https://github.com/ponylang/ponyc/pull/1477))
- Compiler assertion failure during type checking
- Runtime memory allocator bug
- Compiler crash on tuple sending generation (issue #1546)
- Compiler crash due to incorrect subtype assignment (issue #1474)
- Incorrect code generation when sending certain types of messages (issue #1594)

### Added

- Close over free variables in lambdas and object literals ([PR #1648](https://github.com/ponylang/ponyc/pull/1648))
- Add assert_no_error test condition to PonyTest ([PR #1605](https://github.com/ponylang/ponyc/pull/1605))
- Expose `st_dev` and `st_ino` fields of stat structure ([PR #1589](https://github.com/ponylang/ponyc/pull/1589))
- Packed structures (RFC 32) ([PR #1536](https://github.com/ponylang/ponyc/pull/1536))
- Add `insert_if_absent` method to Map ([PR #1519](https://github.com/ponylang/ponyc/pull/1519))
- Branch prediction annotations (RFC 30) ([PR #1528](https://github.com/ponylang/ponyc/pull/1528))
- Readline interpret C-d on empty line as EOF ([PR #1504](https://github.com/ponylang/ponyc/pull/1504))
- AST annotations (RFC 27) ([PR #1485](https://github.com/ponylang/ponyc/pull/1485))
- Unsafe mathematic and logic operations. Can be faster but can have undefined results for some inputs (issue #993)
- Equality comparison for NetAddress ([PR #1569](https://github.com/ponylang/ponyc/pull/1569))
- Host address comparison for NetAddress ([PR #1569](https://github.com/ponylang/ponyc/pull/1569))

### Changed

- Rename IPAddress to NetAddress ([PR #1559](https://github.com/ponylang/ponyc/pull/1559))
- Remove delegates (RFC 31) ([PR #1534](https://github.com/ponylang/ponyc/pull/1534))
- Upgrade to LLVM 3.9.1 ([PR #1498](https://github.com/ponylang/ponyc/pull/1498))
- Deprecate LLVM 3.6.2 support ([PR #1511](https://github.com/ponylang/ponyc/pull/1511))
- Deprecate LLVM 3.6.2 support ([PR #1502](https://github.com/ponylang/ponyc/pull/1502))
- Deprecate LLVM 3.6.2 support ([PR #1512](https://github.com/ponylang/ponyc/pull/1512))
- Ensure TCPConnection is established before writing data to it (issue #1310)
- Always allow writing to `_` (dontcare) ([PR #1499](https://github.com/ponylang/ponyc/pull/1499))
- Methods returning their receiver to allow call chaining have been changed to return either None or some useful value
- TCP sockets on Linux now use Epoll One Shot
- Non-sendable locals and parameters are now seen as `tag` inside of recover expressions instead of being inaccessible.
- TCP sockets on FreeBSD and MacOSX now use Kqueue one shot
- All arithmetic and logic operations are now fully defined for every input by default (issue #993)
- Removed compiler flag `--ieee-math`
- The `pony_start` runtime function now takes a `language_features` boolean parameter indicating whether the Pony-specific runtime features (e.g. network or serialisation) should be initialised

## [0.10.0] - 2016-12-12

### Fixed

- Don't violate reference capabilities when assigning via a field ([PR #1471](https://github.com/ponylang/ponyc/pull/1471))
- Check errors correctly for method chaining ([PR #1463](https://github.com/ponylang/ponyc/pull/1463))
- Fix compiler handling of type params in stacks (issue #918) ([PR #1452](https://github.com/ponylang/ponyc/pull/1452))
- Fix String.recalc method for cases where no null terminator is found (issue #1446) ([PR #1450](https://github.com/ponylang/ponyc/pull/1450))
- Make space() check if string is null terminated (issue #1426) ([PR #1430](https://github.com/ponylang/ponyc/pull/1430))
- Fix is_null_terminated reading arbitrary memory (issue #1425) ([PR #1429](https://github.com/ponylang/ponyc/pull/1429))
- Set null terminator in String.from_iso_array (issue #1435) ([PR #1436](https://github.com/ponylang/ponyc/pull/1436))

### Added

- Added String.split_by, which uses a string delimiter (issue #1399) ([PR #1434](https://github.com/ponylang/ponyc/pull/1434))
- Extra DTrace/SystemTap probes concerning scheduling.

### Changed

- Behaviour calls return None instead of their receiver (RFC 28) ([PR #1460](https://github.com/ponylang/ponyc/pull/1460))
- Update from_array to prevent a copy (issue #1097) ([PR #1423](https://github.com/ponylang/ponyc/pull/1423))

## [0.9.0] - 2016-11-11

### Fixed

- Stop leaking memory during serialization (issue #1413) ([PR #1414](https://github.com/ponylang/ponyc/pull/1414))
- Fixed compiler segmentation fault when given an invalid target triple. ([PR #1406](https://github.com/ponylang/ponyc/pull/1406))
- Fixed error message when no type arguments are given (issue #1396) ([PR #1397](https://github.com/ponylang/ponyc/pull/1397))
- Fixed compiler assert failure when constructor is called on type intersection (issue #1398) ([PR #1401](https://github.com/ponylang/ponyc/pull/1401))
- Fix compiler assert fail on circular type inference error (issue #1334) ([PR #1339](https://github.com/ponylang/ponyc/pull/1339))
- Performance problem in the scheduler queue when running with many threads (issue #1404)
- Invalid name mangling in generated C headers (issue #1377)

### Added

- Method chaining (RFC #25) ([PR #1411](https://github.com/ponylang/ponyc/pull/1411))
- Iter class methods `all`, `any`, `collect`, `count`, `find`, `last`, `nth`, `run`, `skip`, `skip_while`, `take`, `take_while` (issue #1370)
- Output of `ponyc --version` shows C compiler used to build pony (issue #1245)
- Makefile detects `llvmconfig39` in addition to `llvm-config-3.9` (#1379)
- LLVM 3.9 support

### Changed

- Changed lambda literal syntax to be more concise (issue #1391) ([PR #1400](https://github.com/ponylang/ponyc/pull/1400))

## [0.8.0] - 2016-10-27

### Fixed

- Link the correct version of `libponyrt` when compiling with `--pic` on Linux (issue #1359)

### Added

- Runtime function `pony_send_next`. This function can help optimise some message sending scenarios.
- Floating point `min_normalised`. The function returns the smallest normalised positive number, as `min_value` used to do (issue #1351)

### Changed

- Floating point `min_value` now returns the smallest negative number instead of the smallest normalised positive number (issue #1351)

## [0.7.0] - 2016-10-22

### Fixed

- Concatenate docstrings from case methods (issue #575).

### Added

- TCP read and write backpressure hooks in `TCPConnection` (issue #1311)
- Allow TCP notifiers to cause connections to yield while receiving (issue #1343)

### Changed

- `break` without a value now generates its value from the `else` branch of a loop instead of being an implicit `break None`.
- The `for` loop will now break out of the loop instead of continuing with the following iterations if `Iterator.next` errors.

## [0.6.0] - 2016-10-20

### Fixed

- Compiling ponyrt with Clang versions >= 3.3, < 3.6.
- Restrict mutable tuple recovery to maintain reference capability security (issue #1123)
- Crash in the runtime scheduler queues

### Added

- DTrace and SystemTap support - `use=dtrace`

### Changed

- Replaces `use=telemetry` by DTrace/SystemTap scripts
- `String.cstring()` now always returns a null-terminated string
  (which may result in a copy) while `cpointer()` (also available on
  `Array` objects) returns a pointer to the underlying array as-is
  (issue #1309).

## [0.5.1] - 2016-10-15

### Fixed

- `SSLConnection` ignoring the `sent` notifier method (issue #1268)
- Runtime crash in the runtime scheduler queues (issue #1319)

## [0.5.0] - 2016-10-09

### Fixed

- Memory copy bounds for `String.clone` (issue #1289).
- Security issues in `ProcessMonitor` (issue #1180)
- `SSLConnection` bugs due to missing `sentv` notify method (issue #1282)

### Added

- `Iter` class (issue #1267)
- read_until method on buffered.Reader (RFC 0013)
- `format` package (issue #1285)

### Changed

- `Stringable` interface no longer involves formatting (issue #1285)
- Remove unused error types from ProcessError (issue #1293)
- HTML documentation for expanded union types now adds line breaks to improve readability (issue #1263)

## [0.4.0] - 2016-09-26

### Fixed

- Unexpected message ordering in `ProcessManager` (issue #1265)

### Added

- TCP writev performance improvement by avoiding throwing errors

## [0.3.3] - 2016-09-23

### Fixed

- Incorrect build number generated on Windows when building from non-git directory.
- Stop generating `llvm.invariant.load` for fields of `val` references.
- Embedded fields construction through tuples.

### Added

- Improved error handling for `files` package.
- ProcessMonitor.expect
- ProcessNotify.created
- ProcessNotify.expect

### Changed

- On Linux and FreeBSD, ponyc now uses $CC as the linker if the environment variable is defined.

## [0.3.2] - 2016-09-18

### Fixed

- The `ponyc` version is now consistently set from the VERSION file.
- Stop generating `llvm.invariant.load` intrinsic for "let" references, as these don't necessarily match the semantics of that intrinsic.

### Changed

- The `setversion` and `release` commands have been removed from `Makefile`.
- LTO is again enabled by default on OSX
- make now builds a `release` rather than `debug` build by default

## [0.3.1] - 2016-09-14

### Fixed

- Make sure all scheduler threads are pinned to CPU cores; on Linux/FreeBSD this wasn't the case for the main thread.
- Account for both hyperthreading and NUMA locality when assigning scheduler threads to cores on Linux.
- Stop generating `llvm.invariant.start` intrinsic. It was causing various problems in code generation.
- Buffer overflow triggerable by very long `ponyc` filename (issue #1177).
- Assertion failure in optimisation passes.
- Race condition in scheduler queues on weakly-ordered architectures.
- Issue #1212 by reverting commit e56075d46d7d9e1d8c5e8be7ed0506ad2de98734

### Added

- `--ponypinasio` runtime option for pinning asio thread to a cpu core.
- `--ponynopin` runtime option for not pinning any threads at all.

### Changed

- Path.base now provides option to omit the file extension from the result.
- Map.upsert returns value for upserted key rather than `this`.
- `ponyc --version` now includes llvm version in its output.
- LTO is now disabled by default on OSX.

## [0.3.0] - 2016-08-26

### Fixed

- Check for Main.create before reachability analysis.
- Interface subtyping need not be invariant on type args.
- @fowles: handle regex empty match.
- @praetonus: readline history handling.
- Put unbox constructors on machine words into the vtable.
- @jonas-l: parse URL with omitted password.
- Adjust for ephemerality in cap_single().
- Finalisation always occurs.
- Type checking platform dependent FFI declarations on all platforms.
- Interface subtyping takes receiver capabilities into account.
- Pony-as-library support, particularly pony_register_thread().
- Bug in `HashMap._search`.
- Crashing gc bug caused by "force freeing" objects with finalizers.
- Bug in `String.compare` and `String.compare_sub`.
- Crashing gc bug from using `get` instead of `getorput` in `gc_markactor`.
- Add -rpath to the link command for library paths
- Simplify contains() method on HashMap.
- Lambda captures use the alias of the expression type.
- Trace boxed primitives in union types.
- Use -isystem for LLVM include directory only if it is not in search path.
- Union tuples as return type with machine words (issue #849)
- Incorrect \" handling in character literals
- Incorrect \' handling in string literals
- Compiler crash on type alias of a lambda type.
- Late detection of errors silently emitted in lexer/parser.
- Compiler crash when handling invalid lambda return types
- Memory leak fixed when something sent as iso is then sent as val.
- Compiler crash when handling object literal with uninitialized fields.
- Associate a nice name with function types based on the type of the function.
- Use the nice name for types when generating documentation.
- Compiler crash when generating C library for the exported actors containing functions with variadic return type contatining None
- AST Printing of string literals with quote characters.
- HTTP/1.1 connections are now persistent by default.
- Runtime crash when Main.create is a function instead of a constructor.
- Compiler bug where `as` operator with a lambda literal caused seg fault.
- String.read_int failure on lowest number in the range of signed integers.
- Regex incorrect of len variable when PCRE2_ERROR_NOMEMORY is encountered.
- No longer silently ignores lib paths containing parens on Windows.
- Make linking more dynamic and allow for overriding linker and linker arch.
- Fix issue with creating hex and octal strings if precision was specified.
- Correctly parses Windows 10 SDK versions, and includes new UCRT library when linking with Windows 10 SDK.
- Performance of Array.append and Array.concat (no unnecessary calls to push).
- Performance of Map.upsert and Map.update (don't replace existing keys)
- Segmentation fault from allocating zero-sized struct.
- Segmentation fault from serialising zero-sized array.
- Assertion failure from type-checking in invalid programs.
- Make the offset parameter of String.rfind inclusive of the given index.

### Added

- 32-bit ARM port.
- 32-bit X86 port.
- Embedded fields.
- C-style structs.
- Maybe[A] to encode C-style structs that aren't present.
- OpenFile and CreateFile primitives to return well-typed errors.
- @fowles: String.join
- Array slice, permute, reverse.
- Pooltrack and telemetry runtime builds.
- ifdef expressions for platform dependent code.
- User specified build flags.
- Pure Pony implementation of 128 bit integer maths for 32-bit platforms.
- UDP broadcast for both IPv4 and IPv6.
- Message batching.
- Case functions.
- Timeouts for PonyTest long tests.
- contains() method on HashMap
- contains() method on HashSet
- Support for empty sections in ini parsing.
- --verbose,-V option for compiler informational messages.
- Logger package
- `ArrayValues.rewind()` method.
- Nanos primitive in time package.
- Persistent package, with List and Map
- Custom chunk size for Stdin.
- Itertools package
- TCPConnection.expect
- TCPConnectionNotify.sentv
- HashMap.get_or_else
- ponytest TestHelper.expect_action, complete_action, and fail_action
- ponytest TestHelper.dispose_when_done
- copysign and infinite for floating point numbers
- contains() method on Array
- GC tracing with acquire/release semantics.
- pony_alloc_msg_size runtime function
- `net/WriteBuffer`
- `serialise` package.
- optional parameter in json objects, arrays, and doc to turn on pretty printing
- `DoNotOptimise` primitive
- `compact` method for `Array` and `String`
- `String.push_utf32()` method.
- Allow the use of a LLVM bitcode file for the runtime instead of a static library.
- add iterators to persistent/Map (`keys()`, `values()`, and `pairs()`)
- add notification of terminal resize
- `trim` and `trim_in_place` methods for `Array` and `String`.
- `is_null_terminated` and `null_terminated` methods for `String`.
- `from_iso_array` constructor on `String`.
- `Sort` primitive
- PonyBench package

### Changed

- Interfaces are invariant if they are structurally equivalent.
- Improved type checking with configuration management.
- Improved realloc behaviour after heap_alloc_large.
- Set-based upper bounds for generic constraints.
- Moved the position of a default capability in a type specification.
- Replaced '&' with 'addressof' for taking address in FFI calls.
- @jemc: use half-open ranges for String operations.
- Improved TCPConnection with a dynamically size of buffers
- Drop dynamic LTO detection in the build system.
- Parameterized Array.find and Array.rfind with a comparator.
- `this->` adapted types check match on the upper bounds.
- Renamed `identityof` to `digestof`.
- Moved and renamed `net/Buffer` to `buffered/Reader` and `buffered/Writer`.
- Print compiler error and info messages to stderr instead of stdout.
- `Hashmap.concat` now returns `this` rather than `None`
- Only allow single, internal underscores in numeric literals.
- `ponyc --version` now includes the build type (debug/release) in its output.
- Strings now grow and shrink geometrically.
- Embedded fields can now be constructed from complex expressions containing constructors
- Sendable members of non-sendable objects can be used in recover expressions in certain cases.
- ProcessNotify functions are passed a reference to ProcessMonitor.
- The constructor of `Options` doesn't require an `Env` anymore but just a simple `String` array.

## [0.2.1] - 2015-10-06

### Fixed

- Check shallow marking in heap_ismarked.

## [0.2.0] - 2015-10-05

### Fixed

- Handle internal pointers and recursion.
- Allow recursing through non-pony alloc'd memory in GC.
- Set an LLVM triple with no version stamp to prevent XCode 7 link warnings.
- use "path:" adds link paths only for the current build.
- Handle null characters in Strings and string literals.

### Added

- Platform indicators for LP64, LLP64, ILP32.
- Compile and link with LTO.
- Use Pointer[None] for void* in FFI.
- Root authority capability in Env.
- Fine grained capabilities for files and directories.
- Use Capsicum on FreeBSD.
- Apply can be sugared with type arguments.
- Search pony_packages directories for use commands.
- Buffer peek functions (@jemc)
- collections/Ring
- Promises package

### Changed

- Renamed some builtin types.
- abs() now returns an unsigned integer.
- Improved memory allocation speed.
- Reduced memory pressure.
- Scheduler steals when only the CD is on a scheduler thread queue.
- use commands searches ../pony_packages recursively similar to Node.js
- Readline uses a Promise to handle async responses.

## [0.1.7] - 2015-06-18

### Fixed

- Viewpoint adaptation with a type expression on the left-hand side.

### Added

- Pass Pony function pointers to C FFI.

### Changed

- The pony runtime now uses the same option parser as ponyc. A pony program exits if bad runtime args are provided.
- Output directory now created if it doesn't already exist.
- Improvements to automatic documentation generator.
- Union type for String.compare result.

## [0.1.6] - 2015-06-15

### Fixed

- ANSI stripping on zero length writes to stdout/stderr.
- More OS X 10.8 compatibility.
- SSL multithreading support.
- Nested tuple code generation.
- Only finalise blocked actors when detecting quiescence.
- URL parse error.

### Added

- Automatic documentation generator in the compiler.
- FreeBSD 10.1 support, thanks to Ben Laurie.
- Allow method calls on union types when the signatures are compatible.
- Subtyping of polymorphic methods.
- Primitive `_init` and `_final` for C library initialisation and shutdown.
- collections.Flags
- lambda sugar.

### Changed

- Separated the FFI '&' operator from the identityof operator.
- Operators on Set and Map are now persistent.
- use "file:..." becomes use "package:..."
- Allow "s at the end of triple-quoted strings.
- Allow behaviours and functions to be subtypes of each other.

## [0.1.5] - 2015-05-15

### Fixed

- OS X 10.8 compatibility.

## [0.1.4] - 2015-05-14

### Fixed

- Check whether parameters to behaviours, actor constructors and isolated constructors are sendable after flattening, to allow sendable type parameters to be used as parameters.
- Eliminate spurious "control expression" errors when another compile error has occurred.
- Handle circular package dependencies.
- Fixed ponyc options issue related to named long options with no arguments
- Cycle detector view_t structures are now reference counted.

### Added

- ANSI terminal handling on all platforms, including Windows.
- The lexer now allows underscore characters in numeric literals. This allows long numeric literals to be broken up for human readability.
- "Did you mean?" support when the compiler doesn't recognise a name but something similar is in scope.
- Garbage collection and cycle detection parameters can now be set from the command line.
- Added a FileStream wrapper to the file package.

### Changed

- When using a package without a package identifier (eg. `use "foo"` as opposed to `use f = "foo"`), a `Main` type in the package will not be imported. This allows all packages to include unit tests that are run from their included `Main` actor without causing name conflicts.
- The `for` sugar now wraps the `next()` call in a try expression that does a `continue` if an error is raised.

