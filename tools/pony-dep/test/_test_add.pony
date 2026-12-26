use "files"
use "net"
use "pony_test"
use "time"

use dep = ".."

actor \nodoc\ _TestAddNotify is dep.AddNotify
  let _h: TestHelper
  let _expect_failed: Bool
  let _expected_message: (String val | None)

  new create(
    h: TestHelper,
    expect_failed: Bool = false,
    expected_message: (String val | None) = None)
  =>
    _h = h
    _expect_failed = expect_failed
    _expected_message = expected_message

  be add_failed(message: String val) =>
    if not _expect_failed then
      _h.fail("unexpected add_failed: " + message)
    end
    match _expected_message
    | let sub: String val =>
      _h.assert_true(
        message.contains(sub),
        "expected message containing '" + sub +
          "' but got '" + message + "'")
    end
    _h.complete(true)

  be add_succeeded() =>
    if _expect_failed then
      _h.fail("expected add_failed but got add_succeeded")
    end
    _h.complete(true)

class \nodoc\ _TestAddUnsupportedType is UnitTest
  fun name(): String => "Add rejects unsupported dep type"

  fun apply(h: TestHelper) ? =>
    h.long_test(5_000_000_000)
    let tmp = _TestHelper.tmp_dir(h)?
    let config_path = Path.join(tmp.path.path, "pony.deps")
    let auth = FileAuth(h.env.root)
    dep.Add(
      h.env,
      dep.ConfigAccess(auth, config_path),
      _TestAddNotify(
        h where expect_failed = true,
        expected_message = "unsupported dep type"),
      "foo",
      "https://example.com/foo.par"
      where dep_type = "git")

class \nodoc\ _TestAddDuplicateName is UnitTest
  fun name(): String => "Add rejects duplicate dep name"

  fun apply(h: TestHelper) ? =>
    h.long_test(5_000_000_000)
    let tmp = _TestHelper.tmp_dir(h)?
    let config_path =
      _ConfigTestHelper.write_config(
        tmp.path,
        "version 1\n" +
        "\n" +
        "dep foo\n" +
        "  type par\n" +
        "  url https://example.com/foo.par\n" +
        "  hash skip\n" +
        "end\n")?
    let auth = FileAuth(h.env.root)
    dep.Add(
      h.env,
      dep.ConfigAccess(auth, config_path),
      _TestAddNotify(
        h where expect_failed = true,
        expected_message = "already exists"),
      "foo",
      "https://example.com/foo2.par")

class \nodoc\ _TestAddInvalidName is UnitTest
  fun name(): String => "Add rejects invalid dep name"

  fun apply(h: TestHelper) ? =>
    h.long_test(5_000_000_000)
    let tmp = _TestHelper.tmp_dir(h)?
    let config_path = Path.join(tmp.path.path, "pony.deps")
    let auth = FileAuth(h.env.root)
    dep.Add(
      h.env,
      dep.ConfigAccess(auth, config_path),
      _TestAddNotify(
        h where expect_failed = true,
        expected_message = "invalid character"),
      "foo/bar",
      "https://example.com/foo.par")

class \nodoc\ _TestAddConfigParseError is UnitTest
  fun name(): String => "Add fails on config parse error"

  fun apply(h: TestHelper) ? =>
    h.long_test(5_000_000_000)
    let tmp = _TestHelper.tmp_dir(h)?
    let config_path =
      _ConfigTestHelper.write_config(tmp.path, "garbage content\n")?
    let auth = FileAuth(h.env.root)
    dep.Add(
      h.env,
      dep.ConfigAccess(auth, config_path),
      _TestAddNotify(
        h where expect_failed = true,
        expected_message = "expected 'version"),
      "foo",
      "https://example.com/foo.par")

actor \nodoc\ _TestPathCleanup
  let _paths: Array[FilePath] val

  new create(paths: Array[FilePath] val) =>
    _paths = paths

  be dispose() =>
    for p in _paths.values() do
      p.remove()
    end

primitive \nodoc\ _TestArchiveBuilder
  fun build(auth: FileAuth, tmp_dir: FilePath): (Array[U8] val, String val) ? =>
    let src_dir = tmp_dir.join("src")?
    if not src_dir.mkdir() then error end
    let src_file = src_dir.join("pkg.pony")?
    match CreateFile(src_file)
    | let f: File =>
      f.print("primitive Pkg")
      f.dispose()
    else
      error
    end

    let par_file = tmp_dir.join("pkg.par")?
    let expected_hash: String val =
      match dep.Pack(auth, src_dir.path, par_file.path where hash = true)
      | let s: String val => s
      else
        error
      end

    let bytes: Array[U8] val =
      match OpenFile(par_file)
      | let f: File =>
        let data = f.read(f.size())
        f.dispose()
        consume data
      else
        error
      end

    (bytes, expected_hash)

actor \nodoc\ _TestArchiveServer
  is (TCPConnectionActor & ServerLifecycleEventReceiver)
  var _tcp_connection: TCPConnection = TCPConnection.none()
  let _h: TestHelper
  let _archive: Array[U8] val
  embed _buf: String ref = String
  var _responded: Bool = false

  new create(fd: U32, h: TestHelper, archive: Array[U8] val) =>
    _h = h
    _archive = archive
    _tcp_connection =
      TCPConnection.server(TCPServerAuth(h.env.root), fd, this, this)

  fun ref _connection(): TCPConnection =>
    _tcp_connection

  fun ref _on_start_failure(reason: StartFailureReason) =>
    _h.fail("Test archive server start failed")

  fun ref _on_received(data: Array[U8] iso): ReadAction =>
    if _responded then return KeepReading end
    _buf.append(consume data)
    if not _buf.contains("\r\n\r\n") then
      return KeepReading
    end
    _responded = true
    let header: String val =
      "HTTP/1.1 200 OK\r\n" +
      "Content-Length: " + _archive.size().string() + "\r\n" +
      "Connection: close\r\n\r\n"
    _tcp_connection
      .> send(header)
      .send(_archive)
    KeepReading

actor \nodoc\ _TestAddVerifyNotify is dep.AddNotify
  let _h: TestHelper
  let _auth: FileAuth
  let _config_path: String val
  let _work_dir: String val
  let _dep_name: String val
  let _expected_url: String val
  let _expected_hash: String val

  new create(
    h: TestHelper,
    auth: FileAuth,
    config_path: String val,
    work_dir: String val,
    dep_name: String val,
    expected_url: String val,
    expected_hash: String val)
  =>
    _h = h
    _auth = auth
    _config_path = config_path
    _work_dir = work_dir
    _dep_name = dep_name
    _expected_url = expected_url
    _expected_hash = expected_hash

  be add_failed(message: String val) =>
    _h.fail("unexpected add_failed: " + message)
    _h.complete(false)

  be add_succeeded() =>
    let config_fp = FilePath(_auth, _config_path)
    let is_file = try FileInfo(config_fp)?.file else false end
    _h.assert_true(is_file, "expected regular config file at " + _config_path)

    let temp_dir = Path.join(_work_dir, ".pony-dep-add-" + _dep_name)
    _h.assert_false(
      FilePath(_auth, temp_dir).exists(),
      "expected temp dir to be removed: " + temp_dir)

    match OpenFile(config_fp)
    | let f: File =>
      let raw: String val = f.read_string(f.size())
      f.dispose()
      match \exhaustive\ dep.ConfigParser(raw)
      | let cf: dep.ConfigFile =>
        _h.assert_eq[USize](1, cf.deps.size())
        try
          let entry = cf.deps(0)?
          _h.assert_eq[String](_dep_name, entry.name)
          _h.assert_eq[String](_expected_url, entry.url)
          _h.assert_eq[String](_expected_hash, entry.hash)
        else
          _h.fail("missing dep entry in config")
        end
      | let e: dep.ConfigError =>
        _h.fail("failed to parse written config: " + e.string())
      end
    else
      _h.fail("cannot open written config: " + _config_path)
    end
    _h.complete(true)

actor \nodoc\ _TestArchiveListener is TCPListenerActor
  var _tcp_listener: TCPListener = TCPListener.none()
  let _h: TestHelper
  let _auth: FileAuth
  let _archive: Array[U8] val
  let _expected_hash: String val
  let _config_path: String val
  let _dep_name: String val
  let _url_host: String val
  embed _servers: Array[_TestArchiveServer] = Array[_TestArchiveServer]

  new create(
    h: TestHelper,
    auth: FileAuth,
    archive: Array[U8] val,
    expected_hash: String val,
    config_path: String val,
    dep_name: String val,
    host: String val = "127.0.0.1",
    url_host: String val = "127.0.0.1")
  =>
    _h = h
    _auth = auth
    _archive = archive
    _expected_hash = expected_hash
    _config_path = config_path
    _dep_name = dep_name
    _url_host = url_host
    _tcp_listener = TCPListener(TCPListenAuth(h.env.root), host, "0", this)

  fun ref _listener(): TCPListener =>
    _tcp_listener

  fun ref _on_accept(fd: U32): _TestArchiveServer =>
    let server = _TestArchiveServer(fd, _h, _archive)
    _servers.push(server)
    server

  fun ref _on_listening() =>
    let port = _tcp_listener.local_address().port().string()
    let url: String val = "http://" + _url_host + ":" + port + "/pkg.par"
    let work_dir = dep.ConfigPath.dir(_config_path)
    dep.Add.from_config_path(
      _h.env,
      _auth,
      _config_path,
      _TestAddVerifyNotify(
        _h, _auth, _config_path, work_dir, _dep_name, url, _expected_hash),
      _dep_name,
      url)

  fun ref _on_listen_failure() =>
    _h.fail("Unable to open test archive listener")
    _h.complete(false)

  fun ref _on_closed() =>
    for s in _servers.values() do
      s.dispose()
    end

class \nodoc\ iso _TestAddBareConfigFilename is UnitTest
  fun name(): String => "Add succeeds with existing bare config filename"

  fun apply(h: TestHelper) ? =>
    let auth = FileAuth(h.env.root)
    let tmp = _TestHelper.tmp_dir(h)?
    let suffix = Time.nanos().string()
    let dep_name: String val = "bare-existing-" + suffix
    let config_path: String val =
      "pony-dep-test-bare-existing-" + suffix + ".deps"
    let config_fp = FilePath(auth, config_path)
    let temp_fp = FilePath(auth, ".pony-dep-add-" + dep_name)
    h.dispose_when_done(
      _TestPathCleanup(recover val [config_fp; temp_fp; tmp.path] end))

    (let archive, let expected_hash) =
      _TestArchiveBuilder.build(auth, tmp.path)?
    match CreateFile(config_fp)
    | let f: File =>
      f.print("version 1")
      f.dispose()
    else
      error
    end

    h.long_test(10_000_000_000)
    let listener =
      _TestArchiveListener(
        h, auth, archive, expected_hash, config_path, dep_name)
    h.dispose_when_done(listener)

class \nodoc\ iso _TestAddBareConfigNewFile is UnitTest
  fun name(): String => "Add creates bare config file when absent"

  fun apply(h: TestHelper) ? =>
    let auth = FileAuth(h.env.root)
    let tmp = _TestHelper.tmp_dir(h)?
    let suffix = Time.nanos().string()
    let dep_name: String val = "bare-new-" + suffix
    let config_path: String val =
      "pony-dep-test-bare-new-" + suffix + ".deps"
    let config_fp = FilePath(auth, config_path)
    let temp_fp = FilePath(auth, ".pony-dep-add-" + dep_name)
    h.dispose_when_done(
      _TestPathCleanup(recover val [config_fp; temp_fp; tmp.path] end))

    (let archive, let expected_hash) =
      _TestArchiveBuilder.build(auth, tmp.path)?

    h.long_test(10_000_000_000)
    let listener =
      _TestArchiveListener(
        h, auth, archive, expected_hash, config_path, dep_name)
    h.dispose_when_done(listener)

class \nodoc\ iso _TestAddNestedConfigPath is UnitTest
  fun name(): String => "Add succeeds with nested config path"

  fun apply(h: TestHelper) ? =>
    let auth = FileAuth(h.env.root)
    let tmp = _TestHelper.tmp_dir(h)?
    h.dispose_when_done(_TestPathCleanup(recover val [tmp.path] end))

    (let archive, let expected_hash) =
      _TestArchiveBuilder.build(auth, tmp.path)?
    let sub_dir = tmp.path.join("sub")?
    if not sub_dir.mkdir() then error end
    let config_path: String val = Path.join(sub_dir.path, "dep.conf")
    let dep_name: String val = "nested-dep"

    h.long_test(10_000_000_000)
    let listener =
      _TestArchiveListener(
        h, auth, archive, expected_hash, config_path, dep_name)
    h.dispose_when_done(listener)

class \nodoc\ iso _TestAddFromIPv6Address is UnitTest
  fun name(): String => "Add succeeds with an IPv6 address in the URL"

  fun apply(h: TestHelper) ? =>
    if DNS.ip6(DNSAuth(h.env.root), "::1", "0").size() == 0 then
      h.log("no IPv6 on this machine")
      return
    end

    let auth = FileAuth(h.env.root)
    let tmp = _TestHelper.tmp_dir(h)?
    h.dispose_when_done(_TestPathCleanup(recover val [tmp.path] end))

    (let archive, let expected_hash) =
      _TestArchiveBuilder.build(auth, tmp.path)?
    let config_path: String val = Path.join(tmp.path.path, "dep.conf")

    h.long_test(10_000_000_000)
    let listener =
      _TestArchiveListener(
        h,
        auth,
        archive,
        expected_hash,
        config_path,
        "ipv6-dep",
        "::1",
        "[::1]")
    h.dispose_when_done(listener)
