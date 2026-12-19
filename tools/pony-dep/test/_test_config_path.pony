use "files"
use "pony_test"

use dep = ".."

class \nodoc\ iso _TestConfigPathBareFilename is UnitTest
  fun name(): String => "ConfigPath.dir resolves bare filename to '.'"

  fun apply(h: TestHelper) =>
    h.assert_eq[String](".", dep.ConfigPath.dir("dep.conf"))

class \nodoc\ iso _TestConfigPathDotSlash is UnitTest
  fun name(): String => "ConfigPath.dir resolves './file' to '.'"

  fun apply(h: TestHelper) =>
    h.assert_eq[String](".", dep.ConfigPath.dir("./dep.conf"))

class \nodoc\ iso _TestConfigPathRelative is UnitTest
  fun name(): String => "ConfigPath.dir resolves relative paths"

  fun apply(h: TestHelper) =>
    h.assert_eq[String]("sub", dep.ConfigPath.dir("sub/dep.conf"))
    h.assert_eq[String]("a/b/c", dep.ConfigPath.dir("a/b/c/dep.conf"))
    h.assert_eq[String]("..", dep.ConfigPath.dir("../dep.conf"))

class \nodoc\ iso _TestConfigPathRedundantSegments is UnitTest
  fun name(): String => "ConfigPath.dir cleans redundant path segments"

  fun apply(h: TestHelper) =>
    h.assert_eq[String]("sub", dep.ConfigPath.dir("sub/./dep.conf"))
    h.assert_eq[String](".", dep.ConfigPath.dir("sub/../dep.conf"))
    h.assert_eq[String]("a", dep.ConfigPath.dir("a/b/../dep.conf"))

class \nodoc\ iso _TestConfigPathAbsolute is UnitTest
  fun name(): String => "ConfigPath.dir resolves absolute paths"

  fun apply(h: TestHelper) =>
    h.assert_eq[String]("/tmp", dep.ConfigPath.dir("/tmp/dep.conf"))
    h.assert_eq[String]("/", dep.ConfigPath.dir("/dep.conf"))
    h.assert_eq[String]("/", dep.ConfigPath.dir("/"))

class \nodoc\ iso _TestConfigPathTrailingSlashAndEmpty is UnitTest
  fun name(): String => "ConfigPath.dir handles trailing slashes and empty"

  fun apply(h: TestHelper) =>
    h.assert_eq[String](".", dep.ConfigPath.dir("dep.conf/"))
    h.assert_eq[String]("sub", dep.ConfigPath.dir("sub/dep.conf/"))
    h.assert_eq[String](".", dep.ConfigPath.dir(""))
    h.assert_eq[String](".", dep.ConfigPath.dir("."))

class \nodoc\ iso _TestConfigPathNetwork is UnitTest
  fun name(): String => "ConfigPath.dir handles network paths"

  fun apply(h: TestHelper) =>
    h.assert_eq[String](
      "//host/share/", dep.ConfigPath.dir("//host/share/dep.conf"))

class \nodoc\ iso _TestConfigPathWindows is UnitTest
  fun name(): String => "ConfigPath.dir handles Windows drive paths"

  fun apply(h: TestHelper) =>
    ifdef windows then
      h.assert_eq[String]("C:/dir", dep.ConfigPath.dir("C:\\dir\\dep.conf"))
      h.assert_eq[String]("C:/", dep.ConfigPath.dir("C:\\dep.conf"))
      h.assert_eq[String]("C:sub", dep.ConfigPath.dir("C:sub\\dep.conf"))
      h.assert_eq[String]("C:..", dep.ConfigPath.dir("C:..\\dep.conf"))
      let cwd = Path.cwd()
      let vol = Path.volume(cwd)
      if vol.size() > 0 then
        h.assert_eq[String](cwd, dep.ConfigPath.dir(vol + "dep.conf"))
        h.assert_eq[String](
          cwd, dep.ConfigPath.dir(vol + "sub\\..\\dep.conf"))
      end
      let c_dir = dep.ConfigPath.dir("C:dep.conf")
      h.assert_true(Path.is_abs(c_dir))
      h.assert_eq[String](
        Path.abs("C:dep.conf"), Path.join(c_dir, "dep.conf"))
    end
