#!/usr/bin/env bash
#
# mayhem/test.sh — known-answer tests for vkdt's input modules. mayhem/build.sh builds one
# non-sanitized self-test binary per module (mayhem/fuzz_module.c with -DSELFTEST); each one runs the module
# plugin entry points (init, modify_roi_out, read_source) on a fixture file and prints the image size,
# the return code and an FNV-1a hash of the pixel buffer it produced. This script asserts those against
# the values recorded from the seeds in mayhem/fuzz_i-*/testsuite (a no-op program prints nothing and fails).
set -uo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH
: "${SRC:=/mayhem}"
cd "$SRC"

emit_ctrf() {
  local tool="$1" passed="$2" failed="$3" skipped="${4:-0}" pending="${5:-0}" other="${6:-0}"
  local tests=$(( passed + failed + skipped + pending + other ))
  cat > "${CTRF_REPORT:-$SRC/ctrf-report.json}" <<JSON
{
  "results": {
    "tool": { "name": "$tool" },
    "summary": {
      "tests": $tests,
      "passed": $passed,
      "failed": $failed,
      "pending": $pending,
      "skipped": $skipped,
      "other": $other
    }
  }
}
JSON
  printf 'CTRF {"results":{"tool":{"name":"%s"},"summary":{"tests":%d,"passed":%d,"failed":%d,"pending":%d,"skipped":%d,"other":%d}}}\n' \
    "$tool" "$tests" "$passed" "$failed" "$pending" "$skipped" "$other"
  [ "$failed" -eq 0 ]
}

OUT="$SRC/mayhem/out"
export ASAN_OPTIONS=detect_leaks=0 # the i-raw self-test links rawspeed's sanitizer runtime
pass=0; fail=0
# module-define : fixture : expected output
check() {
  local def="$1" file="$2" want="$3" bin="$OUT/selftest_$1" got
  if [ ! -x "$bin" ]; then echo "missing $bin (build.sh should have built it)" >&2; fail=$((fail+1)); return; fi
  got=$("$bin" "$SRC/mayhem/$file" 2>/dev/null | grep '^RESULT ' || true)
  if [ "$got" = "RESULT $want" ]; then pass=$((pass+1)); echo "ok   $file"
  else fail=$((fail+1)); echo "FAIL $file: want '$want' got '$got'"; fi
}

check JPG fuzz_i-jpg/testsuite/plain.jpg "wd=16 ht=16 bytes=1024 ret=0 hash=8fd0f7529bf8118e"
check JPG fuzz_i-jpg/testsuite/icc.jpg   "wd=16 ht=16 bytes=1024 ret=0 hash=8fd0f7529bf8118e"
check PFM fuzz_i-pfm/testsuite/rgb.pfm   "wd=4 ht=2 bytes=128 ret=0 hash=aa95792965bb38d1"
check PFM fuzz_i-pfm/testsuite/grey.pfm  "wd=4 ht=2 bytes=32 ret=0 hash=3b1b85423b3e039d"
check HDR fuzz_i-hdr/testsuite/flat.hdr  "wd=8 ht=2 bytes=256 ret=0 hash=eaef42466e326b83"
check HDR fuzz_i-hdr/testsuite/rle.hdr   "wd=8 ht=2 bytes=256 ret=0 hash=598c65b1bbe83203"
check LUT fuzz_i-lut/testsuite/rgb_f32.lut   "wd=2 ht=2 bytes=64 ret=0 hash=07635c15bd8f4c47"
check LUT fuzz_i-lut/testsuite/rgba_ui8.lut  "wd=4 ht=4 bytes=64 ret=0 hash=65452646e8928107"
check LUT fuzz_i-lut/testsuite/ssbo_f16.lut  "wd=4 ht=4 bytes=32 ret=0 hash=71e469801b97b187"
check OBJ fuzz_i-obj/testsuite/tri.obj   "wd=2 ht=1 bytes=144 ret=0 hash=1a9d935d19106b73"
check OBJ fuzz_i-obj/testsuite/quad.obj  "wd=1 ht=1 bytes=72 ret=0 hash=0fe947ebd1bef027"
check BC1 fuzz_i-bc1/testsuite/8x8.bc1   "wd=8 ht=8 bytes=32 ret=0 hash=c71fb91bf8ca6c03"
check EXR fuzz_i-exr/testsuite/half.exr "wd=4 ht=2 bytes=64 ret=0 hash=eebe4e4e51c6c683"
check MLV fuzz_i-mlv/testsuite/clip.mlv "wd=16 ht=16 bytes=512 ret=0 hash=876b8a7e9ee16962"
check GRAPH fuzz_graph/testsuite/new.cfg "err=0 modules=2 frames=1 wd=1024"
check RAW fuzz_i-raw/testsuite/seed.dng "wd=8 ht=8 bytes=128 ret=0 hash=306c537b2ff38983"
check MCRAW fuzz_i-mcraw/testsuite/seed.mcraw "wd=64 ht=4 bytes=8192 ret=0 hash=a229bc36f1e53983"
check RC fuzz_rc/testsuite/vkdt.rc "err=0 theme=dark fontsize=12 scale=1.50 lastdir=/home/user/photos missing=-7"

# tools/read-icc: the display.profile it writes (gamma inverses, then the rec2020 -> display matrix)
check_icc() {
  local file="$1" want="$2" got dir
  dir=$(mktemp -d)
  got=$(cd "$dir" && "$OUT/selftest_ICC" "$SRC/mayhem/$file" >/dev/null 2>&1; cat display.profile 2>/dev/null | tr '\n' '|')
  rm -rf "$dir"
  if [ "$got" = "$want" ]; then pass=$((pass+1)); echo "ok   $file"
  else fail=$((fail+1)); echo "FAIL $file: want '$want' got '$got'"; fi
}
check_icc fuzz_read-icc/testsuite/srgb.icc    "0.454707 0.454707 0.454707|1.660657 -0.587725 -0.072981|-0.124684 1.132954 -0.008263|-0.018088 -0.100642 1.118487|"
check_icc fuzz_read-icc/testsuite/gamma18.icc "0.555315 0.555315 0.555315|1.660657 -0.587725 -0.072981|-0.124684 1.132954 -0.008263|-0.018088 -0.100642 1.118487|"

emit_ctrf "vkdt-module-known-answer" "$pass" "$fail"
