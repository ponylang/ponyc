{ pkgs, common, sources, src }:
common.stdenv.mkDerivation {
  pname = "ponyc-libs";
  version = pkgs.lib.removeSuffix "\n" (builtins.readFile (src + "/VERSION"));
  inherit src;
  inherit (common) nativeBuildInputs buildInputs;
  dontUseCmakeConfigure = true;
  dontStrip = true;
  dontMoveLib64 = true;
  enableParallelBuilding = true;

  configurePhase = ''
    runHook preConfigure
    runHook postConfigure
  '';

  buildPhase = ''
    runHook preBuild
    cmake -DJOBS="$NIX_BUILD_CORES" \
      -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++ \
      -DCMAKE_INSTALL_PREFIX="$out" \
      -DPONYC_LLVM_ARCHIVE=${sources.llvm} \
      -DPONYC_GBENCHMARK_URL=${sources.benchmark} \
      -DPONYC_GOOGLETEST_URL=${sources.googletest} \
      -P lib/build-libs.cmake
    runHook postBuild
  '';

  installPhase = ''
    runHook preInstall
    runHook postInstall
  '';

  passthru.llvmRevision = sources.llvmRevision;
}
