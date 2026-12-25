interface ref _LinuxPidfdProbe
  fun ref clone3_supported(): Bool
  fun ref pidfd_open_self(): (I32, I32)
  fun ref close_fd(fd: U32)

class _RealLinuxPidfdProbe is _LinuxPidfdProbe
  fun ref clone3_supported(): Bool =>
    ifdef linux then
      @ponyint_clone3_supported()
    else
      false
    end

  fun ref pidfd_open_self(): (I32, I32) =>
    ifdef linux then
      let fd = @ponyint_pidfd_open(@getpid())
      (fd, @pony_os_errno())
    else
      (-1, 0)
    end

  fun ref close_fd(fd: U32) =>
    ifdef linux then
      @close(fd)
    end
