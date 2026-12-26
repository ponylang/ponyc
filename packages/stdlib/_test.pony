// Include ALL standard library packages here, even if they don't have tests.
// That way stdlib can be used to type check the whole standard library,
// generate docs for it, etc.
use "pony_test"
use assert = "assert"
use actor_pinning = "actor_pinning"
use backpressure= "backpressure"
use base64 = "encode/base64"
use binary_codec = "binary_codec"
use buffered = "buffered"
use byte_order = "byte_order"
use builtin_test = "builtin_test"
use bureaucracy = "bureaucracy"
use capsicum = "capsicum"
use cli = "cli"
use collections = "collections"
use collections_persistent = "collections/persistent"
use constrained_types = "constrained_types"
use crypto = "crypto"
use debug = "debug"
use files = "files"
use format = "format"
use http_client = "http_client"
use ini = "ini"
use iregex = "iregex"
use itertools = "itertools"
use json = "json"
use math = "math"
use net = "net"
use pony_bench = "pony_bench"
use pony_test = "pony_test"
use process = "process"
use promises = "promises"
use random = "random"
use runtime_info = "runtime_info"
use runtime_tracing = "runtime_tracing"
use signals = "signals"
use strings = "strings"
use term = "term"
use time = "time"
use uri = "uri"


actor \nodoc\ Main is TestList
  new create(env: Env) => PonyTest(env, this)
  new make() => None

  fun tag tests(test: PonyTest) =>
    // Tests below function across all systems and are listed alphabetically
    actor_pinning.Main.make().tests(test)
    base64.Main.make().tests(test)
    binary_codec.Main.make().tests(test)
    buffered.Main.make().tests(test)
    byte_order.Main.make().tests(test)
    builtin_test.Main.make().tests(test)
    bureaucracy.Main.make().tests(test)
    cli.Main.make().tests(test)
    collections.Main.make().tests(test)
    collections_persistent.Main.make().tests(test)
    constrained_types.Main.make().tests(test)
    crypto.Main.make().tests(test)
    files.Main.make().tests(test)
    format.Main.make().tests(test)
    http_client.Main.make().tests(test)
    ini.Main.make().tests(test)
    iregex.Main.make().tests(test)
    itertools.Main.make().tests(test)
    json.Main.make().tests(test)
    math.Main.make().tests(test)
    net.Main.make().tests(test)
    pony_bench.Main.make().tests(test)
    pony_test.Main.make().tests(test)
    process.Main.make().tests(test)
    promises.Main.make().tests(test)
    random.Main.make().tests(test)
    runtime_info.Main.make().tests(test)
    runtime_tracing.Main.make().tests(test)
    signals.Main.make().tests(test)
    strings.Main.make().tests(test)
    term.Main.make().tests(test)
    time.Main.make().tests(test)
    uri.Main.make().tests(test)

  fun @runtime_override_defaults(rto: RuntimeOptions) =>
    rto.ponynoblock = true
