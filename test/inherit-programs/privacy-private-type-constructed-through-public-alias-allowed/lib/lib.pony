primitive _Auth

type Auth is _Auth

primitive Lib
  fun privileged(a: Auth): String => "privileged action done"
