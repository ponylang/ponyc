## Fix ponyc not reporting a failed write of a C export header

When a package has `\c_api\` types, ponyc writes a C header for it. If writing that header failed, for example because the disk was full, ponyc didn't notice. The build carried on with a partial header, and any error came later with a message that didn't point at the header. Now the build stops with an error that names the header and, when the system reports one, the reason. ponyc also removes the partial header.
