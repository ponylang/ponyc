## Fix building ponyc with gcc 10

Building ponyc with gcc 10.2, the compiler that Debian 11 and the 64-bit Raspberry Pi OS built on it ship, stopped with a `-Wconversion` error in `src/libponyc/type/subtype.c`. ponyc now builds with it.
