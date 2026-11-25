#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Exercise the real YMM clear emitters and pending state with a vector model."""
import os
from pathlib import Path
import re
import shlex
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


def function(path, name):
    source = (ROOT / path).read_text()
    match = re.search(r"(?:static )?\w+ " + name + r"\([^)]*\)\s*\{", source)
    if not match:
        raise AssertionError("missing function: " + name)
    depth, end = 1, match.end()
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[match.start():end]


class LsxAutoClearTest(unittest.TestCase):
    def compile_run(self, source, args=()):
        with tempfile.TemporaryDirectory() as work:
            binary = Path(work) / "test"
            cc = shlex.split(os.environ.get("CC", "cc"))
            subprocess.run(cc + ["-std=c99", "-Wall", "-Wextra", "-Werror",
                                 "-x", "c", "-", "-o", str(binary)],
                           input=source, text=True, check=True)
            return subprocess.run([str(binary), *args], capture_output=True)

    def test_xmm_copy_width(self):
        # Compile the real translator: XMM writes directly through LSX after
        # the upstream copy removal. YMM arithmetic stays wide.
        source = r"""
#include <assert.h>
#include <stdbool.h>
typedef int IR2_OPND;
typedef struct { int bits, reg; } IR1_OPND;
typedef struct { IR1_OPND opnd[3]; } IR1_INST;
static int option_enable_lasx = 1;
static int option_lsx_auto_clear;
static int narrow, wide, zero_requests, zero_cancels;
#define lsassert assert
static void prepare_sse_rounding_mode(void) {}
static IR1_OPND *ir1_get_opnd(IR1_INST *i, int n) { return &i->opnd[n]; }
static int ir1_opnd_is_xmm(IR1_OPND *o) { return o->bits == 128; }
static int ir1_opnd_is_ymm(IR1_OPND *o) { return o->bits == 256; }
static int ir1_opnd_base_reg_num(IR1_OPND *o) { return o->reg; }
static IR2_OPND ra_alloc_xmm(int n) { return n; }
static void ra_free_temp_auto(IR2_OPND r) { (void)r; }
static IR2_OPND load_freg128_from_ir1(IR1_OPND *o) { return o->reg; }
static IR2_OPND load_freg256_from_ir1(IR1_OPND *o) { return o->reg; }
static bool translate_vaddpd_lsx(IR1_INST *i) { (void)i; return false; }
static void la_vfadd_d(int d, int a, int b) {
    (void)d; (void)a; (void)b; ++narrow;
}
static void la_xvfadd_d(int d, int a, int b) {
    (void)d; (void)a; (void)b; ++wide;
}
void la_vori_b(int d, int s, int imm) {
    assert(d != 31 && s == 31 && imm == 0); ++narrow;
}
void la_xvori_b(int d, int s, int imm) {
    assert(d != 31 && s == 31 && imm == 0); ++wide;
}
static void set_high128_xreg_to_zero(int d) { (void)d; ++zero_requests; }
static void cancel_pending_ymmh_zero(int d) { (void)d; ++zero_cancels; }
""" + function(
                   "target/i386/latx/translator/tr-avx.c", "translate_vaddpd") + r"""
int main(void) {
    for (int enabled = 0; enabled <= 1; ++enabled) {
        option_lsx_auto_clear = enabled;
        for (int dest = 0; dest < 3; ++dest) {
            IR1_INST inst = { .opnd = {{128, dest}, {128, 1}, {128, 2}} };
            narrow = wide = zero_requests = zero_cancels = 0;
            if (!translate_vaddpd(&inst)) return 1;
            if (narrow != 1 || wide || zero_requests != !enabled ||
                zero_cancels != enabled) return 2;
            for (int i = 0; i < 3; ++i) inst.opnd[i].bits = 256;
            narrow = wide = zero_requests = zero_cancels = 0;
            if (!translate_vaddpd(&inst)) return 3;
            if (narrow || wide != 1 || zero_requests || zero_cancels) return 4;
        }
    }
    return 0;
}
"""
        result = self.compile_run(source)
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_option(self):
        source = """
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int option_lsx_auto_clear;
""" + function("linux-user/main.c", "handle_arg_latx_lsx_auto_clear") + """
int main(int argc, char **argv) {
    if (argc != 2) return 2;
    handle_arg_latx_lsx_auto_clear(argv[1]);
    return option_lsx_auto_clear != (argv[1][0] == '1');
}
"""
        for value in ("0", "1"):
            result = self.compile_run(source, (value,))
            self.assertEqual(result.returncode, 0, result.stderr)
        for value in ("", "2", "-1", "0x1", "1junk"):
            result = self.compile_run(source, (value,))
            self.assertNotEqual(result.returncode, 0)
            self.assertIn(b"must be 0 or 1", result.stderr)

    def test_vpaes_round_write(self):
        source = r"""
#include <assert.h>
#include <stdbool.h>
typedef struct { int _reg_num; } IR2_OPND;
typedef struct { int bits, reg; } IR1_OPND;
typedef struct { IR1_OPND opnd[3]; } IR1_INST;
static int option_lsx_auto_clear;
static int step, narrow, wide, requests, cancels;
static IR1_OPND *ir1_get_opnd(IR1_INST *i, int n) { return &i->opnd[n]; }
static int ir1_opnd_is_ymm(IR1_OPND *o) { return o->bits == 256; }
static int ir1_opnd_is_mem(IR1_OPND *o) { (void)o; return 0; }
static int ir1_opnd_base_reg_num(IR1_OPND *o) { return o->reg; }
static IR2_OPND ra_alloc_xmm(int reg) { return (IR2_OPND){reg}; }
static IR2_OPND load_round_key(IR1_OPND *o, int alias, int ymm) {
    (void)alias; (void)ymm; return ra_alloc_xmm(o->reg);
}
static void la_xvor_v(IR2_OPND d, IR2_OPND a, IR2_OPND b) {
    assert(d._reg_num == 0 && a._reg_num == 1 && b._reg_num == 1);
}
static void la_vor_v(IR2_OPND d, IR2_OPND a, IR2_OPND b) { la_xvor_v(d, a, b); }
static void vpaes_spill_low_fprs(void) { assert(step++ == 0); }
static void emit_aes_round_lsx(IR2_OPND d, IR2_OPND k, int enc, int last) {
    assert(step++ == 1 && d._reg_num == 0 && k._reg_num == 2 && enc && !last);
    ++narrow;
}
static void emit_aes_round_lasx(IR2_OPND d, IR2_OPND k, int enc, int last) {
    assert(step++ == 1 && d._reg_num == 0 && k._reg_num == 2 && enc && !last);
    ++wide;
}
static void vpaes_restore_low_fprs(void) { assert(step++ == 2); }
static void set_high128_xreg_to_zero(IR2_OPND d) {
    assert(step == 3 && d._reg_num == 0); ++requests;
}
void cancel_pending_ymmh_zero(IR2_OPND d) {
    assert(step == 3 && d._reg_num == 0); ++cancels;
}
""" + function(
                   "target/i386/latx/translator/tr-vpaes.c", "translate_vaes_round") + r"""
int main(void) {
    for (int bits = 128; bits <= 256; bits *= 2) {
        IR1_INST inst = { .opnd = {{bits, 0}, {bits, 1}, {bits, 2}} };
        for (int enabled = 0; enabled <= 1; ++enabled) {
            option_lsx_auto_clear = enabled;
            step = narrow = wide = requests = cancels = 0;
            if (!translate_vaes_round(&inst, 1, 0) || step != 3) return 1;
            if (narrow != (bits == 128) || wide != (bits == 256)) return 2;
            if (requests != (bits == 128 && !enabled) ||
                cancels != (bits == 128 && enabled)) return 3;
        }
    }
    return 0;
}
"""
        result = self.compile_run(source)
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_blend_write_or_alias(self):
        source = r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
typedef uint8_t uint8;
typedef int IR2_OPND;
typedef struct { int bits, value; } IR1_OPND;
typedef struct { IR1_OPND opnd[4]; } IR1_INST;
static const int option_enable_lasx = 1;
static int option_lsx_auto_clear;
static int writes, requests, cancels;
#define lsassert assert
#define VEXTRINS_IMM_4_0(d,s) (((d) << 4) | (s))
static IR1_OPND *ir1_get_opnd(IR1_INST *i, int n) { return &i->opnd[n]; }
static int ir1_opnd_num(IR1_INST *i) { (void)i; return 4; }
static int ir1_opnd_is_xmm(IR1_OPND *o) { return o->bits == 128; }
static int ir1_opnd_is_ymm(IR1_OPND *o) { return o->bits == 256; }
static int ir1_opnd_is_same_reg(IR1_OPND *a, IR1_OPND *b) { return a->value == b->value; }
static int ir1_opnd_uimm(IR1_OPND *o) { return o->value; }
static IR2_OPND load_freg256_from_ir1(IR1_OPND *o) { return o->value; }
static bool translate_vpblendd_lsx(IR1_INST *i) { (void)i; return false; }
static void la_vori_b(int d, int s, int imm) { assert(d != s && imm == 0); ++writes; }
static void la_vextrins_w(int d, int s, int imm) { (void)d; (void)s; (void)imm; ++writes; }
static void la_xvori_b(int d, int s, int imm) { (void)d; (void)s; (void)imm; }
static int ra_alloc_ftemp(void) { return 31; }
static int ra_alloc_itemp(void) { return 8; }
static void li_d(int r, uint64_t v) { (void)r; (void)v; }
static void la_movgr2fr_d(int d, int s) { (void)d; (void)s; }
static void la_vext2xv_w_b(int d, int s) { (void)d; (void)s; }
static void la_xvbitsel_v(int d, int a, int b, int m) { (void)d; (void)a; (void)b; (void)m; }
static void set_high128_xreg_to_zero(int d) { (void)d; ++requests; }
void cancel_pending_ymmh_zero(int d) { (void)d; ++cancels; }
""" + function(
                   "target/i386/latx/translator/tr-avx.c", "translate_vpblendd") + r"""
int main(void) {
    const int masks[] = {0, 5, 15};
    for (int enabled = 0; enabled <= 1; ++enabled) {
        option_lsx_auto_clear = enabled;
        for (int dest = 0; dest < 3; ++dest) {
            for (int m = 0; m < 3; ++m) {
                int mask = masks[m];
                int written = !(mask == 0 && dest == 1) && !(mask == 15 && dest == 2);
                IR1_INST inst = {.opnd = {{128, dest}, {128, 1}, {128, 2}, {8, mask}}};
                writes = requests = cancels = 0;
                if (!translate_vpblendd(&inst) || (!!writes != written)) return 1;
                if (cancels != (enabled && written) || requests != !cancels) return 2;
            }
        }
    }
    return 0;
}
"""
        result = self.compile_run(source)
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_clear_emitters(self):
        source = r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
enum { IR2_OPND_FPR };
typedef struct { int _type, _reg_num; } IR2_OPND;
typedef struct { uint16_t ymmh_zero_pending; } Data;
static Data tr_data;
static struct { Data *tr_data; } env = { &tr_data }, *lsenv = &env;
static int option_enable_lasx = 1;
static int option_lsx_auto_clear;
static const int reg_xmm_map[16] = {8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23};
static uint64_t regs[32][4];
static int clears, allocations, lsx_clears, zero_vectors;
#define XMM0_MAPS 8
#define XMM15_MAPS 23
#define CPU_NB_REGS 16
#define lsassert assert
#define XVPERMI_Q_4_0(n,m) (((n) << 4) | (m))
static IR2_OPND reg(int n) { return (IR2_OPND){IR2_OPND_FPR, n}; }
static IR2_OPND ir2_opnd_new_none(void) { return (IR2_OPND){-1, -1}; }
static int ir2_opnd_base_reg_num(const IR2_OPND *r) { return r->_reg_num; }
static int ir2_opnd_is_freg(const IR2_OPND *r) { return r->_type == IR2_OPND_FPR; }
static void ir2_opnd_build(IR2_OPND *r, int type, int n) { *r = (IR2_OPND){type, n}; }
static IR2_OPND ra_alloc_ftemp(void) { ++allocations; return reg(31); }
static void ra_free_temp(IR2_OPND r) { (void)r; --allocations; }
static void la_vxor_v(IR2_OPND d, IR2_OPND a, IR2_OPND b) {
    /* LSX need not clear the temporary's upper lanes. */
    assert(a._reg_num == b._reg_num);
    regs[d._reg_num][0] = regs[d._reg_num][1] = 0;
    ++zero_vectors;
}
static void la_vori_b(IR2_OPND d, IR2_OPND s, int imm) {
    assert(option_lsx_auto_clear && imm == 0 && d._reg_num == s._reg_num);
    regs[d._reg_num][2] = regs[d._reg_num][3] = 0;
    ++lsx_clears;
    ++clears;
}
static void la_xvpermi_q(IR2_OPND d, IR2_OPND s, int imm) {
    assert(imm == 2);
    regs[d._reg_num][2] = regs[s._reg_num][0];
    regs[d._reg_num][3] = regs[s._reg_num][1];
    ++clears;
}
"""
        names = ("mapped_ymm_index", "emit_high128_clear",
                 "cancel_pending_ymmh_zero", "flush_pending_ymmh_zero",
                 "emit_ymmh_zeros", "set_high128_xreg_to_zero")
        for name in names:
            source += function("target/i386/latx/translator/tr-opnd-process.c", name) + "\n"
        source += r"""
static void reset(void) {
    memset(&tr_data, 0, sizeof(tr_data));
    memset(regs, 0, sizeof(regs));
    option_enable_lasx = 1;
    clears = allocations = lsx_clears = zero_vectors = 0;
    regs[8][0] = 11; regs[8][1] = 22;
    regs[8][2] = 33; regs[8][3] = 44;
}
static int check_clears(void) {
    reset(); /* The translator observed a write that already zeroed the top. */
    set_high128_xreg_to_zero(reg(8));
    set_high128_xreg_to_zero(reg(9));
    regs[8][2] = regs[8][3] = 0;
    cancel_pending_ymmh_zero(reg(8));
    if (tr_data.ymmh_zero_pending != 2 || clears || allocations) return 1;
    flush_pending_ymmh_zero(reg(8));
    if (clears) return 2;

    reset(); /* The destination write cannot be relied on to clear the top. */
    set_high128_xreg_to_zero(reg(8));
    if (tr_data.ymmh_zero_pending != 1 || clears) return 3;
    flush_pending_ymmh_zero(reg(8));
    if (tr_data.ymmh_zero_pending || clears != 1 || allocations) return 4;
    if (lsx_clears != option_lsx_auto_clear ||
        zero_vectors != !option_lsx_auto_clear) return 10;
    if (regs[8][0] != 11 || regs[8][1] != 22 || regs[8][2] || regs[8][3]) return 5;

    reset(); /* VZEROUPPER has no preceding register write. */
    regs[9][2] = 55;
    set_high128_xreg_to_zero(reg(8));
    set_high128_xreg_to_zero(reg(9));
    emit_ymmh_zeros();
    if (tr_data.ymmh_zero_pending != 3 || clears != 2 || allocations) return 6;
    if (lsx_clears != 2 * option_lsx_auto_clear ||
        zero_vectors != !option_lsx_auto_clear) return 11;
    if (regs[8][0] != 11 || regs[8][1] != 22 || regs[8][2] || regs[8][3] ||
        regs[9][2]) return 7;

    reset();
    option_enable_lasx = 0;
    set_high128_xreg_to_zero(reg(8));
    if (clears || tr_data.ymmh_zero_pending) return 8;
    reset();
    regs[30][2] = 66;
    set_high128_xreg_to_zero(reg(30));
    if (regs[30][2] || clears != 1 || allocations || tr_data.ymmh_zero_pending) return 9;
    if (lsx_clears != option_lsx_auto_clear ||
        zero_vectors != !option_lsx_auto_clear) return 12;
    return 0;
}
int main(void) {
    for (option_lsx_auto_clear = 0; option_lsx_auto_clear <= 1;
         ++option_lsx_auto_clear) {
        int result = check_clears();
        if (result) return result;
    }
    return 0;
}
"""
        result = self.compile_run(source)
        self.assertEqual(result.returncode, 0, result.stderr)


if __name__ == "__main__":
    unittest.main()
