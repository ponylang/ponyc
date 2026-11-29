primitive _Auth
  new _create() => None

type Auth is _Auth

primitive Lib
  fun mint(): Auth => _Auth._create()
  fun privileged(a: Auth): String => "privileged action done"
