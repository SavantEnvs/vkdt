// Writes the i-mlv seed: a 16x16, 14 bit RAW clip with one frame (MLVI, RAWI and VIDF blocks).
// cc -I src/pipe/modules/i-mlv mayhem/gen_mlv_seed.c -o gen && ./gen mayhem/fuzz_i-mlv/testsuite/clip.mlv
// With a second argument ("full") it writes a clip that carries every block type the reader knows
// (EXPO, LENS, ELNS, WBAL, STYL, RTCI, IDNT, INFO, DISO, VERS, DARK, AUDF, ...), so the fuzzer starts
// with each block parser reached.
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "mlv.h"
int main(int argc, char **argv)
{
  FILE *f = fopen(argv[1], "wb");
  if(!f) return 1;
  mlv_file_hdr_t m = {0};
  memcpy(m.fileMagic, "MLVI", 4); m.blockSize = sizeof(m); memcpy(m.versionString, "v2.0", 4);
  m.fileCount = 1; m.videoClass = 1; m.videoFrameCount = 1; m.sourceFpsNom = 24000; m.sourceFpsDenom = 1000;
  fwrite(&m, sizeof(m), 1, f);
  mlv_rawi_hdr_t r = {0};
  memcpy(r.blockType, "RAWI", 4); r.blockSize = sizeof(r); r.xRes = 16; r.yRes = 16;
  r.raw_info.api_version = 1; r.raw_info.width = 16; r.raw_info.height = 16; r.raw_info.pitch = 28;
  r.raw_info.frame_size = 448; r.raw_info.bits_per_pixel = 14; r.raw_info.black_level = 2048; r.raw_info.white_level = 15000;
  fwrite(&r, sizeof(r), 1, f);
  if(argc > 2)
  {
#define BLK(T, S, ...) { S b = {0}; memcpy(b.blockType, T, 4); b.blockSize = sizeof(b); __VA_ARGS__; fwrite(&b, sizeof(b), 1, f); }
    BLK("WAVI", mlv_wavi_hdr_t, b.format = 1; b.channels = 2; b.samplingRate = 48000; b.bytesPerSecond = 192000; b.blockAlign = 4; b.bitsPerSample = 16)
    BLK("EXPO", mlv_expo_hdr_t, b.isoValue = 100; b.shutterValue = 10000)
    BLK("LENS", mlv_lens_hdr_t, b.focalLength = 50; b.aperture = 280; memcpy(b.lensName, "EF50mm", 7))
    BLK("ELNS", mlv_elns_hdr_t, b.focalLengthMin = 1)
    BLK("WBAL", mlv_wbal_hdr_t, b.wb_mode = 1; b.kelvin = 5500)
    BLK("STYL", mlv_styl_hdr_t, b.contrast = 1)
    BLK("RTCI", mlv_rtci_hdr_t, b.tm_year = 124; b.tm_mon = 5; b.tm_mday = 12)
    BLK("IDNT", mlv_idnt_hdr_t, memcpy(b.cameraName, "Canon EOS 5D Mark III", 22); b.cameraModel = 0x80000285)
    BLK("DISO", mlv_diso_hdr_t, b.timestamp = 1)
    BLK("MARK", mlv_mark_hdr_t, )
    BLK("ELVL", mlv_elvl_hdr_t, )
    BLK("DEBG", mlv_debg_hdr_t, )
    BLK("VERS", mlv_vers_hdr_t, )
    BLK("DARK", mlv_dark_hdr_t, )
    BLK("NULL", mlv_hdr_t, )
    BLK("AUDF", mlv_audf_hdr_t, b.frameNumber = 0)
    mlv_info_hdr_t in = {0};
    memcpy(in.blockType, "INFO", 4); in.blockSize = sizeof(in) + 8;
    fwrite(&in, sizeof(in), 1, f); fwrite("a=b;c=d\0", 8, 1, f);
  }
  mlv_vidf_hdr_t v = {0};
  memcpy(v.blockType, "VIDF", 4); v.blockSize = sizeof(v) + 448; v.frameNumber = 0;
  fwrite(&v, sizeof(v), 1, f);
  uint8_t px[448];
  for(int i = 0; i < 448; i++) px[i] = i * 7;
  fwrite(px, 448, 1, f);
  fclose(f);
  return 0;
}
