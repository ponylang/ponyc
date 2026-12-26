primitive _DirectoryNames
  """
  Reads the names in an open directory, without "." and "..". Raises an error
  if a read fails. The caller closes the directory. POSIX only.
  """
  fun apply(dir: Pointer[_DirectoryHandle] tag): Array[String] iso^ ? =>
    ifdef posix then
      recover
        let names = Array[String]

        while true do
          let name = @ponyint_unix_readdir(dir)

          if name.is_null() then
            if @pony_os_errno() != 0 then error end
            break
          end

          names.push(recover String.from_cstring(consume name) end)
        end

        names
      end
    else
      error
    end
