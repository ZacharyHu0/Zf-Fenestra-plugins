/* Host tests for zf-vr-guide core logic (no SDK/device dependencies). */
#include <stdio.h>
#include <string.h>
#include "vrguide_core.h"
#include "vrguide_sha256.h"

static int fails;
static void check(int cond, const char *what)
{
    if (!cond) { printf("FAIL %s\n", what); fails++; }
    else printf("ok   %s\n", what);
}
static void hex(const uint8_t *p, uint32_t n, char *out)
{
    static const char h[] = "0123456789abcdef";
    uint32_t i;
    for (i = 0; i < n; i++) { out[2*i] = h[p[i] >> 4]; out[2*i+1] = h[p[i] & 15]; }
    out[2*n] = 0;
}
int main(void)
{
    uint8_t d[32]; char h[65];
    static const char *e_empty = "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";
    static const char *e_abc = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    vrg_sha256("", 0, d); hex(d, 32, h); check(strcmp(h, e_empty) == 0, "sha256 empty");
    vrg_sha256("abc", 3, d); hex(d, 32, h); check(strcmp(h, e_abc) == 0, "sha256 abc");

    uint8_t block[VRG_BLOCK];
    memset(block, 0, sizeof block);
    block[0] = 'B'; block[1] = 'V'; block[2] = 'R'; block[3] = '8';
    memcpy(block + VRG_ID_AT, vrg_chip_id, VRG_ID_BYTES);
    vrg_wr16(block + VRG_HOLD_AT + 0, 51);
    vrg_wr16(block + VRG_HOLD_AT + 6, 93);
    vrg_wr16(block + VRG_HOLD_AT + 20, 13);
    vrg_wr16(block + VRG_CENTRE_AT, 0x0100);
    vrg_wr16(block + VRG_DRIFT_AT + 0x00, 1400);
    vrg_wr16(block + VRG_DRIFT_AT + 0x1c, 100);
    vrg_wr16(block + VRG_DRIFT_AT + 0x1e, 100);
    vrg_wr16(block + VRG_DRIFT_AT + 0x20, (uint16_t)(int16_t)-350);
    vrg_wr16(block + VRG_DRIFT_AT + 0x22, 400);
    check(vrg_block_id_ok(block), "chip id ok");
    block[VRG_ID_AT] = 0x21; check(vrg_block_id_ok(block) == 0, "chip id mismatch rejected");
    memcpy(block + VRG_ID_AT, vrg_chip_id, VRG_ID_BYTES);

    {
        int zero = -1;
        const uint8_t *piece = block + VRG_HOLD_AT;
        check(vrg_hold_piece_check(piece, &zero) == 0 && zero == 0, "hold piece original check");
        check(vrg_hold_words_sane(piece), "hold words sane");
        uint8_t ours[VRG_HOLD_BYTES];
        vrg_hold_piece_make_ours(piece, ours);
        check(vrg_rd16(ours) == 0 && vrg_rd16(ours + 6) == 0 && vrg_rd16(ours + 20) == 0, "hold piece zeroed");
        check(vrg_rd16(ours + 2) == vrg_rd16(piece + 2), "non-hold bytes preserved");
        check(vrg_hold_piece_check(ours, &zero) == 0 && zero == 1, "hold ours recognized");
        vrg_wr16(ours + 6, 2000);
        check(vrg_hold_piece_check(ours, &zero) != 0, "hold out-of-range rejected");
    }
    {
        const uint8_t *dp = block + VRG_DRIFT_AT;
        uint8_t ours[VRG_DRIFT_BYTES];
        check(vrg_drift_piece_check(dp) == 0, "drift original check");
        vrg_drift_piece_make(dp, ours, 1);
        check(vrg_rd16(ours + (0x62 - 0x46)) == 60 && vrg_rd16(ours + (0x46 - 0x46)) == 1150 &&
              (int16_t)vrg_rd16(ours + (0x66 - 0x46)) == -345, "drift ours values");
        check(vrg_drift_piece_check(ours) == 0, "drift ours check");
        ours[0x1c] ^= 1; check(vrg_drift_piece_check(ours) != 0, "drift unknown rejected");
    }
    {
        uint8_t w[2]; int ours = -1;
        vrg_wr16(w, 0x0100);
        check(vrg_centre_check(w, &ours) == 0 && ours == 0, "centre own");
        vrg_centre_set(w, 1); check(vrg_centre_check(w, &ours) == 0 && ours == 1, "centre ours");
        vrg_wr16(w, 0x0001); check(vrg_centre_check(w, &ours) != 0, "centre unknown rejected");
    }
    {
        VrgMotion m;
        vrg_motion_reset(&m);
        vrg_motion_add(&m, 100, 0, 100000);
        check(m.have_prev == 1 && m.img_x == 0 && m.dot_x == 0, "first report only seeds prev");
        vrg_motion_add(&m, 100, 0, 112500);
        /* sum_a = 200*112500 = 22,500,000; img_x = -(22.5e6*2876)/225e6 = -287.6 -> -287 */
        check(m.img_x == -287, "img_x accumulation");
        check(m.dot_x == 28, "dot_x from img_x");
        check(m.max_x == 287, "max_x tracked");
        vrg_motion_add(&m, -100, 100, 1000000);
        check(m.dot_x >= -VRG_DOT_MAX && m.dot_x <= VRG_DOT_MAX && m.dot_y >= -VRG_DOT_MAX && m.dot_y <= VRG_DOT_MAX, "dot clamped");
    }
    {
        VrgCmd cmds[VRG_MAX_CMDS];
        uint32_t n = vrg_build_scene(0, 0, 1, cmds, VRG_MAX_CMDS);
        check(n > 10 && n <= VRG_MAX_CMDS, "scene command count");
        check(cmds[0].kind == VRG_CMD_CLEAR && cmds[0].scale == 1, "scene starts with transparent clear");
        check(cmds[1].kind == VRG_CMD_RECT, "scene ring first");
        check(vrg_build_scene(0, 0, 1, cmds, 4) == 0, "small cap rejected");
    }
    {
        VrgBurstSummary s; uint8_t rec[512];
        memset(&s, 0, sizeof s);
        s.shots = 3; s.bursts = 1; s.log_n = 2; s.img_x = -12; s.dot_x = 1;
        s.log[0].t_us = 100; s.log[0].pa = 5; s.log[0].pb = -6; s.log[0].x = 7; s.log[0].y = 8;
        uint32_t total = vrg_record_build(&s, rec, sizeof rec);
        check(total == sizeof(VrgRecordHeader) + 2u * 16u, "record length");
        check(vrg_rd32(rec) == VRG_RECORD_MAGIC, "record magic");
        check(vrg_rd32(rec + 24) == 2u || vrg_rd32(rec + 12) == 3u, "record fields present");
        check(vrg_record_build(&s, rec, 8) == 0, "record small buffer rejected");
    }
    printf(fails ? "FAILED %d\n" : "ALL PASS\n", fails);
    return fails ? 1 : 0;
}
