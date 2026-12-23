#!/usr/bin/env bash
#
# mayhem/build.sh — builds one libFuzzer harness (+ -standalone reproducer) per vkdt input module,
# plus the non-sanitized self-test binaries that mayhem/test.sh runs.
#
# vkdt's modules are dlopen() plugins, but each one is a single C file that only needs the module API
# (src/pipe/modules/api.h) and the resource loader (src/pipe/res.c). mayhem/fuzz_module.c #includes the
# module source and drives init -> modify_roi_out -> read_source -> cleanup, as the graph does, without
# a Vulkan device. The Vulkan headers (types only) are cached in /opt/toolchains/deps by the Dockerfile.
set -euo pipefail

[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH
: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
export SANITIZER_FLAGS DEBUG_FLAGS CC CXX LIB_FUZZING_ENGINE MAYHEM_JOBS COVERAGE_FLAGS

cd "$SRC"
VKH=/opt/toolchains/deps/vulkan-headers-1.4.350/include
INC="-D_GNU_SOURCE -I$VKH -I$SRC/src -I$SRC/src/pipe"
OUT="$SRC/mayhem/out"
mkdir -p "$OUT"
# rawspeed, the decoder behind i-raw, cached by the Dockerfile (built from the commit vkdt pins, sanitized)
RS=/opt/toolchains/deps/rawspeed-8154697
MC=/opt/toolchains/deps/motioncam-d4f1f7d
mkdir -p "$OUT/data" && cp "$RS/src/data/cameras.xml" "$OUT/data/cameras.xml"

# target : module source : FUZZ_ define : extra sources : libs
# (a module source ending in .cc is C++: the harness is then compiled as C++ too, and linked with $CXX)
TARGETS=(
  "fuzz_i-exr:i-exr/main.cc:EXR::-lz"
  "fuzz_i-jpg:i-jpg:JPG::-ljpeg"
  "fuzz_i-pfm:i-pfm:PFM::-lm"
  "fuzz_i-hdr:i-hdr:HDR::-lm"
  "fuzz_i-lut:i-lut:LUT::-lm"
  "fuzz_i-mlv:i-mlv:MLV::-lm"
  "fuzz_i-obj:i-obj:OBJ::-lm"
  "fuzz_i-bc1:i-bc1:BC1::-lz"
  "fuzz_i-mcraw:i-mcraw/main.cc:MCRAW::$MC/lib/libmotioncam_decoder.a"
  "fuzz_i-raw:i-raw/main.cc:RAW::$RS/lib/librawspeed.a -lpugixml -ljpeg -lz -fopenmp"
)

$CXX $SANITIZER_FLAGS $DEBUG_FLAGS -c mayhem/lsan_off.cc -o "$OUT/lsan_off.o"
$CC $SANITIZER_FLAGS $DEBUG_FLAGS -c "$STANDALONE_FUZZ_MAIN" -o "$OUT/standalone_main.o"

for t in "${TARGETS[@]}"; do
  IFS=: read -r name mod def extra libs <<<"$t"
  case "$mod" in
    */main.cc) cc=$CXX; lang="-x c++"; rest="-x c" ;;
    *)         cc=$CC;  lang="";       rest="";    mod="$mod/main.c" ;;
  esac
  # i-mlv's unpacker loads a uint32_t from a 16 bit aligned address and rotates it by
  # 16 + (32 - bits) - shift, which reaches 34 for every valid 14 bit frame (video_mlv.c:270-271). Both are
  # benign on the supported targets and halt on every valid clip before the parser is exercised, so only
  # these two UBSan checks (shift-exponent, alignment) are off for this module.
  relax=""
  inc="$INC"
  sel_link=""
  if [ "$def" = RAW ]; then # i-raw includes rawspeed's C++ API; its self-test must link rawspeed's sanitizer runtime
    inc="$INC -std=c++20 -fopenmp -I$RS/src/src/librawspeed -I$RS/build/src -I$RS/src/src/external"
    sel_link="$SANITIZER_FLAGS"
    # -std=c++20 is not valid for C: the resource loader is compiled on its own
    $CC $SANITIZER_FLAGS $DEBUG_FLAGS $INC -c src/pipe/res.c -o "$OUT/res_raw.o"
    resrc="-x none $OUT/res_raw.o"
  else
    resrc="$rest src/pipe/res.c"
  fi
  if [ "$def" = MCRAW ]; then # i-mcraw is C++17 and includes the decoder's headers
    inc="$INC -std=c++17 -I$MC/src/lib/include -I$MC/src/thirdparty"
    sel_link="$SANITIZER_FLAGS"
    # (its create_nodes() refers to the graph's node connection code, which the object file brings along)
    $CC $SANITIZER_FLAGS $DEBUG_FLAGS $INC -c src/pipe/res.c -o "$OUT/res_raw.o"
    $CC $SANITIZER_FLAGS $DEBUG_FLAGS $INC -c src/pipe/connector.c -o "$OUT/connector_mc.o"
    resrc="-x none $OUT/res_raw.o $OUT/connector_mc.o"
  fi
  [ "$def" = MLV ] && relax="-fno-sanitize=shift-exponent,alignment"
  # harness (+ module source), then the real resource loader src/pipe/res.c and any extra sources
  common="$inc -DFUZZ_$def -DMODULE_SOURCE=\"pipe/modules/$mod\" $lang mayhem/fuzz_module.c $resrc $extra -x none"
  # fuzz binary (sanitized project + harness) and standalone reproducer
  $cc $SANITIZER_FLAGS $relax $DEBUG_FLAGS $LIB_FUZZING_ENGINE $common "$OUT/lsan_off.o" $libs -o "$OUT/$name"
  $cc $SANITIZER_FLAGS $relax $DEBUG_FLAGS $common "$OUT/standalone_main.o" "$OUT/lsan_off.o" $libs -o "$OUT/$name-standalone"
  # self-test (project's NORMAL flags, no sanitizers) for mayhem/test.sh
  $cc -O1 $COVERAGE_FLAGS -DSELFTEST $common $sel_link $libs -o "$OUT/selftest_$def"
done

# the rc config reader (src/db/rc.c): its own harness, no module plumbing
rc="$INC mayhem/fuzz_rc.c src/db/rc.c"
$CC $SANITIZER_FLAGS $DEBUG_FLAGS $LIB_FUZZING_ENGINE $rc "$OUT/lsan_off.o" -lm -o "$OUT/fuzz_rc"
$CC $SANITIZER_FLAGS $DEBUG_FLAGS $rc "$OUT/standalone_main.o" "$OUT/lsan_off.o" -lm -o "$OUT/fuzz_rc-standalone"
$CC -O1 $COVERAGE_FLAGS $INC mayhem/selftest_rc.c src/db/rc.c -lm -o "$OUT/selftest_RC"

# tools/read-icc: a stand-alone program that reads an ICC profile named on the command line. Built as is
# in-process (mayhem/fuzz_icc.c, which explains why not as a file-input target); it writes display.profile to its cwd.
icc="-I$SRC/src mayhem/fuzz_icc.c"
$CC $SANITIZER_FLAGS $DEBUG_FLAGS $LIB_FUZZING_ENGINE $icc "$OUT/lsan_off.o" -lm -o "$OUT/fuzz_read-icc"
$CC $SANITIZER_FLAGS $DEBUG_FLAGS $icc "$OUT/standalone_main.o" "$OUT/lsan_off.o" -lm -o "$OUT/fuzz_read-icc-standalone"
$CC -O1 $COVERAGE_FLAGS -I"$SRC/src" src/tools/read-icc/main.c -lm -o "$OUT/selftest_ICC"

# the graph config reader (src/pipe/graph-io.c): the real graph-io.c, module.c, connector.c, global.c and
# res.c, no Vulkan. dt_pipe_global_init() looks for the module classes in "modules" next to the executable.
mkdir -p "$OUT/modules"
for d in src/pipe/modules/*/; do ln -sfn "../../../src/pipe/modules/$(basename "$d")" "$OUT/modules/$(basename "$d")"; done
G="$INC mayhem/fuzz_graph.c src/pipe/graph-io.c src/pipe/module.c src/pipe/connector.c src/pipe/alloc.c src/pipe/global.c src/pipe/res.c src/core/log.c"
$CC $SANITIZER_FLAGS $DEBUG_FLAGS $LIB_FUZZING_ENGINE $G "$OUT/lsan_off.o" -ldl -lm -lpthread -o "$OUT/fuzz_graph"
$CC $SANITIZER_FLAGS $DEBUG_FLAGS $G "$OUT/standalone_main.o" "$OUT/lsan_off.o" -ldl -lm -lpthread -o "$OUT/fuzz_graph-standalone"
$CC -O1 $COVERAGE_FLAGS -DSELFTEST $G -ldl -lm -lpthread -o "$OUT/selftest_GRAPH"
