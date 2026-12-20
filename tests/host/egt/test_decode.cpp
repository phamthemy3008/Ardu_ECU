// Frame decode table: datasheet examples, fault bits, structural rejects, range limits, log glitch words.
#include "egt_test.h"

#include <string.h>

namespace {

struct Row {
  const char* name;
  uint32_t raw;
  uint8_t cls;
  uint8_t reason;     // for INVALID
  uint8_t faultBits;  // for FAULT
  double tc, cj;      // checked when >= -1000 (GOOD frames and decoded fields)
};

const double NA = -9999;

}  // namespace

void testDecode() {
  beginTest("decode: datasheet TC/CJ examples + limits");
  {
    const uint8_t G = EgtFrame::GOOD, I = EgtFrame::INVALID;
    const uint32_t CJ25 = 0x190;  // +25.0000 C (datasheet)
    const Row rows[] = {
        // Datasheet thermocouple examples (14-bit, 0.25 C)
        {"TC +1600.00 (0x1900) over range", mkFields(0x1900, CJ25, 0), I, EgtFrame::R_TC_RANGE, 0, 1600.0, 25.0},
        {"TC +1000.00 (0x0FA0)", mkFields(0x0FA0, CJ25, 0), G, 0, 0, 1000.0, 25.0},
        {"TC +100.75 (0x0193)", mkFields(0x0193, CJ25, 0), G, 0, 0, 100.75, 25.0},
        {"TC +25.00 (0x0064)", mkFields(0x0064, CJ25, 0), G, 0, 0, 25.0, 25.0},
        {"TC 0.00 (CJ 25)", mkFields(0x0000, CJ25, 0), G, 0, 0, 0.0, 25.0},
        {"TC -0.25 (0x3FFF)", mkFields(0x3FFF, CJ25, 0), G, 0, 0, -0.25, 25.0},
        {"TC -1.00 (0x3FFC)", mkFields(0x3FFC, CJ25, 0), G, 0, 0, -1.0, 25.0},
        {"TC -250.00 (0x3C18) below -50", mkFields(0x3C18, CJ25, 0), I, EgtFrame::R_TC_RANGE, 0, -250.0, 25.0},
        // Datasheet cold-junction examples (12-bit, 0.0625 C)
        {"CJ +127.0000 (0x7F0) over 125", mkFields(0x64, 0x7F0, 0), I, EgtFrame::R_CJ_RANGE, 0, 25.0, 127.0},
        {"CJ +100.5625 (0x649)", mkFields(0x64, 0x649, 0), G, 0, 0, 25.0, 100.5625},
        {"CJ 0.0000", mkFields(0x64, 0x000, 0), G, 0, 0, 25.0, 0.0},
        {"CJ -0.0625 (0xFFF)", mkFields(0x64, 0xFFF, 0), G, 0, 0, 25.0, -0.0625},
        {"CJ -1.0000 (0xFF0)", mkFields(0x64, 0xFF0, 0), G, 0, 0, 25.0, -1.0},
        {"CJ -20.0000 (0xEC0)", mkFields(0x64, 0xEC0, 0), G, 0, 0, 25.0, -20.0},
        {"CJ -55.0000 (0xC90) below -40", mkFields(0x64, 0xC90, 0), I, EgtFrame::R_CJ_RANGE, 0, 25.0, -55.0},
        // Range boundaries (inclusive)
        {"TC -50.00 edge", mkFrame(-50.0), G, 0, 0, -50.0, 25.0},
        {"TC -50.25", mkFrame(-50.25), I, EgtFrame::R_TC_RANGE, 0, -50.25, 25.0},
        {"TC 1350.00 edge", mkFrame(1350.0), G, 0, 0, 1350.0, 25.0},
        {"TC 1350.25", mkFrame(1350.25), I, EgtFrame::R_TC_RANGE, 0, 1350.25, 25.0},
        {"CJ -40.0000 edge", mkFrame(500.0, -40.0), G, 0, 0, 500.0, -40.0},
        {"CJ -40.0625", mkFrame(500.0, -40.0625), I, EgtFrame::R_CJ_RANGE, 0, 500.0, -40.0625},
        {"CJ 125.0000 edge", mkFrame(500.0, 125.0), G, 0, 0, 500.0, 125.0},
        {"CJ 125.0625", mkFrame(500.0, 125.0625), I, EgtFrame::R_CJ_RANGE, 0, 500.0, 125.0625},
        {"negative TC and CJ (-12.5 / -10.5)", mkFrame(-12.5, -10.5), G, 0, 0, -12.5, -10.5},
        {"hot 740.25 / 41.5625", mkFrame(740.25, 41.5625), G, 0, 0, 740.25, 41.5625},
    };
    for (const Row& r : rows) {
      EgtFrame f = egtDecodeFrame(r.raw);
      CHECKM(f.raw == r.raw, "%s raw", r.name);
      CHECKM(f.cls == r.cls, "%s: cls %d expected %d", r.name, f.cls, r.cls);
      if (r.cls == EgtFrame::INVALID) CHECKM(f.reason == r.reason, "%s: reason %d expected %d", r.name, f.reason, r.reason);
      if (r.cls == EgtFrame::GOOD) CHECKM(f.reason == EgtFrame::R_NONE && f.faultBits == 0, "%s: clean", r.name);
      if (r.tc > NA) CHECKM(f.tcC == (float)r.tc, "%s: tc %.4f expected %.4f", r.name, f.tcC, r.tc);
      if (r.cj > NA) CHECKM(f.cjC == (float)r.cj, "%s: cj %.4f expected %.4f", r.name, f.cjC, r.cj);
    }
    // Exhaustive sign-extension check of both fields against an independent formula.
    int bad = 0;
    for (uint32_t t = 0; t < 0x4000; t += 7) {
      for (uint32_t j = 0; j < 0x1000; j += 61) {
        EgtFrame f = egtDecodeFrame(mkFields(t, j, 0));
        double et = (t >= 0x2000 ? (double)t - 16384.0 : (double)t) * 0.25;
        double ej = (j >= 0x800 ? (double)j - 4096.0 : (double)j) * 0.0625;
        if (f.tcC != (float)et || f.cjC != (float)ej) bad++;
      }
    }
    CHECKM(bad == 0, "sign extension mismatches: %d", bad);
  }

  beginTest("decode: fault bits, reserved bits, 0x0/0xFFFFFFFF, D16");
  {
    const uint32_t base = mkFrame(45.25, 30.0);
    struct F { const char* name; uint32_t raw; uint8_t cls, reason, bits; const char* text; };
    const F rows[] = {
        {"OC (OPEN)", mkFault(EgtFrame::OPEN), EgtFrame::FAULT, 0, 1, "OPEN"},
        {"SCG (SHORT_GND)", mkFault(EgtFrame::SHORT_GND), EgtFrame::FAULT, 0, 2, "SHORT_GND"},
        {"SCV (SHORT_VCC)", mkFault(EgtFrame::SHORT_VCC), EgtFrame::FAULT, 0, 4, "SHORT_VCC"},
        {"OC+SCG", mkFault(3), EgtFrame::FAULT, 0, 3, "OPEN SHORT_GND"},
        {"OC+SCV", mkFault(5), EgtFrame::FAULT, 0, 5, "OPEN SHORT_VCC"},
        {"SCG+SCV", mkFault(6), EgtFrame::FAULT, 0, 6, "SHORT_GND SHORT_VCC"},
        {"all three", mkFault(7), EgtFrame::FAULT, 0, 7, "OPEN SHORT_GND SHORT_VCC"},
        {"OC with TC field 2047.75 (open TC as read)", mkFields(0x1FFF, 0x1A0, 1), EgtFrame::FAULT, 0, 1, "OPEN"},
        {"OC with CJ out of range still FAULT", mkFields(0x1FFF, 0x7F0, 1), EgtFrame::FAULT, 0, 1, "OPEN"},
        {"0x00000000 (DO stuck low)", 0x00000000u, EgtFrame::INVALID, EgtFrame::R_ALL_ZERO, 0, "SPI/WIRING"},
        {"0xFFFFFFFF (DO open, pull-up)", 0xFFFFFFFFu, EgtFrame::INVALID, EgtFrame::R_ALL_ONES, 7, "SPI/WIRING"},
        {"D17 reserved set", base | (1u << 17), EgtFrame::INVALID, EgtFrame::R_RESERVED, 0, "SPI/WIRING"},
        {"D3 reserved set", base | (1u << 3), EgtFrame::INVALID, EgtFrame::R_RESERVED, 0, "SPI/WIRING"},
        {"D17 set on a fault frame", mkFault(2) | (1u << 17), EgtFrame::INVALID, EgtFrame::R_RESERVED, 2, "SPI/WIRING"},
        {"D16 set, D2..D0 clear", base | (1u << 16), EgtFrame::INVALID, EgtFrame::R_FLAG_MISMATCH, 0, "SPI/WIRING"},
        {"D16 clear, D0 set", base | 1u, EgtFrame::INVALID, EgtFrame::R_FLAG_MISMATCH, 1, "SPI/WIRING"},
        {"D16 clear, D2 set", base | 4u, EgtFrame::INVALID, EgtFrame::R_FLAG_MISMATCH, 4, "SPI/WIRING"},
        {"0x7FFC0000 = 2047.75 C, CJ 0 (ECU222 glitch)", 0x7FFC0000u, EgtFrame::INVALID, EgtFrame::R_TC_RANGE, 0,
         "SPI/WIRING"},
        {"2047.75 C with valid CJ", mkFields(0x1FFF, 0x1C0, 0), EgtFrame::INVALID, EgtFrame::R_TC_RANGE, 0,
         "SPI/WIRING"},
        {"lone D31 (-2048 C)", 0x80000000u, EgtFrame::INVALID, EgtFrame::R_TC_RANGE, 0, "SPI/WIRING"},
        {"0x0000FFF0 (CJ -0.0625, TC 0) not all-zero", 0x0000FFF0u, EgtFrame::GOOD, 0, 0, ""},
    };
    for (const F& r : rows) {
      EgtFrame f = egtDecodeFrame(r.raw);
      CHECKM(f.cls == r.cls, "%s: cls %d expected %d", r.name, f.cls, r.cls);
      if (r.cls == EgtFrame::INVALID) CHECKM(f.reason == r.reason, "%s: reason %d expected %d", r.name, f.reason, r.reason);
      CHECKM(f.faultBits == r.bits, "%s: bits %d expected %d", r.name, f.faultBits, r.bits);
      if (r.cls != EgtFrame::GOOD) {
        // Fault text through the guard (the frame is the last bad frame seen).
        EgtGuard g;
        CHECKM(strcmp(g.faultText(), "SPI/WIRING") == 0, "%s: power-up text", r.name);
        CHECKM(g.update(r.raw, 1000, false, 800, 740) == 0, "%s: not a sample", r.name);
        CHECKM(strcmp(g.faultText(), r.text) == 0, "%s: text '%s' expected '%s'", r.name, g.faultText(), r.text);
        bool isFault = r.cls == EgtFrame::FAULT;
        CHECKM(g.faultFrames() == (isFault ? 1u : 0u) && g.invalidFrames() == (isFault ? 0u : 1u) &&
                   g.goodFrames() == 0u, "%s: counters", r.name);
      }
    }
  }

  beginTest("decode: bit-shifted frames (structurally plausible)");
  {
    // A slipped clock shifts TC and CJ together; the decoder alone cannot see it (the guard's CJ check does).
    const uint32_t base = mkFrame(45.25, 30.0);
    EgtFrame l1 = egtDecodeFrame(base << 1), l2 = egtDecodeFrame(base << 2), r1 = egtDecodeFrame(base >> 1);
    CHECK(l1.cls == EgtFrame::GOOD && l1.tcC == 90.5f && l1.cjC == 60.0f);
    CHECK(l2.cls == EgtFrame::GOOD && l2.tcC == 181.0f && l2.cjC == 120.0f);
    CHECK(r1.tcC == 22.5f && r1.cjC == 15.0f);  // right shift: the low bit lands in D3 or D17 depending on data
    note("<<1: %.2f/%.2f  <<2: %.2f/%.2f  >>1: %.2f/%.2f cls %d", l1.tcC, l1.cjC, l2.tcC, l2.cjC, r1.tcC, r1.cjC, r1.cls);
  }
}
