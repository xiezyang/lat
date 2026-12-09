/*
 * SPDX-FileCopyrightText: 2021-2026 LAT Project Authors
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

/**
 * @file tr-softfpu.c
 * @author Hanlu Li <heuleehanlu@gmail.com>
 *         yuerengan <y347812075@163.com>
 * @brief softfpu translation functions
 */
#include <math.h>
#include "common.h"
#include "imm-cache.h"
#include "la-append.h"
#include "la-ir2.h"
#include "reg-alloc.h"
#include "lsenv.h"
#include "latx-options.h"
#include "reg-map.h"
#include "translate.h"

/**
* @brief - Compatible with different disassemblers
*
* @param pir1
*
* @return - src opnd index
*/
static int get_src_index(IR1_INST *pir1)
{
    switch (ir1_get_opnd_num(pir1)) {
    case 1:
        return 0;
    case 2:
        return 1;
    default:
        lsassert(0);
        return -1;
    }
}

static int is_data32(IR1_INST *pir1)
{
    int dflag = 32;
#ifdef TARGET_X86_64
    if (CODEIS64) {
        if (ir1_rex(pir1) & 0x8) {
            dflag = 64;
        } else if (ir1_prefix_opnd_size(pir1)) {
            dflag = 16;
        }
    } else {
        if (ir1_prefix_opnd_size(pir1)) {
            dflag = 16;
        }
    }
#else
    if (ir1_prefix_opnd_size(pir1)) {
        dflag = 16;
    }
#endif
    return dflag == 32 ? 1 : 0;
}

static void save_eflags(IR1_INST *pir1)
{
    IR2_OPND eflags_opnd = ra_alloc_eflags();
    IR2_OPND eflags_temp;

    switch (ir1_opcode(pir1)) {
    case dt_X86_INS_FCMOVNB:
    case dt_X86_INS_FCMOVB:
    case dt_X86_INS_FCMOVNU:
    case dt_X86_INS_FCMOVU:
    case dt_X86_INS_FCMOVE:
    case dt_X86_INS_FCMOVNE:
    case dt_X86_INS_FCMOVBE:
    case dt_X86_INS_FCMOVNBE:
    case dt_X86_INS_FCOMI:
    case dt_X86_INS_FCOMIP:
    case dt_X86_INS_FUCOMI:
    case dt_X86_INS_FUCOMIP:
        eflags_temp = ra_alloc_itemp();
        la_x86mfflag(eflags_temp, 0x3f);
        la_or(eflags_opnd, eflags_opnd, eflags_temp);
        ra_free_temp(eflags_temp);
        break;
    default:
        break;
    }
    la_st_w(eflags_opnd, env_ir2_opnd,
                          lsenv_offset_of_eflags(lsenv));
}

static void restore_eflags(IR1_INST *pir1)
{
    IR2_OPND eflags_opnd = ra_alloc_eflags();
    la_ld_w(eflags_opnd, env_ir2_opnd,
                        lsenv_offset_of_eflags(lsenv));

    switch (ir1_opcode(pir1)) {
    case dt_X86_INS_FCMOVNB:
    case dt_X86_INS_FCMOVB:
    case dt_X86_INS_FCMOVNU:
    case dt_X86_INS_FCMOVU:
    case dt_X86_INS_FCMOVE:
    case dt_X86_INS_FCMOVNE:
    case dt_X86_INS_FCMOVBE:
    case dt_X86_INS_FCMOVNBE:
    case dt_X86_INS_FCOMI:
    case dt_X86_INS_FCOMIP:
    case dt_X86_INS_FUCOMI:
    case dt_X86_INS_FUCOMIP:
        la_x86mtflag(eflags_opnd, 0x3f);
        la_andi(eflags_opnd, eflags_opnd, 0x702);
        break;
    default:
        break;
    }
}

static void save_fpr(void)
{
    /* save fpr */
    for (int i = 0; i < 8; i++) {
            IR2_OPND mmx_opnd = ra_alloc_mmx(i);
            if (option_stack) {
                la_vst(mmx_opnd, env_ir2_opnd,
                         lsenv_offset_of_mmx(lsenv, i));
            } else {
                la_fst_d(mmx_opnd, env_ir2_opnd,
                         lsenv_offset_of_mmx(lsenv, i));
            }
    }
}

static void restore_fpr(void)
{
    /* restore fpr */
    for (int i = 0; i < 8; i++) {
            IR2_OPND mmx_opnd = ra_alloc_mmx(i);
            if (option_stack) {
                la_vld(mmx_opnd, env_ir2_opnd,
                         lsenv_offset_of_mmx(lsenv, i));
            } else {
                la_fld_d(mmx_opnd, env_ir2_opnd,
                         lsenv_offset_of_mmx(lsenv, i));
            }
    }
}

static void save_gpr(void)
{
#ifdef TARGET_X86_64
    for (int i = 8; i < 16; i++) {
        IR2_OPND gpr_opnd = ra_alloc_gpr(i);
        la_st_d(gpr_opnd, env_ir2_opnd,
                lsenv_offset_of_gpr(lsenv, i));
    }
#endif
}

static void restore_gpr(void)
{
#ifdef TARGET_X86_64
    for (int i = 8; i < 16; i++) {
        IR2_OPND gpr_opnd = ra_alloc_gpr(i);
        la_ld_d(gpr_opnd, env_ir2_opnd,
                lsenv_offset_of_gpr(lsenv, i));
    }
#endif
}

static void save_xmm(void)
{
    IR2_OPND tmp_env = ra_alloc_itemp();
    la_addi_d(tmp_env, env_ir2_opnd, 0x7f0);
#ifdef TARGET_X86_64
    int save_no = 16;
#else
    int save_no = 8;
#endif
    for (int i = 0; i < save_no; i++) {
        la_vst(ra_alloc_xmm(i), tmp_env,
                lsenv_offset_of_xmm(lsenv, i) - 0x7f0);
    }
    ra_free_temp(tmp_env);
}

static void restore_xmm(void)
{
    IR2_OPND tmp_env = ra_alloc_itemp();
    la_addi_d(tmp_env, env_ir2_opnd, 0x7f0);
#ifdef TARGET_X86_64
    int save_no = 16;
#else
    int save_no = 8;
#endif
    for (int i = 0; i < save_no; i++) {
        la_vld(ra_alloc_xmm(i), tmp_env,
                lsenv_offset_of_xmm(lsenv, i) - 0x7f0);
    }
    ra_free_temp(tmp_env);
}

#ifdef CONFIG_LATX_IMM_REG
void save_imm_cache(void)
{
    for (int i = 0; i < 4; i++) {
        if (imm_cache_is_cached_at(lsenv->tr_data->imm_cache, i)) {
            int reg_num = imm_cache_la_reg_num_at(lsenv->tr_data->imm_cache, i);
            IR2_OPND target_opnd = get_la_ir2_opnd(reg_num);
            la_st_d(target_opnd, env_ir2_opnd,
                    lsenv_offset_of_imm_value(lsenv, i));
        }
    }
}

void restore_imm_cache(void)
{
    for (int i = 0; i < 4; i++) {
        if (imm_cache_is_cached_at(lsenv->tr_data->imm_cache, i)) {
            int reg_num = imm_cache_la_reg_num_at(lsenv->tr_data->imm_cache, i);
            IR2_OPND target_opnd = get_la_ir2_opnd(reg_num);
            la_ld_d(target_opnd, env_ir2_opnd,
                    lsenv_offset_of_imm_value(lsenv, i));
        }
    }
}
#endif

/*
 * Keep env authoritative at every guest instruction boundary, including faults
 * and asynchronous signals.  SCR2/SCR3 cache SW/CW only; a changed SW is written
 * through immediately.  Helpers can change either word or scratch register, so
 * their epilogue reloads both.  No signal-recovery metadata is needed.
 */
void gen_softfpu_stack_state_cache_enter(void)
{
    IR2_OPND state = ra_alloc_itemp();
    IR2_OPND control = ra_alloc_itemp();
    int sw_offset = lsenv_offset_of_status_word(lsenv);

    lsassert(lsenv_offset_of_control_word(lsenv) == sw_offset + 2);
    la_ld_wu(state, env_ir2_opnd, sw_offset);
    la_bstrpick_d(control, state, 31, 16);
    la_gr2scr(scr3_ir2_opnd, control);
    la_bstrpick_d(state, state, 15, 0);
    la_gr2scr(scr2_ir2_opnd, state);
    ra_free_temp(control);
    ra_free_temp(state);
}

static void load_x87_control(IR2_OPND dest)
{
    if (lsenv->tr_data->softfpu_stack_state_cached) {
        la_scr2gr(dest, scr3_ir2_opnd);
    } else {
        la_ld_hu(dest, env_ir2_opnd, lsenv_offset_of_control_word(lsenv));
    }
}

static void load_x87_status(IR2_OPND dest)
{
    if (lsenv->tr_data->softfpu_stack_state_cached) {
        la_scr2gr(dest, scr2_ir2_opnd);
    } else {
        la_ld_hu(dest, env_ir2_opnd, lsenv_offset_of_status_word(lsenv));
    }
}

static void store_x87_status(IR2_OPND value)
{
    if (lsenv->tr_data->softfpu_stack_state_cached) {
        IR2_OPND previous = ra_alloc_itemp();
        IR2_OPND unchanged = ra_alloc_label();
        la_scr2gr(previous, scr2_ir2_opnd);
        la_beq(value, previous, unchanged);
        la_st_h(value, env_ir2_opnd, lsenv_offset_of_status_word(lsenv));
        la_gr2scr(scr2_ir2_opnd, value);
        la_label(unchanged);
        ra_free_temp(previous);
    } else {
        la_st_h(value, env_ir2_opnd, lsenv_offset_of_status_word(lsenv));
    }
}

static void la_fpu_push(void)
{
    if (option_hard_float80) {
        tr_fpu_push();
        return;
    }

    IR2_OPND top_opnd = ra_alloc_itemp();

    if (option_stack) {
        la_x86dectop();
        la_x86mftop(top_opnd);
    } else {
        la_ld_w(top_opnd, env_ir2_opnd, lsenv_offset_of_top(lsenv));
        la_addi_d(top_opnd, top_opnd, -1);
        la_bstrpick_d(top_opnd, top_opnd, 2, 0);
        la_st_w(top_opnd, env_ir2_opnd, lsenv_offset_of_top(lsenv));
    }


    /* 2. mark st(0) as valid */
    la_add_d(top_opnd, env_ir2_opnd, top_opnd);
    la_st_b(zero_ir2_opnd, top_opnd, lsenv_offset_of_tag_word(lsenv));
    ra_free_temp(top_opnd);
}

static void la_fpu_pop(void)
{
    if (option_hard_float80) {
        tr_fpu_pop();
        return;
    }

    IR2_OPND top_opnd = ra_alloc_itemp();
    IR2_OPND temp = ra_alloc_itemp();

    if (option_stack) {
        la_x86mftop(top_opnd);
        la_x86inctop();
    } else {
        la_ld_w(top_opnd, env_ir2_opnd, lsenv_offset_of_top(lsenv));
        la_addi_d(temp, top_opnd, 1);
        la_bstrpick_d(temp, temp, 2, 0);
        la_st_w(temp, env_ir2_opnd, lsenv_offset_of_top(lsenv));
    }

    /* 1. mark st(0) as empty */
    la_add_d(top_opnd, env_ir2_opnd, top_opnd);
    li_d(temp, 1);
    la_st_b(temp, top_opnd, lsenv_offset_of_tag_word(lsenv));

    ra_free_temp(temp);
    ra_free_temp(top_opnd);
}

static IR2_OPND get_stn_opnd_addr(int stn)
{
    IR2_OPND stn_opnd_addr = ra_alloc_itemp();

    la_ld_wu(stn_opnd_addr, env_ir2_opnd, lsenv_offset_of_top(lsenv));
    if (0 != stn) {
        la_addi_d(stn_opnd_addr, stn_opnd_addr, stn);
        la_bstrpick_d(stn_opnd_addr, stn_opnd_addr, 2, 0);
    }

    la_slli_d(stn_opnd_addr, stn_opnd_addr, 4);
    la_add_d(stn_opnd_addr, stn_opnd_addr, env_ir2_opnd);
    la_addi_d(stn_opnd_addr, stn_opnd_addr, lsenv_offset_of_fpr(lsenv, 0));

    return stn_opnd_addr;
}

static void save_float80_to_stn(IR2_OPND stm_opnd, int stn)
{
    if (option_stack) {
        la_x86fmov_ld(ra_alloc_st(stn), stm_opnd);
        return;
    }
    IR2_OPND stn_opnd_addr = get_stn_opnd_addr(stn);

    la_vst(stm_opnd, stn_opnd_addr, 0);

    ra_free_temp(stn_opnd_addr);
}

static void get_float80_from_stn(IR2_OPND stm_opnd, int stn)
{
    if (option_stack) {
        la_x86fmov_ld(stm_opnd, ra_alloc_st(stn));
        return;
    }
    IR2_OPND stn_opnd_addr = get_stn_opnd_addr(stn);

    la_vld(stm_opnd, stn_opnd_addr, 0);

    ra_free_temp(stn_opnd_addr);
}

static void fmov_STN_STM(int stn, int stm)
{
    if (stn == stm) {
        return;
    }

    if (option_stack) {
        IR2_OPND stn_opnd = ra_alloc_st(stn);
        IR2_OPND stm_opnd = ra_alloc_st(stm);
		la_x86fmov_ld(stn_opnd, stm_opnd);

    } else {
        IR2_OPND stm_opnd = ra_alloc_ftemp();

        get_float80_from_stn(stm_opnd, stm);
        save_float80_to_stn(stm_opnd, stn);

        ra_free_temp(stm_opnd);
    }
}

static void update_fcsr_pm(IR2_OPND pc_field)
{
    IR2_OPND fcsr = ra_alloc_itemp();

    la_movfcsr2gr(fcsr, fcsr_ir2_opnd);
    la_bstrins_w(fcsr, pc_field, 14, 13);
    la_movgr2fcsr(fcsr_ir2_opnd, fcsr);
    ra_free_temp(fcsr);
}

static void la_update_fp_status(IR2_OPND cw_opnd)
{
    IR2_OPND itemp = ra_alloc_itemp();
    IR2_OPND tmp_fcsr = ra_alloc_itemp();

    IR2_OPND label_float32 = ra_alloc_label();
    IR2_OPND label_float64 = ra_alloc_label();
    IR2_OPND label_precision_done = ra_alloc_label();

    int fp_status_offset = lsenv_offset_of_fp_status(lsenv);
    int round_mode_offset = fp_status_offset +
                            offsetof(float_status, float_rounding_mode);
    int round_precision_offset = fp_status_offset +
                            offsetof(float_status, floatx80_rounding_precision);

    la_movfcsr2gr(tmp_fcsr, fcsr_ir2_opnd);
    la_ori(itemp, cw_opnd, 0);
    update_fcsr_rm(itemp, tmp_fcsr);
    la_movgr2fcsr(fcsr_ir2_opnd, tmp_fcsr);
    la_bstrpick_d(itemp, cw_opnd, 11, 10);
    la_st_b(itemp, env_ir2_opnd, round_mode_offset);

    /*
     *turn x86 pc to env pc
     *          x86      env
     *
     * 32       00       10
     * reserved 01       00
     * 64       10       01
     * 80       11       00
     *
     */

    /* Precision Control (9, 8)*/
    la_bstrpick_d(itemp, cw_opnd, 9, 8);
    if (latx_x87_float80_mask()) {
        update_fcsr_pm(itemp);
    }
    la_beq(itemp, zero_ir2_opnd, label_float32);
    li_wu(tmp_fcsr, 2);
    la_beq(itemp, tmp_fcsr, label_float64);
    li_wu(itemp, floatx80_precision_x);
    la_b(label_precision_done);

    la_label(label_float32);
    li_wu(itemp, floatx80_precision_s);
    la_b(label_precision_done);

    la_label(label_float64);
    li_wu(itemp, floatx80_precision_d);

    la_label(label_precision_done);
    la_st_b(itemp, env_ir2_opnd, round_precision_offset);

    ra_free_temp(tmp_fcsr);
    ra_free_temp(itemp);
}

static void la_update_sw_by_fcsr(IR2_OPND sw_opnd)
{
    lsassert(lsenv_offset_of_status_word(lsenv) <= 0x7ff);
    load_x87_status(sw_opnd);

    IR2_OPND fcsr = ra_alloc_itemp();
    IR2_OPND temp1 = ra_alloc_itemp();
    la_movfcsr2gr(fcsr, fcsr_ir2_opnd);

    IR2_OPND done = ra_alloc_label();
    if (lsenv->tr_data->softfpu_stack_state_cached) {
        IR2_OPND update = ra_alloc_label();
        /* Exact arithmetic with no pending D cannot change SW.  Keep the
         * old-D case: it may still need ES/B even with no new FCSR flags. */
        la_bstrpick_w(temp1, fcsr, FCSR_OFF_FLAGS_D, FCSR_OFF_FLAGS_I);
        la_bne(temp1, zero_ir2_opnd, update);
        la_andi(temp1, sw_opnd, 1 << X87_SR_OFF_DE);
        la_beq(temp1, zero_ir2_opnd, done);
        la_label(update);
    }

    /* Reversed FCSR[19:16] maps Z/O/U/I to x87 bits 2..5. */
    la_bitrev_w(temp1, fcsr);
    la_bstrpick_d(temp1, temp1, 15, 12);
    la_slli_d(temp1, temp1, X87_SR_OFF_ZE);
    la_or(sw_opnd, sw_opnd, temp1);
    la_bstrpick_d(temp1, fcsr, FCSR_OFF_FLAGS_V, FCSR_OFF_FLAGS_V);
    la_or(sw_opnd, sw_opnd, temp1);
    la_bstrpick_d(temp1, fcsr, FCSR_OFF_FLAGS_D, FCSR_OFF_FLAGS_D);
    la_slli_d(temp1, temp1, X87_SR_OFF_DE);
    la_or(sw_opnd, sw_opnd, temp1);

    /* An unmasked D is pending until a waiting x87 instruction reports it. */
    IR2_OPND masked_d = ra_alloc_label();
    la_andi(temp1, sw_opnd, 1 << X87_SR_OFF_DE);
    la_beq(temp1, zero_ir2_opnd, masked_d);
    load_x87_control(temp1);
    la_andi(temp1, temp1, 1 << X87_SR_OFF_DE);
    la_bne(temp1, zero_ir2_opnd, masked_d);
    li_d(temp1, (1 << 7) | (1 << 15));
    la_or(sw_opnd, sw_opnd, temp1);
    la_label(masked_d);

    store_x87_status(sw_opnd);
    la_label(done);
    ra_free_temp(fcsr);
    ra_free_temp(temp1);
}

static void la_update_fp_status_from_env(void)
{
    IR2_OPND cw_opnd = ra_alloc_itemp();

    load_x87_control(cw_opnd);
    la_update_fp_status(cw_opnd);
    ra_free_temp(cw_opnd);
}

/* Extended arithmetic still explicitly restores its x87 control state. */
void gen_softfpu_x87_fcsr_enter(void)
{
    IR2_OPND cw_opnd = ra_alloc_itemp();
    IR2_OPND fcsr_opnd = ra_alloc_itemp();

    load_x87_control(cw_opnd);
    la_movfcsr2gr(fcsr_opnd, fcsr_ir2_opnd);
    update_fcsr_rm(cw_opnd, fcsr_opnd);
    la_movgr2fcsr(fcsr_ir2_opnd, fcsr_opnd);
    if (latx_x87_float80_mask()) {
        load_x87_control(cw_opnd);
        la_bstrpick_w(cw_opnd, cw_opnd, 9, 8);
        update_fcsr_pm(cw_opnd);
    }

    ra_free_temp(cw_opnd);
    ra_free_temp(fcsr_opnd);
}

__attribute__((unused))
void gen_softfpu_helper_prologue(IR1_INST *pir1)
{
    save_eflags(pir1);
    save_gpr();

    if (option_stack) {
        IR2_OPND top_opnd = ra_alloc_itemp();
        la_x86mftop(top_opnd);
        la_st_w(top_opnd, env_ir2_opnd,
                              lsenv_offset_of_top(lsenv));
        tr_fpu_disable_top_mode();
        ra_free_temp(top_opnd);

        save_fpr();
    }
    if (option_softfpu == 1) {
        save_fpr();
    }
    save_xmm();
#ifdef LATX_DEBUG_SOFTFPU
    IR2_OPND func_addr_opnd = ra_alloc_dbt_arg2();
    li_d(func_addr_opnd, (ADDR)convert_fpregs_64_to_x80);
    la_jirl(ra_ir2_opnd, func_addr_opnd, 0);
#endif
}

__attribute__((unused))
void gen_softfpu_helper_epilogue(IR1_INST *pir1)
{
#ifdef LATX_DEBUG_SOFTFPU
    IR2_OPND func_addr_opnd = ra_alloc_dbt_arg2();
    li_d(func_addr_opnd, (ADDR)convert_fpregs_x80_to_64);
    la_jirl(ra_ir2_opnd, func_addr_opnd, 0);
#endif
    restore_xmm();
    if (option_softfpu == 1) {
        restore_fpr();
    }
    if (option_stack) {
        restore_fpr();
        tr_fpu_enable_top_mode();
        tr_load_top_from_env();
    }
    restore_gpr();
    restore_eflags(pir1);
    if (lsenv->tr_data->softfpu_stack_state_cached) {
        gen_softfpu_stack_state_cache_enter();
    }
}

__attribute__((unused))
static void gen_softfpu_helper_call(IR2_OPND func_addr_opnd)
{
    save_imm_cache();
    la_jirl(ra_ir2_opnd, func_addr_opnd, 0);
    restore_imm_cache();

    /* Helpers clobber the caller-saved host registers mapped to R8-R15. */
    if (latx_x87_inline()) {
        restore_gpr();
    }
}

__attribute__((unused))
static void gen_softfpu_helper1(ADDR func)
{
    IR2_OPND func_addr_opnd = ra_alloc_dbt_arg2();
    li_d(func_addr_opnd, (ADDR)func);
    la_mov64(a0_ir2_opnd, env_ir2_opnd);
    gen_softfpu_helper_call(func_addr_opnd);
}

__attribute__((unused))
static void gen_softfpu_helper2i(ADDR func, int arg1)
{
    IR2_OPND func_addr_opnd = ra_alloc_dbt_arg2();
    li_d(func_addr_opnd, (ADDR)func);
    la_mov64(a0_ir2_opnd, env_ir2_opnd);
    li_d(a1_ir2_opnd, arg1);
    /* load func_addr and jmp */
    gen_softfpu_helper_call(func_addr_opnd);
}

__attribute__((unused))
static void gen_softfpu_helper2m_16s(ADDR func, IR2_OPND mem_opnd)
{
    IR2_OPND func_addr_opnd = ra_alloc_dbt_arg2();
    li_d(func_addr_opnd, (ADDR)func);
    la_mov64(a0_ir2_opnd, env_ir2_opnd);
    la_ld_h(a1_ir2_opnd, mem_opnd, 0);
    /* load func_addr and jmp */
    gen_softfpu_helper_call(func_addr_opnd);
}

__attribute__((unused))
static void gen_softfpu_helper2m_16u(ADDR func, IR2_OPND mem_opnd)
{
    IR2_OPND func_addr_opnd = ra_alloc_dbt_arg2();
    li_d(func_addr_opnd, (ADDR)func);
    la_mov64(a0_ir2_opnd, env_ir2_opnd);
    la_ld_hu(a1_ir2_opnd, mem_opnd, 0);
    /* load func_addr and jmp */
    gen_softfpu_helper_call(func_addr_opnd);
}

__attribute__((unused))
static void gen_softfpu_helper2m_32s(ADDR func, IR2_OPND mem_opnd)
{
    IR2_OPND func_addr_opnd = ra_alloc_dbt_arg2();
    li_d(func_addr_opnd, (ADDR)func);
    la_mov64(a0_ir2_opnd, env_ir2_opnd);
    la_ld_w(a1_ir2_opnd, mem_opnd, 0);
    /* load func_addr and jmp */
    gen_softfpu_helper_call(func_addr_opnd);
}

__attribute__((unused))
static void gen_softfpu_helper2m_32u(ADDR func, IR2_OPND mem_opnd)
{
    IR2_OPND func_addr_opnd = ra_alloc_dbt_arg2();
    li_d(func_addr_opnd, (ADDR)func);
    la_mov64(a0_ir2_opnd, env_ir2_opnd);
    la_ld_wu(a1_ir2_opnd, mem_opnd, 0);
    /* load func_addr and jmp */
    gen_softfpu_helper_call(func_addr_opnd);
}

__attribute__((unused))
static void gen_softfpu_helper2m_64(ADDR func, IR2_OPND mem_opnd)
{
    IR2_OPND func_addr_opnd = ra_alloc_dbt_arg2();
    li_d(func_addr_opnd, (ADDR)func);
    la_mov64(a0_ir2_opnd, env_ir2_opnd);
    la_ld_d(a1_ir2_opnd, mem_opnd, 0);
    /* load func_addr and jmp */
    gen_softfpu_helper_call(func_addr_opnd);
}

__attribute__((unused))
static void gen_softfpu_helper2m_ptr(ADDR func, IR2_OPND ptr)
{
    IR2_OPND func_addr_opnd = ra_alloc_dbt_arg2();
    li_d(func_addr_opnd, (ADDR)func);
    la_mov64(a0_ir2_opnd, env_ir2_opnd);
    la_mov64(a1_ir2_opnd, ptr);
    /* load func_addr and jmp */
    gen_softfpu_helper_call(func_addr_opnd);
}

__attribute__((unused))
static void gen_softfpu_helper3i(ADDR func, IR2_OPND arg1,
                                int arg2)
{
    IR2_OPND func_addr_opnd = ra_alloc_dbt_arg2();
    li_d(func_addr_opnd, (ADDR)func);
    la_mov64(a0_ir2_opnd, env_ir2_opnd);
    la_mov64(a1_ir2_opnd, arg1);
    li_d(a2_ir2_opnd, arg2);
    /* load func_addr and jmp */
    gen_softfpu_helper_call(func_addr_opnd);
}

__attribute__((unused))
static void gen_softfpu_helper3_ll(ADDR func, IR2_OPND arg1, IR2_OPND arg2)
{
    IR2_OPND func_addr_opnd = ra_alloc_dbt_arg2();
    li_d(func_addr_opnd, (ADDR)func);
    la_mov64(a0_ir2_opnd, env_ir2_opnd);
    la_mov64(a1_ir2_opnd, arg1);
    la_mov64(a2_ir2_opnd, arg2);
    /* load func_addr and jmp */
    gen_softfpu_helper_call(func_addr_opnd);
}


static bool translate_wait_softfpu(IR1_INST *pir1)
{
    if (option_hard_float80) {
        IR2_OPND sw = ra_alloc_itemp();
        IR2_OPND done = ra_alloc_label();

        load_x87_status(sw);
        la_andi(sw, sw, 1 << X87_SR_OFF_ES);
        la_beq(sw, zero_ir2_opnd, done);
        ra_free_temp(sw);
        /* The helper can leave translated code to deliver #MF. */
        gen_softfpu_helper_prologue(pir1);
        gen_softfpu_helper1((ADDR)helper_fwait);
        gen_softfpu_helper_epilogue(pir1);
        la_label(done);
    } else {
        gen_softfpu_helper1((ADDR)helper_fwait);
    }
    return true;
}

static void gen_fp80_const(IR2_OPND dst, unsigned se, uint64_t sig)
{
    IR2_OPND tmp = ra_alloc_itemp();

    li_d(tmp, sig);
    la_vinsgr2vr_d(dst, tmp, 0);
    li_d(tmp, se);
    la_vinsgr2vr_d(dst, tmp, 1);
    ra_free_temp(tmp);
}

#define FP80_INT_BIT (UINT64_C(1) << 63)

static void gen_fp80_nearest_extended(void)
{
    IR2_OPND fcsr = ra_alloc_itemp();
    IR2_OPND pc = ra_alloc_itemp();

    la_movfcsr2gr(fcsr, fcsr_ir2_opnd);
    la_bstrins_w(fcsr, zero_ir2_opnd, FCSR_OFF_RM + 1, FCSR_OFF_RM);
    li_d(pc, 3);
    la_bstrins_w(fcsr, pc, 14, 13);
    la_movgr2fcsr(fcsr_ir2_opnd, fcsr);
    ra_free_temp(pc);
    ra_free_temp(fcsr);
}

static void gen_fp80_guest_round_extended(void)
{
    gen_softfpu_x87_fcsr_enter();
    IR2_OPND pc = ra_alloc_itemp();
    li_d(pc, 3);
    update_fcsr_pm(pc);
    ra_free_temp(pc);
}

/* Recover the rounding error of a normal RN product from its exact 128-bit
 * significand. Do not generate an extra underflow for an unrepresentable
 * correction. Inputs and product must not alias the error register. */
static void gen_fp80_product_error(IR2_OPND error, IR2_OPND a, IR2_OPND b,
                                   IR2_OPND product)
{
    IR2_OPND high = ra_alloc_itemp();
    IR2_OPND low = ra_alloc_itemp();
    IR2_OPND tmp = ra_alloc_itemp();
    IR2_OPND se = ra_alloc_itemp();
    IR2_OPND align = ra_alloc_label();
    IR2_OPND rounded_down = ra_alloc_label();
    IR2_OPND sign = ra_alloc_label();
    IR2_OPND zero = ra_alloc_label();
    IR2_OPND done = ra_alloc_label();

    la_vpickve2gr_du(se, product, 1);
    la_bstrpick_w(tmp, se, 14, 0);
    li_d(high, 64);
    la_bge(high, tmp, zero);
    li_d(high, 0x7fff);
    la_beq(high, tmp, zero);
    la_movfr2gr_d(high, a);
    la_movfr2gr_d(tmp, b);
    la_bge(high, zero_ir2_opnd, zero);
    la_bge(tmp, zero_ir2_opnd, zero);
    la_mul_d(low, high, tmp);
    la_mulh_du(high, high, tmp);
    la_blt(high, zero_ir2_opnd, align);
    la_srli_d(tmp, low, 63);
    la_slli_d(high, high, 1);
    la_or(high, high, tmp);
    la_slli_d(low, low, 1);
    la_label(align);
    la_beq(low, zero_ir2_opnd, zero);
    la_movfr2gr_d(tmp, product);
    la_beq(high, tmp, rounded_down);
    la_addi_d(high, high, 1);
    la_bne(high, zero_ir2_opnd, sign);
    la_addi_d(se, se, -1);            /* Rounded product carried into next binade. */
    la_label(sign);
    la_bstrpick_w(tmp, se, 15, 15);
    la_xori(tmp, tmp, 1);
    la_bstrins_w(se, tmp, 15, 15);
    la_sub_d(low, zero_ir2_opnd, low);
    la_label(rounded_down);
    la_clz_d(tmp, low);
    la_sll_d(low, low, tmp);
    la_bstrpick_w(high, se, 14, 0);
    la_addi_d(high, high, -64);
    la_sub_d(high, high, tmp);
    la_bge(zero_ir2_opnd, high, zero);
    la_bstrins_w(se, high, 14, 0);
    la_vinsgr2vr_d(error, low, 0);
    la_vinsgr2vr_d(error, se, 1);
    la_b(done);
    la_label(zero);
    la_vxor_v(error, error, error);
    la_label(done);
    ra_free_temp(se);
    ra_free_temp(tmp);
    ra_free_temp(low);
    ra_free_temp(high);
}

static void gen_hard_float80_f2xm1(void)
{
    IR2_OPND st = ra_alloc_st(0);
    IR2_OPND x = ra_alloc_ftemp();
    IR2_OPND p = ra_alloc_ftemp();
    IR2_OPND one = ra_alloc_ftemp();
    IR2_OPND divisor = ra_alloc_ftemp();
    IR2_OPND low = ra_alloc_ftemp();
    IR2_OPND original = ra_alloc_ftemp();
    IR2_OPND hi = ra_alloc_itemp();
    IR2_OPND exp = ra_alloc_itemp();
    IR2_OPND tmp = ra_alloc_itemp();
    IR2_OPND sig = ra_alloc_itemp();
    IR2_OPND normal = ra_alloc_label();
    IR2_OPND unit = ra_alloc_label();
    IR2_OPND special = ra_alloc_label();
    IR2_OPND invalid = ra_alloc_label();
    IR2_OPND series = ra_alloc_label();
    IR2_OPND round = ra_alloc_label();
    IR2_OPND tiny = ra_alloc_label();
    IR2_OPND commit = ra_alloc_label();
    IR2_OPND done = ra_alloc_label();

    la_x86fmov_ld(x, st);
    la_vpickve2gr_du(hi, x, 1);
    la_bstrpick_w(exp, hi, 14, 0);
    la_movfr2gr_d(sig, x);
    la_bne(exp, zero_ir2_opnd, normal);
    la_beq(sig, zero_ir2_opnd, done);    /* Preserve signed zero. */
    la_b(series);
    la_label(normal);
    la_bge(sig, zero_ir2_opnd, special);
    li_d(tmp, 0x7fff);
    la_beq(exp, tmp, special);
    li_d(tmp, 0x3fff);
    la_beq(exp, tmp, unit);
    la_blt(exp, tmp, series);
    la_b(invalid);

    la_label(unit);
    li_d(tmp, FP80_INT_BIT);
    la_bne(sig, tmp, invalid);
    la_bstrpick_w(tmp, hi, 15, 15);
    la_beq(tmp, zero_ir2_opnd, done);    /* 2^1 - 1 = 1. */
    gen_fp80_const(x, 0xbffe, FP80_INT_BIT);
    la_b(commit);

    la_label(special);
    li_d(tmp, 0x7fff);
    la_bne(exp, tmp, invalid);
    li_d(tmp, FP80_INT_BIT);
    la_beq(sig, tmp, invalid);
    la_x86fadd_ld(x, x, x);
    la_b(commit);
    la_label(invalid);
    la_vxor_v(x, x, x);
    la_x86fdiv_ld(x, x, x);
    la_b(commit);

    la_label(series);
    ra_free_temp(sig);
    ra_free_temp(hi);
    li_d(tmp, 0x0040);
    la_blt(exp, tmp, tiny);
    gen_fp80_nearest_extended();
    la_x86fmov_ld(original, x);
    gen_fp80_const(p, 0x3ffe, UINT64_C(0xb17217f7d1cf79ac));
    la_x86fmul_ld(x, x, p);
    gen_fp80_product_error(low, original, p, x);
    /* Low part of log(2) and error in the leading product. */
    gen_fp80_const(p, 0xbfbc, UINT64_C(0xd87edabf495b3762));
    la_x86fmul_ld(p, p, original);
    la_x86fadd_ld(low, low, p);
    li_d(tmp, 0x3fbc);
    la_blt(exp, tmp, round);
    ra_free_temp(exp);
    gen_fp80_const(one, 0x3fff, FP80_INT_BIT);
    la_x86fmov_ld(p, one);
    li_d(tmp, 24);
    IR2_OPND loop = ra_alloc_label();
    la_label(loop);
    /* Compute the nonlinear part separately from x. |x| <= log(2). */
    la_movgr2fr_w(divisor, tmp);
    la_x86ffint_ld_w(divisor, divisor);
    la_x86fmul_ld(p, x, p);
    la_x86fdiv_ld(p, p, divisor);
    la_x86fadd_ld(p, p, one);
    la_addi_d(tmp, tmp, -1);
    IR2_OPND limit = ra_alloc_itemp();
    li_d(limit, 2);
    la_blt(limit, tmp, loop);
    ra_free_temp(limit);
    ra_free_temp(tmp);
    la_x86fmul_ld(p, p, x);
    la_x86fmul_ld(p, p, x);
    gen_fp80_const(divisor, 0x3ffe, FP80_INT_BIT);
    la_x86fmul_ld(p, p, divisor);
    /* If t = x + low, exp(t)-1 = x + p + low*(1+x+p). */
    la_x86fadd_ld(divisor, x, p);
    la_x86fadd_ld(divisor, divisor, one);
    la_x86fmul_ld(low, low, divisor);
    la_x86fadd_ld(low, p, low);

    la_label(round);
    gen_fp80_guest_round_extended();
    la_x86fadd_ld(x, x, low);
    gen_softfpu_x87_fcsr_enter();
    la_b(commit);
    la_label(tiny);
    gen_fp80_guest_round_extended();
    gen_fp80_const(p, 0x3ffe, UINT64_C(0xb17217f7d1cf79ac));
    la_x86fmul_ld(x, x, p);
    gen_softfpu_x87_fcsr_enter();
    la_label(commit);
    IR2_OPND sw = ra_alloc_itemp();
    la_update_sw_by_fcsr(sw);
    ra_free_temp(sw);
    la_x86fmov_ld(st, x);
    la_label(done);
    ra_free_temp(original);
    ra_free_temp(low);
    ra_free_temp(divisor);
    ra_free_temp(one);
    ra_free_temp(p);
    ra_free_temp(x);
}

static bool translate_f2xm1_softfpu(IR1_INST *pir1)
{
    if (option_hard_float80) {
        gen_hard_float80_f2xm1();
        return true;
    }
    gen_softfpu_helper1((ADDR)helper_f2xm1);
    return true;
}

static void gen_float80_unmasked(IR1_INST *pir1, IR2_OPND dest,
                                 IR2_OPND a, IR2_OPND b, int op)
{
    int offset = offsetof(CPUX86State, native_fp80);
    IR2_OPND temp = ra_alloc_ftemp();
    IR2_OPND memory_d = ra_alloc_itemp();
    bool memory_operand = false;

    lsassert(offset + 16 <= 0x7ff);
    /* Ordinary VST/VLD do not apply the hardware x87 TOP mapping. */
    la_x86fmov_ld(temp, a);
    la_vst(temp, env_ir2_opnd, offset);
    la_x86fmov_ld(temp, b);
    la_vst(temp, env_ir2_opnd, offset + 16);
    for (int i = 0; i < ir1_opnd_num(pir1); ++i) {
        memory_operand |= ir1_opnd_is_mem(ir1_get_opnd(pir1, i));
    }
    if (memory_operand) {
        la_movfcsr2gr(memory_d, fcsr_ir2_opnd);
        la_bstrpick_w(memory_d, memory_d, FCSR_OFF_CAUSE_D, FCSR_OFF_CAUSE_D);
    } else {
        la_ori(memory_d, zero_ir2_opnd, 0);
    }
    la_st_b(memory_d, env_ir2_opnd, offsetof(CPUX86State, ft0_denormal));
    ra_free_temp(memory_d);
    gen_softfpu_helper_prologue(pir1);
    gen_softfpu_helper2i((ADDR)helper_latx_float80, op);
    gen_softfpu_helper_epilogue(pir1);
    la_vld(temp, env_ir2_opnd, offset);
    la_x86fmov_ld(dest, temp);
    ra_free_temp(temp);
}

/* A real32/real64 memory load is one part of the guest instruction.  Its
 * provisional D must not survive a higher-priority NaN/invalid/divide-zero
 * result; preserve D that was already sticky before this instruction.
 */
static void reconcile_float80_denormal(IR2_OPND result, bool compare)
{
    IR2_OPND value = ra_alloc_itemp();
    IR2_OPND fcsr = ra_alloc_itemp();
    IR2_OPND restore = ra_alloc_label();
    IR2_OPND done = ra_alloc_label();
    IR2_OPND temp = ra_alloc_ftemp();

    la_movfcsr2gr(fcsr, fcsr_ir2_opnd);
    la_bstrpick_w(value, fcsr, FCSR_OFF_CAUSE_Z, FCSR_OFF_CAUSE_Z);
    la_bne(value, zero_ir2_opnd, restore);
    la_x86fmov_ld(temp, result);
    if (compare) {
        la_movfr2gr_d(value, temp);
        la_addi_d(value, value, -7);
        la_bne(value, zero_ir2_opnd, done);
    } else {
        la_vpickve2gr_du(value, temp, 1);
        la_bstrpick_d(value, value, 14, 0);
        li_d(fcsr, 0x7fff);
        la_bne(value, fcsr, done);
        la_movfr2gr_d(value, temp);
        la_slli_d(value, value, 1);
        la_beq(value, zero_ir2_opnd, done);
    }
    la_label(restore);
    la_movfcsr2gr(fcsr, fcsr_ir2_opnd);
    load_x87_status(value);
    la_bstrpick_w(value, value, X87_SR_OFF_DE, X87_SR_OFF_DE);
    la_bstrins_w(fcsr, value, FCSR_OFF_FLAGS_D, FCSR_OFF_FLAGS_D);
    la_movgr2fcsr(fcsr_ir2_opnd, fcsr);
    la_label(done);
    ra_free_temp(temp);
    ra_free_temp(fcsr);
    ra_free_temp(value);
}

/* FCSR exception bits are merged into SW before checking the guest masks.
 * Keep host traps masked: x87 delivers the pending exception at WAIT. */
static void gen_hard_float80_check_exceptions(IR2_OPND sw, IR2_OPND done)
{
    IR2_OPND pending = ra_alloc_itemp();
    IR2_OPND mask = ra_alloc_itemp();
    IR2_OPND masked = ra_alloc_label();

    load_x87_control(mask);
    la_andn(pending, sw, mask);
    la_andi(pending, pending, 0x3f);
    la_beq(pending, zero_ir2_opnd, masked);
    li_d(mask, (1 << X87_SR_OFF_ES) | (1 << X87_SR_OFF_B));
    la_or(sw, sw, mask);
    store_x87_status(sw);
    /* These three exceptions occur before the arithmetic commits. */
    la_andi(pending, pending, (1 << X87_SR_OFF_IE) | (1 << X87_SR_OFF_DE) |
                             (1 << X87_SR_OFF_ZE));
    la_bne(pending, zero_ir2_opnd, done);
    la_label(masked);
    ra_free_temp(mask);
    ra_free_temp(pending);
}

static void gen_fp80_arith_op(IR1_OPCODE opcode, IR2_OPND result, IR2_OPND a,
                              IR2_OPND b)
{
    switch (opcode) {
    case dt_X86_INS_FADD: case dt_X86_INS_FADDP: case dt_X86_INS_FIADD:
        la_x86fadd_ld(result, a, b);
        break;
    case dt_X86_INS_FSUB: case dt_X86_INS_FSUBP: case dt_X86_INS_FISUB:
        la_x86fsub_ld(result, a, b);
        break;
    case dt_X86_INS_FSUBR: case dt_X86_INS_FSUBRP: case dt_X86_INS_FISUBR:
        la_x86fsub_ld(result, b, a);
        break;
    case dt_X86_INS_FMUL: case dt_X86_INS_FMULP: case dt_X86_INS_FIMUL:
        la_x86fmul_ld(result, a, b);
        break;
    case dt_X86_INS_FDIV: case dt_X86_INS_FDIVP: case dt_X86_INS_FIDIV:
        la_x86fdiv_ld(result, a, b);
        break;
    case dt_X86_INS_FDIVR: case dt_X86_INS_FDIVRP: case dt_X86_INS_FIDIVR:
        la_x86fdiv_ld(result, b, a);
        break;
    case dt_X86_INS_FABS:
        la_x86fabs_ld(result, b);
        break;
    case dt_X86_INS_FCHS:
        la_x86fneg_ld(result, b);
        break;
    case dt_X86_INS_FSQRT:
        la_x86fsqrt_ld(result, b);
        break;
    default:
        lsassert(0);
        break;
    }
}

static void gen_fp80_bias(IR2_OPND value, IR2_OPND bias)
{
    IR2_OPND hi = ra_alloc_itemp();
    IR2_OPND sig = ra_alloc_itemp();
    IR2_OPND exp = ra_alloc_itemp();
    IR2_OPND tmp = ra_alloc_itemp();
    IR2_OPND normal = ra_alloc_label();
    IR2_OPND pack = ra_alloc_label();
    IR2_OPND done = ra_alloc_label();

    la_movfr2gr_d(sig, value);
    la_beq(sig, zero_ir2_opnd, done);
    la_vpickve2gr_du(hi, value, 1);
    la_bstrpick_w(exp, hi, 14, 0);
    la_bne(exp, zero_ir2_opnd, normal);
    la_clz_d(tmp, sig);
    la_sll_d(sig, sig, tmp);
    la_sub_d(exp, exp, tmp);
    la_addi_d(exp, exp, 1);
    la_label(normal);
    la_add_d(exp, exp, bias);
    la_blt(zero_ir2_opnd, exp, pack);
    /* Only add/subtract can overflow with an operand too small to
     * normalize after biasing. Retain its sign and nonzero magnitude
     * as a sticky contribution far below the other operand's ULP. */
    li_d(exp, 1);
    la_label(pack);
    la_bstrins_w(hi, exp, 14, 0);
    la_vinsgr2vr_d(value, sig, 0);
    la_vinsgr2vr_d(value, hi, 1);
    la_label(done);
    ra_free_temp(tmp);
    ra_free_temp(exp);
    ra_free_temp(sig);
    ra_free_temp(hi);
}

static void gen_hard_float80_arith_range(int op, IR1_OPCODE opcode,
                                        IR2_OPND result, IR2_OPND a,
                                        IR2_OPND b)
{
    if (op == LATX_FP80_SQRT) {
        return;                        /* Finite square roots stay in range. */
    }
    IR2_OPND cw = ra_alloc_itemp();
    IR2_OPND fcsr = ra_alloc_itemp();
    IR2_OPND tmp = ra_alloc_itemp();
    IR2_OPND ordinary = ra_alloc_label();
    IR2_OPND overflow = ra_alloc_label();
    IR2_OPND underflow = ra_alloc_label();
    IR2_OPND wrapped = ra_alloc_label();
    IR2_OPND denormal = ra_alloc_label();
    IR2_OPND done = ra_alloc_label();
    bool sum = op == LATX_FP80_ADD || op == LATX_FP80_SUB ||
               op == LATX_FP80_RSUB;
    int bias = sum ? 24576 : 12288;

    load_x87_control(cw);
    la_movfcsr2gr(fcsr, fcsr_ir2_opnd);
    la_andi(tmp, cw, 1 << X87_SR_OFF_DE);
    la_bne(tmp, zero_ir2_opnd, denormal);
    la_bstrpick_w(tmp, fcsr, FCSR_OFF_FLAGS_D, FCSR_OFF_FLAGS_D);
    la_beq(tmp, zero_ir2_opnd, ordinary);
    /* A precomputation exception suppresses all newly raised result flags.
     * Restore the old sticky flags (SW) and set D alone. */
    load_x87_status(tmp);
    la_bitrev_w(tmp, tmp);
    la_bstrpick_w(tmp, tmp, 29, 26);
    la_bstrins_w(fcsr, tmp, FCSR_OFF_FLAGS_Z, FCSR_OFF_FLAGS_I);
    la_bstrins_w(fcsr, zero_ir2_opnd, FCSR_OFF_CAUSE_Z, FCSR_OFF_CAUSE_I);
    la_movgr2fcsr(fcsr_ir2_opnd, fcsr);
    la_b(done);
    la_label(denormal);
    la_label(ordinary);
    la_andi(tmp, cw, 1 << X87_SR_OFF_OE);
    IR2_OPND check_underflow = ra_alloc_label();
    la_bne(tmp, zero_ir2_opnd, check_underflow);
    la_bstrpick_w(tmp, fcsr, FCSR_OFF_CAUSE_O, FCSR_OFF_CAUSE_O);
    la_bne(tmp, zero_ir2_opnd, overflow);
    la_label(check_underflow);
    la_andi(tmp, cw, 1 << X87_SR_OFF_UE);
    la_bne(tmp, zero_ir2_opnd, done);
    la_bstrpick_w(tmp, fcsr, FCSR_OFF_CAUSE_U, FCSR_OFF_CAUSE_U);
    la_bne(tmp, zero_ir2_opnd, underflow);
    /* A nonzero subnormal result is also an unmasked underflow when the
     * hardware did not set U because that subnormal was exact. */
    la_vpickve2gr_du(tmp, result, 1);
    la_bstrpick_w(tmp, tmp, 14, 0);
    la_bne(tmp, zero_ir2_opnd, done);
    la_movfr2gr_d(tmp, result);
    la_beq(tmp, zero_ir2_opnd, done);

    la_label(underflow);
    li_d(cw, bias);
    li_d(tmp, 1);
    la_bstrins_w(fcsr, tmp, FCSR_OFF_FLAGS_U, FCSR_OFF_FLAGS_U);
    la_b(wrapped);
    la_label(overflow);
    li_d(cw, -bias);
    la_label(wrapped);
    /* Re-run the arithmetic within range, with the guest RC and PC.
     * Only the wrapped, rounded significand determines the new PE. */
    load_x87_status(tmp);
    la_bstrpick_w(tmp, tmp, X87_SR_OFF_PE, X87_SR_OFF_PE);
    la_bstrins_w(fcsr, tmp, FCSR_OFF_FLAGS_I, FCSR_OFF_FLAGS_I);
    la_movgr2fcsr(fcsr_ir2_opnd, fcsr);
    ra_free_temp(tmp);
    ra_free_temp(fcsr);
    IR2_OPND x = ra_alloc_ftemp();
    IR2_OPND y = ra_alloc_ftemp();
    la_x86fmov_ld(x, a);
    la_x86fmov_ld(y, b);
    if (op == LATX_FP80_RDIV) {
        la_sub_d(cw, zero_ir2_opnd, cw);
    }
    gen_fp80_bias(x, cw);
    if (op == LATX_FP80_DIV || op == LATX_FP80_RDIV) {
        la_sub_d(cw, zero_ir2_opnd, cw);
    }
    gen_fp80_bias(y, cw);
    gen_fp80_arith_op(opcode, result, x, y);
    ra_free_temp(y);
    ra_free_temp(x);
    la_label(done);
    ra_free_temp(cw);
}

static void gen_float80_arith(IR1_INST *pir1, IR2_OPND dst, IR2_OPND src_opnd,
                              bool pop)
{
    IR2_OPND native_path = ra_alloc_label();
    IR2_OPND done = ra_alloc_label();
    int op = -1;

    switch (ir1_opcode(pir1)) {
    case dt_X86_INS_FADD: case dt_X86_INS_FADDP: case dt_X86_INS_FIADD:
        op = LATX_FP80_ADD; break;
    case dt_X86_INS_FSUB: case dt_X86_INS_FSUBP: case dt_X86_INS_FISUB:
        op = LATX_FP80_SUB; break;
    case dt_X86_INS_FSUBR: case dt_X86_INS_FSUBRP: case dt_X86_INS_FISUBR:
        op = LATX_FP80_RSUB; break;
    case dt_X86_INS_FMUL: case dt_X86_INS_FMULP: case dt_X86_INS_FIMUL:
        op = LATX_FP80_MUL; break;
    case dt_X86_INS_FDIV: case dt_X86_INS_FDIVP: case dt_X86_INS_FIDIV:
        op = LATX_FP80_DIV; break;
    case dt_X86_INS_FDIVR: case dt_X86_INS_FDIVRP: case dt_X86_INS_FIDIVR:
        op = LATX_FP80_RDIV; break;
    case dt_X86_INS_FSQRT:
        op = LATX_FP80_SQRT; break;
    default: break;
    }
    if (op >= 0 && !option_hard_float80) {
        IR2_OPND cw = ra_alloc_itemp();
        load_x87_control(cw);
        la_andi(cw, cw, 1 << X87_SR_OFF_DE);
        la_bne(cw, zero_ir2_opnd, native_path);
        ra_free_temp(cw);
        /* D is a precomputation exception: preserve operands and defer #MF. */
        gen_float80_unmasked(pir1, dst, dst, src_opnd, op);
        la_b(done);
    }
    la_label(native_path);
    bool stage = option_hard_float80 && op >= 0;
    IR2_OPND result = stage ? ra_alloc_ftemp() : dst;
    gen_fp80_arith_op(ir1_opcode(pir1), result, dst, src_opnd);
    reconcile_float80_denormal(result, false);
    if (stage) {
        gen_hard_float80_arith_range(op, ir1_opcode(pir1), result, dst,
                                    src_opnd);
    }
    IR2_OPND sw_opnd = ra_alloc_itemp();
    la_update_sw_by_fcsr(sw_opnd);
    if (stage) {
        gen_hard_float80_check_exceptions(sw_opnd, done);
        la_x86fmov_ld(dst, result);
        ra_free_temp(result);
    }
    ra_free_temp(sw_opnd);
    if (option_hard_float80 && pop) {
        la_fpu_pop();
    }
    la_label(done);
}

static void gen_float80_ST0_MEM(IR1_INST *pir1, IR2_OPND mem_opnd,
                                int opnd_size, bool is_integer)
{
    IR2_OPND st0_opnd;
    IR2_OPND src_opnd = ra_alloc_ftemp();

    if (option_stack) {
        st0_opnd = ra_alloc_st(0);
    } else {
        st0_opnd = ra_alloc_ftemp();
        get_float80_from_stn(st0_opnd, 0);
    }

    if (opnd_size == 64) {
        la_fld_d(src_opnd, mem_opnd, 0);
        if (is_integer) {
            la_x86ffint_ld_l(src_opnd, src_opnd);
        } else {
            la_x86fcvt_ld_d(src_opnd, src_opnd);
        }
    } else if (opnd_size == 32) {
        la_fld_s(src_opnd, mem_opnd, 0);
        if (is_integer) {
            la_x86ffint_ld_w(src_opnd, src_opnd);
        } else {
            la_x86fcvt_ld_s(src_opnd, src_opnd);
        }
    } else if (opnd_size == 16) {
        IR2_OPND itemp = ra_alloc_itemp();

        la_ld_h(itemp, mem_opnd, 0);
        if (is_integer) {
            la_movgr2fr_d(src_opnd, itemp);
            la_x86ffint_ld_w(src_opnd, src_opnd);
        } else {
            lsassertm(!is_integer, "convert 16-bit floating point?\n");
        }
        ra_free_temp(itemp);
    } else {
        lsassert(0);
    }

    gen_float80_arith(pir1, st0_opnd, src_opnd, false);
    if (!option_stack) {
        save_float80_to_stn(st0_opnd, 0);
    }

    if (!option_stack) {
        ra_free_temp(st0_opnd);
    }
    ra_free_temp(src_opnd);
}

static void gen_float80_STN_ST0(IR1_INST *pir1, int opnd_num, int stn)
{
    IR2_OPND st0_opnd, stn_opnd;
    if (option_stack) {
        st0_opnd = ra_alloc_st(0);
        stn_opnd = ra_alloc_st(stn);
    } else {
        st0_opnd = ra_alloc_ftemp();
        stn_opnd = ra_alloc_ftemp();

        get_float80_from_stn(stn_opnd, stn);
        get_float80_from_stn(st0_opnd, 0);
    }

    if (opnd_num == 1) {
        gen_float80_arith(pir1, st0_opnd, stn_opnd, false);
        if (!option_stack) {
            save_float80_to_stn(st0_opnd, 0);
        }
    } else if (opnd_num == 2) {
        gen_float80_arith(pir1, stn_opnd, st0_opnd, false);
        if (!option_stack) {
            save_float80_to_stn(stn_opnd, stn);
        }
    }
    if (!option_stack) {
        ra_free_temp(stn_opnd);
        ra_free_temp(st0_opnd);
    }
}

static void gen_float80_STN_ST0_pop(IR1_INST *pir1, int stn)
{
    IR2_OPND st0_opnd, stn_opnd;
    if (option_stack) {
        st0_opnd = ra_alloc_st(0);
        stn_opnd = ra_alloc_st(stn);
    } else {
        st0_opnd = ra_alloc_ftemp();
        stn_opnd = ra_alloc_ftemp();
        get_float80_from_stn(stn_opnd, stn);
        get_float80_from_stn(st0_opnd, 0);
    }

    gen_float80_arith(pir1, stn_opnd, st0_opnd, true);
    if (!option_stack) {
        save_float80_to_stn(stn_opnd, stn);
    }
    if (!option_hard_float80) {
        la_fpu_pop();
    }

    if (!option_stack) {
        ra_free_temp(stn_opnd);
        ra_free_temp(st0_opnd);
    }
}

static void la_calcute_float64(IR1_INST *pir1, IR2_OPND float80_dest,
                               IR2_OPND src_opnd, bool src_is_float80)
{
    IR2_OPND ftemp = ra_alloc_ftemp();

    la_vextrins_h(ftemp, float80_dest, 0x4);
    la_fcvt_d_ld(float80_dest, float80_dest, ftemp);

    if (src_is_float80) {
        la_vextrins_h(ftemp, src_opnd, 0x4);
        la_fcvt_d_ld(src_opnd, src_opnd, ftemp);
    }

    switch (ir1_opcode(pir1)) {
    case dt_X86_INS_FADD:
    case dt_X86_INS_FADDP:
    case dt_X86_INS_FIADD:
        la_fadd_d(float80_dest, float80_dest, src_opnd);
        break;
    case dt_X86_INS_FSUB:
    case dt_X86_INS_FSUBP:
    case dt_X86_INS_FISUB:
        la_fsub_d(float80_dest, float80_dest, src_opnd);
        break;
    case dt_X86_INS_FSUBR:
    case dt_X86_INS_FSUBRP:
    case dt_X86_INS_FISUBR:
        la_fsub_d(float80_dest, src_opnd, float80_dest);
        break;
    case dt_X86_INS_FMUL:
    case dt_X86_INS_FMULP:
    case dt_X86_INS_FIMUL:
        la_fmul_d(float80_dest, float80_dest, src_opnd);
        break;
    case dt_X86_INS_FDIV:
    case dt_X86_INS_FDIVP:
    case dt_X86_INS_FIDIV:
        la_fdiv_d(float80_dest, float80_dest, src_opnd);
        break;
    case dt_X86_INS_FDIVR:
    case dt_X86_INS_FDIVRP:
    case dt_X86_INS_FIDIVR:
        la_fdiv_d(float80_dest, src_opnd, float80_dest);
        break;
    case dt_X86_INS_FSQRT:
        la_fsqrt_d(float80_dest, src_opnd);
        break;
    case dt_X86_INS_FRNDINT:
        la_frint_d(float80_dest, src_opnd);
        break;
    case dt_X86_INS_FSCALE:
        la_ftintrz_l_d(ftemp, src_opnd);
        la_fscaleb_d(float80_dest, float80_dest, ftemp);
        break;
    default:
        lsassert(0);
        break;
    }

    la_fcvt_ud_d(ftemp, float80_dest);
    la_fcvt_ld_d(float80_dest, float80_dest);
    la_vextrins_h(float80_dest, ftemp, 0x40);

    ra_free_temp(ftemp);

}

static void gen_float64_ST0_MEM(IR1_INST *pir1, IR2_OPND mem_opnd,
                                int opnd_size, bool is_integer)
{
    IR2_OPND st0_opnd = ra_alloc_ftemp();
    IR2_OPND src_opnd = ra_alloc_ftemp();

    if (opnd_size == 64) {
        la_fld_d(src_opnd, mem_opnd, 0);
        if (is_integer) {
            la_ffint_d_l(src_opnd, src_opnd);
        }
    } else if (opnd_size == 32) {
        la_fld_s(src_opnd, mem_opnd, 0);
        if (is_integer) {
            la_ffint_d_w(src_opnd, src_opnd);
        } else {
            la_fcvt_d_s(src_opnd, src_opnd);
        }
    } else if (opnd_size == 16) {
        IR2_OPND itemp = ra_alloc_itemp();

        la_ld_h(itemp, mem_opnd, 0);
        if (is_integer) {
            la_movgr2fr_d(src_opnd, itemp);
            la_ffint_d_w(src_opnd, src_opnd);
        } else {
            lsassertm(!is_integer, "convert 16-bit floating point?\n");
        }
    } else {
        lsassert(0);
    }

    get_float80_from_stn(st0_opnd, 0);
    la_calcute_float64(pir1, st0_opnd, src_opnd, false);
    save_float80_to_stn(st0_opnd, 0);

    ra_free_temp(st0_opnd);
    ra_free_temp(src_opnd);
}

static void gen_float64_STN_ST0(IR1_INST *pir1, int opnd_num, int stn)
{
    IR2_OPND stn_opnd = ra_alloc_ftemp();
    IR2_OPND st0_opnd = ra_alloc_ftemp();

    get_float80_from_stn(stn_opnd, stn);
    get_float80_from_stn(st0_opnd, 0);
    if (opnd_num == 1) {
        la_calcute_float64(pir1, st0_opnd, stn_opnd, true);
        save_float80_to_stn(st0_opnd, 0);
    } else if (opnd_num == 2) {
        la_calcute_float64(pir1, stn_opnd, st0_opnd, true);
        save_float80_to_stn(stn_opnd, stn);
    }

    ra_free_temp(stn_opnd);
    ra_free_temp(st0_opnd);
}

static void gen_float64_STN_ST0_pop(IR1_INST *pir1, int stn)
{
    IR2_OPND stn_opnd = ra_alloc_ftemp();
    IR2_OPND st0_opnd = ra_alloc_ftemp();

    get_float80_from_stn(stn_opnd, stn);
    get_float80_from_stn(st0_opnd, 0);
    la_calcute_float64(pir1, stn_opnd, st0_opnd, true);
    save_float80_to_stn(stn_opnd, stn);
    la_fpu_pop();

    ra_free_temp(stn_opnd);
    ra_free_temp(st0_opnd);
}

static bool translate_fabs_softfpu(IR1_INST *pir1)
{
    if (latx_x87_inline() && (!latx_x87_float80_mask() ||
        (latx_x87_fast(0x400000000)))) {
        if (latx_x87_float80_mask() & 0x1000) {
            if (option_stack) {
                IR2_OPND st0_opnd = ra_alloc_st(0);

                la_x86fabs_ld(st0_opnd, st0_opnd);
            } else {
                IR2_OPND st0_opnd = ra_alloc_ftemp();

                get_float80_from_stn(st0_opnd, 0);
                gen_float80_arith(pir1, st0_opnd, st0_opnd, false);
                save_float80_to_stn(st0_opnd, 0);

                ra_free_temp(st0_opnd);
            }

        } else {
            if (option_stack) {
                gen_softfpu_helper_prologue(pir1);
                gen_softfpu_helper1((ADDR)helper_fabs_ST0);
                gen_softfpu_helper_epilogue(pir1);
            } else {
                IR2_OPND high_opnd = ra_alloc_itemp();

				IR2_OPND stn_opnd_addr = get_stn_opnd_addr(0);
				la_ld_hu(high_opnd, stn_opnd_addr, 8);
				la_bstrpick_d(high_opnd, high_opnd, 14, 0);
				la_st_h(high_opnd, stn_opnd_addr, 8);
			}
        }
    } else {
        if (latx_x87_inline()) {
            gen_softfpu_helper_prologue(pir1);
        }
        gen_softfpu_helper1((ADDR)helper_fabs_ST0);
        if (latx_x87_inline()) {
            gen_softfpu_helper_epilogue(pir1);
        }
    }
    return true;
}

static bool translate_faddp_softfpu(IR1_INST *pir1)
{
    IR1_OPND *src = ir1_get_opnd(pir1, 0);
	int stn = ir1_opnd_base_reg_num(src);
    if (latx_x87_inline() &&
        latx_x87_fast(LATX_SOFTFPU_FAST_FADDP)) {
        if (latx_x87_float80_mask()) {
            gen_float80_STN_ST0_pop(pir1, stn);
        } else {
            gen_float64_STN_ST0_pop(pir1, stn);
        }
    } else {
        gen_softfpu_helper2i((ADDR)helper_fadd_STN_ST0, stn);
        gen_softfpu_helper1((ADDR)helper_fpop);
    }
    return true;
}

static bool translate_fadd_softfpu(IR1_INST *pir1)
{
    int opnd_num = ir1_opnd_num(pir1);
    lsassert(opnd_num == 1 || opnd_num == 2);

    if (pir1->info->x86.opcode[0] == 0xde) {
        translate_faddp_softfpu(pir1);
        return true;
    }

    IR1_OPND *src = ir1_get_opnd(pir1, 0);
    if (ir1_opnd_is_mem(src)) {
        int opnd_size = ir1_opnd_size(src);
        IR2_OPND mem_opnd = convert_mem_no_offset(src);

        if (latx_x87_inline() &&
            latx_x87_fast(LATX_SOFTFPU_FAST_FADD)) {
            if (latx_x87_float80_mask()) {
                gen_float80_ST0_MEM(pir1, mem_opnd, opnd_size, false);
            } else {
                gen_float64_ST0_MEM(pir1, mem_opnd, opnd_size, false);
            }
        } else {
            if (opnd_size == 32) {
                gen_softfpu_helper2m_32s((ADDR)helper_flds_FT0, mem_opnd);
            } else {
                gen_softfpu_helper2m_64((ADDR)helper_fldl_FT0, mem_opnd);
            }
            gen_softfpu_helper1((ADDR)helper_fadd_ST0_FT0);
        }
        return true;
    }

    int stn = ir1_opnd_base_reg_num(src);
    if (latx_x87_inline() &&
        latx_x87_fast(LATX_SOFTFPU_FAST_FADD)) {
        if (latx_x87_float80_mask()) {
            gen_float80_STN_ST0(pir1, opnd_num, stn);
        } else {
            gen_float64_STN_ST0(pir1, opnd_num, stn);
        }
        return true;
    } else {
        if (opnd_num == 1) {
            gen_softfpu_helper2i((ADDR)helper_fmov_FT0_STN, stn);
            gen_softfpu_helper1((ADDR)helper_fadd_ST0_FT0);
            return true;
        } else if (opnd_num == 2) {
            gen_softfpu_helper2i((ADDR)helper_fadd_STN_ST0, stn);
            return true;
        }
    }
    lsassert(0);
    return false;
}

static void gen_hard_float80_raise(unsigned exception, IR2_OPND unmasked);

static void gen_hard_float80_fbld(IR2_OPND address)
{
    IR2_OPND value = ra_alloc_itemp();
    IR2_OPND digit = ra_alloc_itemp();
    IR2_OPND tmp = ra_alloc_itemp();
    IR2_OPND ten = ra_alloc_itemp();
    IR2_OPND ext = ra_alloc_ftemp();

    la_mov64(value, zero_ir2_opnd);
    li_d(ten, 10);
    for (int i = 8; i >= 0; --i) {
        la_ld_bu(digit, address, i);
        la_mul_d(value, value, ten);
        la_srli_d(tmp, digit, 4);
        la_add_d(value, value, tmp);
        la_mul_d(value, value, ten);
        la_andi(digit, digit, 15);
        la_add_d(value, value, digit);
    }
    la_ld_bu(digit, address, 9);
    la_bstrpick_d(digit, digit, 7, 7);
    la_movgr2fr_d(ext, value);
    la_x86ffint_ld_l(ext, ext);
    /* Set the sign after conversion to preserve BCD negative zero. */
    la_vpickve2gr_du(tmp, ext, 1);
    la_bstrins_d(tmp, digit, 15, 15);
    la_vinsgr2vr_d(ext, tmp, 1);
    ra_free_temp(ten);
    ra_free_temp(tmp);
    ra_free_temp(digit);
    ra_free_temp(value);
    la_fpu_push();
    la_x86fmov_ld(ra_alloc_st(0), ext);
    ra_free_temp(ext);
}

static void gen_hard_float80_fbstp(IR2_OPND address)
{
    IR2_OPND value = ra_alloc_itemp();
    IR2_OPND sign = ra_alloc_itemp();
    IR2_OPND tmp = ra_alloc_itemp();
    IR2_OPND old_fcsr = ra_alloc_itemp();
    IR2_OPND fcsr = ra_alloc_itemp();
    IR2_OPND ext = ra_alloc_ftemp();
    IR2_OPND st = ra_alloc_st(0);
    IR2_OPND invalid = ra_alloc_label();
    IR2_OPND pack = ra_alloc_label();
    IR2_OPND abs_done = ra_alloc_label();
    IR2_OPND pop = ra_alloc_label();
    IR2_OPND done = ra_alloc_label();

    la_x86fmov_ld(ext, st);
    la_vpickve2gr_du(sign, ext, 1);
    la_bstrpick_d(sign, sign, 15, 15);
    la_movfcsr2gr(old_fcsr, fcsr_ir2_opnd);
    la_x86ftint_l_ld(ext, st);
    la_movfr2gr_d(value, ext);
    ra_free_temp(ext);
    la_movfcsr2gr(fcsr, fcsr_ir2_opnd);
    la_bstrpick_w(tmp, fcsr, FCSR_OFF_CAUSE_V, FCSR_OFF_CAUSE_V);
    la_bne(tmp, zero_ir2_opnd, invalid);
    la_beq(sign, zero_ir2_opnd, abs_done);
    la_sub_d(value, zero_ir2_opnd, value);
    la_label(abs_done);
    li_d(tmp, UINT64_C(1000000000000000000));
    la_bltu(value, tmp, pack);

    la_label(invalid);
    la_movgr2fcsr(fcsr_ir2_opnd, old_fcsr);
    ra_free_temp(fcsr);
    ra_free_temp(old_fcsr);
    gen_hard_float80_raise(1 << X87_SR_OFF_IE, done);
    li_d(tmp, UINT64_C(0xc000000000000000));
    la_st_d(tmp, address, 0);
    li_d(tmp, 0xffff);
    la_st_h(tmp, address, 8);
    la_b(pop);

    la_label(pack);
    la_update_sw_by_fcsr(tmp);
    la_slli_d(sign, sign, 7);
    la_st_b(sign, address, 9);
    ra_free_temp(sign);
    IR2_OPND ten = ra_alloc_itemp();
    IR2_OPND hi = ra_alloc_itemp();
    li_d(ten, 10);
    for (int i = 0; i < 9; ++i) {
        la_mod_du(tmp, value, ten);
        la_div_du(value, value, ten);
        la_mod_du(hi, value, ten);
        la_div_du(value, value, ten);
        la_slli_d(hi, hi, 4);
        la_or(tmp, tmp, hi);
        la_st_b(tmp, address, i);
    }
    ra_free_temp(hi);
    ra_free_temp(ten);
    ra_free_temp(tmp);
    ra_free_temp(value);
    la_label(pop);
    la_fpu_pop();
    la_label(done);
}

static bool translate_fbld_softfpu(IR1_INST *pir1)
{
    IR1_OPND *opnd0 = ir1_get_opnd(pir1, 0);
    IR2_OPND mem_opnd = convert_mem_no_offset(opnd0);

    if (option_hard_float80) {
        gen_hard_float80_fbld(mem_opnd);
        ra_free_temp(mem_opnd);
    } else {
        gen_softfpu_helper2m_ptr((ADDR)helper_fbld_ST0, mem_opnd);
    }
    return true;
}

static bool translate_fbstp_softfpu(IR1_INST *pir1)
{
    IR1_OPND *opnd0 = ir1_get_opnd(pir1, 0);
    IR2_OPND mem_opnd = convert_mem_no_offset(opnd0);

    if (option_hard_float80) {
        gen_hard_float80_fbstp(mem_opnd);
        ra_free_temp(mem_opnd);
    } else {
        gen_softfpu_helper2m_ptr((ADDR)helper_fbst_ST0, mem_opnd);
        gen_softfpu_helper1((ADDR)helper_fpop);
    }
    return true;
}

static bool translate_fchs_softfpu(IR1_INST *pir1)
{
    if (latx_x87_inline() && (!latx_x87_float80_mask() ||
        (latx_x87_fast(0x800000000)))) {
        if (latx_x87_float80_mask() & 0x2000) {
            if (option_stack) {
                IR2_OPND st0_opnd = ra_alloc_st(0);

                la_x86fneg_ld(st0_opnd, st0_opnd);
            } else {
                IR2_OPND st0_opnd = ra_alloc_ftemp();

                get_float80_from_stn(st0_opnd, 0);
                gen_float80_arith(pir1, st0_opnd, st0_opnd, false);
                save_float80_to_stn(st0_opnd, 0);

                ra_free_temp(st0_opnd);
            }
        } else {
            IR2_OPND high_opnd = ra_alloc_itemp();
            IR2_OPND itemp = ra_alloc_itemp();

            IR2_OPND stn_opnd_addr = get_stn_opnd_addr(0);

            la_ld_hu(high_opnd, stn_opnd_addr, 8);
            li_wu(itemp, 0x8000);
            la_xor(high_opnd, high_opnd, itemp);
            la_st_h(high_opnd, stn_opnd_addr, 8);
        }
    } else {
        if (latx_x87_inline()) {
            gen_softfpu_helper_prologue(pir1);
        }
        gen_softfpu_helper1((ADDR)helper_fchs_ST0);
        if (latx_x87_inline()) {
            gen_softfpu_helper_epilogue(pir1);
        }
    }
    return true;
}

static bool translate_fcmovnb_softfpu(IR1_INST *pir1)
{
    IR2_OPND label_exit = ra_alloc_label();
    IR2_OPND flag_opnd = ra_alloc_itemp();
    la_x86mfflag(flag_opnd, CF_USEDEF_BIT);
    la_bne(flag_opnd, zero_ir2_opnd, label_exit);
    IR1_OPND *opnd1 = ir1_get_opnd(pir1, 1);
	int stn = ir1_opnd_base_reg_num(opnd1);

    if (latx_x87_inline() && (!latx_x87_float80_mask() ||
        (latx_x87_fast(0x1000000000)))) {
        fmov_STN_STM(0, stn);
    } else {
        if (latx_x87_inline()) {
            gen_softfpu_helper_prologue(pir1);
        }
        gen_softfpu_helper2i((ADDR)helper_fmov_ST0_STN, stn);
        if (latx_x87_inline()) {
            gen_softfpu_helper_epilogue(pir1);
        }
    }
    la_label(label_exit);
    return true;
}

static bool translate_fcmovb_softfpu(IR1_INST *pir1)
{
    IR2_OPND label_exit = ra_alloc_label();
    IR2_OPND flag_opnd = ra_alloc_itemp();
    la_x86mfflag(flag_opnd, CF_USEDEF_BIT);
    la_beq(flag_opnd, zero_ir2_opnd, label_exit);
    IR1_OPND *opnd1 = ir1_get_opnd(pir1, 1);
	int stn = ir1_opnd_base_reg_num(opnd1);

    if (latx_x87_inline() && (!latx_x87_float80_mask() ||
        (latx_x87_fast(0x1000000000)))) {
        fmov_STN_STM(0, stn);
    } else {
        if (latx_x87_inline()) {
            gen_softfpu_helper_prologue(pir1);
        }
        gen_softfpu_helper2i((ADDR)helper_fmov_ST0_STN, stn);
        if (latx_x87_inline()) {
            gen_softfpu_helper_epilogue(pir1);
        }
    }
    la_label(label_exit);
    return true;
}

static bool translate_fcmovnu_softfpu(IR1_INST *pir1)
{
    IR2_OPND label_exit = ra_alloc_label();
    IR2_OPND flag_opnd = ra_alloc_itemp();
    la_x86mfflag(flag_opnd, PF_USEDEF_BIT);
    la_bne(flag_opnd, zero_ir2_opnd, label_exit);
    IR1_OPND *opnd1 = ir1_get_opnd(pir1, 1);
	int stn = ir1_opnd_base_reg_num(opnd1);

    if (latx_x87_inline() && (!latx_x87_float80_mask() ||
        (latx_x87_fast(0x1000000000)))) {
        fmov_STN_STM(0, stn);
    } else {
        if (latx_x87_inline()) {
            gen_softfpu_helper_prologue(pir1);
        }
        gen_softfpu_helper2i((ADDR)helper_fmov_ST0_STN, stn);
        if (latx_x87_inline()) {
            gen_softfpu_helper_epilogue(pir1);
        }
    }
    la_label(label_exit);
    return true;
}

static bool translate_fcmovu_softfpu(IR1_INST *pir1)
{
    IR2_OPND label_exit = ra_alloc_label();
    IR2_OPND flag_opnd = ra_alloc_itemp();
    la_x86mfflag(flag_opnd, PF_USEDEF_BIT);
    la_beq(flag_opnd, zero_ir2_opnd, label_exit);
    IR1_OPND *opnd1 = ir1_get_opnd(pir1, 1);
	int stn = ir1_opnd_base_reg_num(opnd1);

    if (latx_x87_inline() && (!latx_x87_float80_mask() ||
        (latx_x87_fast(0x1000000000)))) {
        fmov_STN_STM(0, stn);
    } else {
        if (latx_x87_inline()) {
            gen_softfpu_helper_prologue(pir1);
        }
        gen_softfpu_helper2i((ADDR)helper_fmov_ST0_STN, stn);
        if (latx_x87_inline()) {
            gen_softfpu_helper_epilogue(pir1);
        }
    }
    la_label(label_exit);
    return true;
}

static bool translate_fcmove_softfpu(IR1_INST *pir1)
{
    IR2_OPND label_exit = ra_alloc_label();
    IR2_OPND flag_opnd = ra_alloc_itemp();
    la_x86mfflag(flag_opnd, ZF_USEDEF_BIT);
    la_beq(flag_opnd, zero_ir2_opnd, label_exit);
    IR1_OPND *opnd1 = ir1_get_opnd(pir1, 1);
	int stn = ir1_opnd_base_reg_num(opnd1);

    if (latx_x87_inline() && (!latx_x87_float80_mask() ||
        (latx_x87_fast(0x1000000000)))) {
        fmov_STN_STM(0, stn);
    } else {
        if (latx_x87_inline()) {
            gen_softfpu_helper_prologue(pir1);
        }
        gen_softfpu_helper2i((ADDR)helper_fmov_ST0_STN, stn);
        if (latx_x87_inline()) {
            gen_softfpu_helper_epilogue(pir1);
        }
    }
    la_label(label_exit);
    return true;
}

static bool translate_fcmovne_softfpu(IR1_INST *pir1)
{
    IR2_OPND label_exit = ra_alloc_label();
    IR2_OPND flag_opnd = ra_alloc_itemp();
    la_x86mfflag(flag_opnd, ZF_USEDEF_BIT);
    la_bne(flag_opnd, zero_ir2_opnd, label_exit);
    IR1_OPND *opnd1 = ir1_get_opnd(pir1, 1);
	int stn = ir1_opnd_base_reg_num(opnd1);

    if (latx_x87_inline() && (!latx_x87_float80_mask() ||
        (latx_x87_fast(0x1000000000)))) {
        fmov_STN_STM(0, stn);
    } else {
        if (latx_x87_inline()) {
            gen_softfpu_helper_prologue(pir1);
        }
        gen_softfpu_helper2i((ADDR)helper_fmov_ST0_STN, stn);
        if (latx_x87_inline()) {
            gen_softfpu_helper_epilogue(pir1);
        }
    }
    la_label(label_exit);
    return true;
}

static bool translate_fcmovbe_softfpu(IR1_INST *pir1)
{
    IR2_OPND label_exit = ra_alloc_label();
    IR2_OPND flag_opnd = ra_alloc_itemp();
    la_x86mfflag(flag_opnd, ZF_USEDEF_BIT | CF_USEDEF_BIT);
    la_beq(flag_opnd, zero_ir2_opnd, label_exit);
    IR1_OPND *opnd1 = ir1_get_opnd(pir1, 1);
	int stn = ir1_opnd_base_reg_num(opnd1);

    if (latx_x87_inline() && (!latx_x87_float80_mask() ||
        (latx_x87_fast(0x1000000000)))) {
        fmov_STN_STM(0, stn);
    } else {
        if (latx_x87_inline()) {
            gen_softfpu_helper_prologue(pir1);
        }
        gen_softfpu_helper2i((ADDR)helper_fmov_ST0_STN, stn);
        if (latx_x87_inline()) {
            gen_softfpu_helper_epilogue(pir1);
        }
    }
    la_label(label_exit);
    return true;
}

static bool translate_fcmovnbe_softfpu(IR1_INST *pir1)
{
    IR2_OPND label_exit = ra_alloc_label();
    IR2_OPND flag_opnd = ra_alloc_itemp();
    la_x86mfflag(flag_opnd, ZF_USEDEF_BIT | CF_USEDEF_BIT);
    la_bne(flag_opnd, zero_ir2_opnd, label_exit);
    IR1_OPND *opnd1 = ir1_get_opnd(pir1, 1);
	int stn = ir1_opnd_base_reg_num(opnd1);

    if (latx_x87_inline() && (!latx_x87_float80_mask() ||
        (latx_x87_fast(0x1000000000)))) {
        fmov_STN_STM(0, stn);
    } else {
        if (latx_x87_inline()) {
            gen_softfpu_helper_prologue(pir1);
        }
        gen_softfpu_helper2i((ADDR)helper_fmov_ST0_STN, stn);
        if (latx_x87_inline()) {
            gen_softfpu_helper_epilogue(pir1);
        }
    }
    la_label(label_exit);
    return true;
}

static bool translate_fcmovcc_softfpu(IR1_INST *pir1)
{
    bool ret;

    switch (ir1_opcode(pir1)) {
        case dt_X86_INS_FCMOVNB:
            ret = translate_fcmovnb_softfpu(pir1);
            break;
        case dt_X86_INS_FCMOVB:
            ret = translate_fcmovb_softfpu(pir1);
            break;
        case dt_X86_INS_FCMOVNU:
            ret = translate_fcmovnu_softfpu(pir1);
            break;
        case dt_X86_INS_FCMOVU:
            ret = translate_fcmovu_softfpu(pir1);
            break;
        case dt_X86_INS_FCMOVE:
            ret = translate_fcmove_softfpu(pir1);
            break;
        case dt_X86_INS_FCMOVNE:
            ret = translate_fcmovne_softfpu(pir1);
            break;
        case dt_X86_INS_FCMOVBE:
            ret =  translate_fcmovbe_softfpu(pir1);
            break;
        case dt_X86_INS_FCMOVNBE:
            ret = translate_fcmovnbe_softfpu(pir1);
            break;
        default:
            ret = false;
            break;
    }

    return ret;
}

#define C0_BIT (8)
#define C2_BIT (10)
#define C3_BIT (14)
#define BIT_C_F(bitcf) (~(1 << bitcf))

static void la_fcom_ST0_FT0(IR1_INST *pir1, bool is_eflags, bool is_quiet)
{
    IR1_OPCODE opcode = ir1_opcode(pir1);
    bool integer = opcode == dt_X86_INS_FICOM || opcode == dt_X86_INS_FICOMP;
    bool test_zero = opcode == dt_X86_INS_FTST;
    int C0_CF, C2_PF, C3_ZF;
    if (is_eflags) {
        C0_CF = 0;
        C2_PF = 2;
        C3_ZF = 6;
    } else {
        C0_CF = C0_BIT;
        C2_PF = C2_BIT;
        C3_ZF = C3_BIT;
    }

    /* ir1_opnd */
    int opnd_num = ir1_opnd_num(pir1);
    IR1_OPND *opnd0 = test_zero ? NULL : ir1_get_opnd(pir1, 0);

    int index;
    int stn = -1;
    switch (opcode) {
        case dt_X86_INS_FCOM:
        case dt_X86_INS_FCOMP:
            if (ir1_opnd_is_fpr(opnd0)) {
                stn = 1;
                if (opnd_num) {
                    stn = ir1_opnd_base_reg_num(opnd0);
                }
            }
            break;
        case dt_X86_INS_FUCOM:
        case dt_X86_INS_FUCOMP:
            stn = 1;
            if (opnd_num) {
                stn = ir1_opnd_base_reg_num(opnd0);
            }
            break;
        case dt_X86_INS_FCOMPP:
        case dt_X86_INS_FUCOMPP:
            stn = 1;
            break;
        case dt_X86_INS_FCOMI:
        case dt_X86_INS_FCOMIP:
            index = get_src_index(pir1);
            opnd0 = ir1_get_opnd(pir1, index);
            stn = ir1_opnd_base_reg_num(opnd0);
            break;
        case dt_X86_INS_FUCOMI:
        case dt_X86_INS_FUCOMIP:
            stn = ir1_opnd_base_reg_num(opnd0);
            break;
        default:
            break;
    }


    IR2_OPND st0, ft0;
    if (option_stack) {
        st0 = ra_alloc_st(0);
    } else {
        st0 = ra_alloc_ftemp();
        get_float80_from_stn(st0, 0);
     }

    if (test_zero) {
        ft0 = ra_alloc_ftemp();
        la_vxor_v(ft0, ft0, ft0);
    } else if (stn != -1) {
        if (option_stack) {
            ft0 = ra_alloc_st(stn);
        } else {
            ft0 = ra_alloc_ftemp();
            get_float80_from_stn(ft0, stn);
        }
    } else {
        IR2_OPND src_opnd = ra_alloc_ftemp();
        ft0 = ra_alloc_ftemp();
        IR2_OPND mem = convert_mem_no_offset(opnd0);
        if (integer) {
            if (ir1_opnd_size(opnd0) == 32) {
                la_fld_s(src_opnd, mem, 0);
            } else {
                IR2_OPND value = ra_alloc_itemp();
                lsassert(ir1_opnd_size(opnd0) == 16);
                la_ld_h(value, mem, 0);
                la_movgr2fr_w(src_opnd, value);
                ra_free_temp(value);
            }
            la_x86ffint_ld_w(ft0, src_opnd);
        } else if (ir1_opnd_size(opnd0) == 32) {
            la_fld_s(src_opnd, mem, 0);
            la_x86fcvt_ld_s(ft0, src_opnd);
        } else {
            la_fld_d(src_opnd, mem, 0);
            la_x86fcvt_ld_d(ft0, src_opnd);
        }
        ra_free_temp(src_opnd);
    }

    IR2_OPND dest = ra_alloc_ftemp();

    IR2_OPND fpus_eflags = ra_alloc_itemp();
    IR2_OPND native_path = ra_alloc_label();
    IR2_OPND compared = ra_alloc_label();
    IR2_OPND done = ra_alloc_label();
    IR2_OPND cw = ra_alloc_itemp();
    if (!option_hard_float80) {
        load_x87_control(cw);
        la_andi(cw, cw, 1 << X87_SR_OFF_DE);
        la_bne(cw, zero_ir2_opnd, native_path);
        gen_float80_unmasked(pir1, dest, st0, ft0,
                            is_quiet ? LATX_FP80_UCOM : LATX_FP80_COM);
        load_x87_status(cw);
        la_andi(cw, cw, 1 << X87_SR_OFF_DE);
        la_bne(cw, zero_ir2_opnd, done);
        la_b(compared);
        la_label(native_path);
    }
    if (is_quiet) {
        la_x86fucom_ld(dest, st0, ft0);
    } else {
        la_x86fcom_ld(dest, st0, ft0);
    }

    la_label(compared);
    reconcile_float80_denormal(dest, true);
    if (option_hard_float80) {
        IR2_OPND current = ra_alloc_itemp();
        IR2_OPND masked = ra_alloc_label();

        la_update_sw_by_fcsr(fpus_eflags);
        gen_hard_float80_check_exceptions(fpus_eflags, done);
        /* Leave condition codes and TOP unchanged on an unmasked fault. */
        la_movfcsr2gr(current, fcsr_ir2_opnd);
        la_bstrpick_w(current, current, FCSR_OFF_CAUSE_D, FCSR_OFF_CAUSE_V);
        load_x87_control(cw);
        la_andn(current, current, cw);
        la_beq(current, zero_ir2_opnd, masked);
        li_d(current, (1 << X87_SR_OFF_B) | (1 << X87_SR_OFF_ES));
        la_or(fpus_eflags, fpus_eflags, current);
        store_x87_status(fpus_eflags);
        la_b(done);
        la_label(masked);
        ra_free_temp(current);
    }
    if (is_eflags) {
        la_x86mfflag(fpus_eflags, 0x3f);
    } else {
        load_x87_status(fpus_eflags);
    }

    IR2_OPND temp0 = ra_alloc_itemp();
    IR2_OPND temp1 = ra_alloc_itemp();
    IR2_OPND temp2 = ra_alloc_itemp();
    la_vpickve2gr_du(temp2, dest, 0);
    /* set C0 */
    la_andi(temp0, temp2, 1);
    la_slli_d(temp0, temp0, C0_CF);
    li_d(temp1, BIT_C_F(C0_CF));
    la_and(fpus_eflags, fpus_eflags, temp1);
    la_or(fpus_eflags, fpus_eflags, temp0);
    /* set C2 */
    la_andi(temp0, temp2, 2);
    la_slli_d(temp0, temp0, C2_PF - 1);
    li_d(temp1, BIT_C_F(C2_PF));
    la_and(fpus_eflags, fpus_eflags, temp1);
    la_or(fpus_eflags, fpus_eflags, temp0);
    /* set C3 */
    la_andi(temp0, temp2, 4);
    la_slli_d(temp0, temp0, C3_ZF - 2);
    li_d(temp1, BIT_C_F(C3_ZF));
    la_and(fpus_eflags, fpus_eflags, temp1);
    la_or(fpus_eflags, fpus_eflags, temp0);

    if (is_eflags) {
        /* FCOMI clears OF/SF/AF as well as replacing ZF/PF/CF. */
        li_d(temp1, ~(uint64_t)(CC_O | CC_S | CC_A));
        la_and(fpus_eflags, fpus_eflags, temp1);
        la_x86mtflag(fpus_eflags, 0x3f);
    } else {
        store_x87_status(fpus_eflags);
    }

    /* Condition-code temporaries are dead before merging exception status. */
    ra_free_temp(cw);
    ra_free_temp(temp2);
    ra_free_temp(temp1);
    ra_free_temp(temp0);
    ra_free_temp(fpus_eflags);
    IR2_OPND sw_opnd = ra_alloc_itemp();
    la_update_sw_by_fcsr(sw_opnd);
    ra_free_temp(sw_opnd);
    if (option_hard_float80) {
        switch (opcode) {
        case dt_X86_INS_FCOMPP:
        case dt_X86_INS_FUCOMPP:
            la_fpu_pop();
            /* fall through */
        case dt_X86_INS_FCOMP:
        case dt_X86_INS_FUCOMP:
        case dt_X86_INS_FCOMIP:
        case dt_X86_INS_FUCOMIP:
        case dt_X86_INS_FICOMP:
            la_fpu_pop();
            break;
        default:
            break;
        }
    }
    la_label(done);
    ra_free_temp(dest);
    if (!option_stack) {
        ra_free_temp(st0);
    }
    if (!option_stack || stn == -1) {
        ra_free_temp(ft0);
    }
}

static bool translate_fcom_softfpu(IR1_INST *pir1)
{
    if (latx_x87_inline() && latx_x87_float80_mask() && (latx_x87_fast(0x1000000))) {
        la_fcom_ST0_FT0(pir1, false, false);
        return true;
    } else {
        int opnd_num = ir1_opnd_num(pir1);
        IR1_OPND *opnd0 = ir1_get_opnd(pir1, 0);
        int opnd_size = ir1_opnd_size(opnd0);
        if (ir1_opnd_is_fpr(opnd0)) {
            int stn = 1;
            if (opnd_num) {
                stn = ir1_opnd_base_reg_num(opnd0);
            }
            gen_softfpu_helper2i((ADDR)helper_fmov_FT0_STN, stn);
            gen_softfpu_helper1((ADDR)helper_fcom_ST0_FT0);
        } else if (ir1_opnd_is_mem(opnd0) && opnd_size == 32) {
            IR2_OPND mem_opnd = convert_mem_no_offset(opnd0);
            gen_softfpu_helper2m_32s((ADDR)helper_flds_FT0, mem_opnd);
            gen_softfpu_helper1((ADDR)helper_fcom_ST0_FT0);
        } else if (ir1_opnd_is_mem(opnd0) && opnd_size == 64) {
            IR2_OPND mem_opnd = convert_mem_no_offset(opnd0);
            gen_softfpu_helper2m_64((ADDR)helper_fldl_FT0, mem_opnd);
            gen_softfpu_helper1((ADDR)helper_fcom_ST0_FT0);
        } else {
            lsassert(0);
            return false;
        }
        return true;
    }
}

static bool translate_fcomi_softfpu(IR1_INST *pir1)
{
    if (latx_x87_inline() && latx_x87_float80_mask() && (latx_x87_fast(0x2000000))) {
        la_fcom_ST0_FT0(pir1, true, false);
        return true;
    } else {
        int index = get_src_index(pir1);
        IR1_OPND *opnd0 = ir1_get_opnd(pir1, index);
        int stn = ir1_opnd_base_reg_num(opnd0);
        gen_softfpu_helper2i((ADDR)helper_fmov_FT0_STN, stn);
        gen_softfpu_helper1((ADDR)helper_fcomi_ST0_FT0);
        return true;
    }
}

static bool translate_fcomip_softfpu(IR1_INST *pir1)
{
    if (latx_x87_inline() && latx_x87_float80_mask() && (latx_x87_fast(0x4000000))) {
        la_fcom_ST0_FT0(pir1, true, false);
        if (!option_hard_float80) {
            la_fpu_pop();
        }
        return true;
    } else {
        int index = get_src_index(pir1);
        IR1_OPND *opnd0 = ir1_get_opnd(pir1, index);
        int stn = ir1_opnd_base_reg_num(opnd0);
        gen_softfpu_helper2i((ADDR)helper_fmov_FT0_STN, stn);
        gen_softfpu_helper1((ADDR)helper_fcomi_ST0_FT0);
        gen_softfpu_helper1((ADDR)helper_fpop);
        return true;
    }
}

static bool translate_fcomp_softfpu(IR1_INST *pir1)
{
    if (latx_x87_inline() && latx_x87_float80_mask() && (latx_x87_fast(0x8000000))) {
        la_fcom_ST0_FT0(pir1, false, false);
        if (!option_hard_float80) {
            la_fpu_pop();
        }
        return true;
    } else {
        int opnd_num = ir1_opnd_num(pir1);
        IR1_OPND *opnd0 = ir1_get_opnd(pir1, 0);
        int opnd_size = ir1_opnd_size(opnd0);
        if (ir1_opnd_is_fpr(opnd0)) {
            int stn = 1;
            if (opnd_num) {
                stn = ir1_opnd_base_reg_num(opnd0);
            }
            gen_softfpu_helper2i((ADDR)helper_fmov_FT0_STN, stn);
            gen_softfpu_helper1((ADDR)helper_fcom_ST0_FT0);
        } else if (ir1_opnd_is_mem(opnd0) && opnd_size == 32) {
            IR2_OPND mem_opnd = convert_mem_no_offset(opnd0);
            gen_softfpu_helper2m_32s((ADDR)helper_flds_FT0, mem_opnd);
            gen_softfpu_helper1((ADDR)helper_fcom_ST0_FT0);
        } else if (ir1_opnd_is_mem(opnd0) && opnd_size == 64) {
            IR2_OPND mem_opnd = convert_mem_no_offset(opnd0);
            gen_softfpu_helper2m_64((ADDR)helper_fldl_FT0, mem_opnd);
            gen_softfpu_helper1((ADDR)helper_fcom_ST0_FT0);
        } else {
            lsassert(0);
            return false;
        }
        gen_softfpu_helper1((ADDR)helper_fpop);
        return true;
    }
}

static bool translate_fcompp_softfpu(IR1_INST *pir1)
{
    if (latx_x87_inline() && latx_x87_float80_mask() && (latx_x87_fast(0x10000000))) {
        la_fcom_ST0_FT0(pir1, false, false);
        if (!option_hard_float80) {
            la_fpu_pop();
            la_fpu_pop();
        }
        return true;
    } else {
        gen_softfpu_helper2i((ADDR)helper_fmov_FT0_STN, 1);
        gen_softfpu_helper1((ADDR)helper_fcom_ST0_FT0);
        gen_softfpu_helper1((ADDR)helper_fpop);
        gen_softfpu_helper1((ADDR)helper_fpop);
        return true;
    }
}

enum { FP80_SIN = 1, FP80_COS = 2, FP80_TAN = 4 };
static void gen_hard_float80_trig(unsigned kind);

static bool translate_fcos_softfpu(IR1_INST *pir1)
{
    if (option_hard_float80) {
        gen_hard_float80_trig(FP80_COS);
        return true;
    }
    gen_softfpu_helper1((ADDR)helper_fcos);
    return true;
}

static bool translate_fdecstp_softfpu(IR1_INST *pir1)
{
    if (latx_x87_inline()) {
        if (option_stack) {
            la_x86dectop();
        } else {
            IR2_OPND top_opnd = ra_alloc_itemp();

            la_ld_w(top_opnd, env_ir2_opnd, lsenv_offset_of_top(lsenv));
            la_addi_d(top_opnd, top_opnd, -1);
            la_bstrpick_d(top_opnd, top_opnd, 2, 0);
            la_st_w(top_opnd, env_ir2_opnd, lsenv_offset_of_top(lsenv));
        }

        /* increments the top-of-stack pointer */
        IR2_OPND value_status = ra_alloc_itemp();
        load_x87_status(value_status); /* status_word */

        /* set C3 C2 C1 C0 flag to 0 */
        la_bstrins_d(value_status, zero_ir2_opnd, 10, 8);
        la_bstrins_d(value_status, zero_ir2_opnd, 14, 14);
        store_x87_status(value_status); /* status_word */
    } else {
        /* optimize */
        gen_softfpu_helper1((ADDR)helper_fdecstp);

    }
    return true;
}

static bool translate_fdiv_softfpu(IR1_INST *pir1)
{
    int opnd_num = ir1_opnd_num(pir1);
    lsassert(opnd_num == 1 || opnd_num == 2);

    IR1_OPND *src = ir1_get_opnd(pir1, 0);
    if (ir1_opnd_is_mem(src)) {
        int opnd_size = ir1_opnd_size(src);
        IR2_OPND mem_opnd = convert_mem_no_offset(src);
        if (latx_x87_inline() &&
            latx_x87_fast(LATX_SOFTFPU_FAST_FDIV)) {
            if (latx_x87_float80_mask()) {
                gen_float80_ST0_MEM(pir1, mem_opnd, opnd_size, false);
            } else {
                gen_float64_ST0_MEM(pir1, mem_opnd, opnd_size, false);
            }
        } else {
            if (opnd_size == 32) {
                gen_softfpu_helper2m_32s((ADDR)helper_flds_FT0, mem_opnd);
            } else {
                gen_softfpu_helper2m_64((ADDR)helper_fldl_FT0, mem_opnd);
            }
            gen_softfpu_helper1((ADDR)helper_fdiv_ST0_FT0);
        }
        return true;
    }

    int stn = ir1_opnd_base_reg_num(src);
    if (latx_x87_inline() &&
        latx_x87_fast(LATX_SOFTFPU_FAST_FDIV)) {
        if (latx_x87_float80_mask()) {
            gen_float80_STN_ST0(pir1, opnd_num, stn);
        } else {
            gen_float64_STN_ST0(pir1, opnd_num, stn);
        }
        return true;
    } else {
        if (opnd_num == 1) {
            gen_softfpu_helper2i((ADDR)helper_fmov_FT0_STN, stn);
            gen_softfpu_helper1((ADDR)helper_fdiv_ST0_FT0);
            return true;
        } else if (opnd_num == 2) {
            gen_softfpu_helper2i((ADDR)helper_fdiv_STN_ST0, stn);
            return true;
        }
    }
    lsassert(0);
    return false;
}

static bool translate_fdivp_softfpu(IR1_INST *pir1)
{
    IR1_OPND *src = ir1_get_opnd(pir1, 0);
	int stn = ir1_opnd_base_reg_num(src);
    if (latx_x87_inline() &&
        latx_x87_fast(LATX_SOFTFPU_FAST_FDIVP)) {
        if (latx_x87_float80_mask()) {
            gen_float80_STN_ST0_pop(pir1, stn);
        } else {
            gen_float64_STN_ST0_pop(pir1, stn);
        }
    } else {
        gen_softfpu_helper2i((ADDR)helper_fdiv_STN_ST0, stn);
        gen_softfpu_helper1((ADDR)helper_fpop);
    }
    return true;
}

static bool translate_fdivr_softfpu(IR1_INST *pir1)
{
    int opnd_num = ir1_opnd_num(pir1);
    lsassert(opnd_num == 1 || opnd_num == 2);

    IR1_OPND *src = ir1_get_opnd(pir1, 0);
    if (ir1_opnd_is_mem(src)) {
        int opnd_size = ir1_opnd_size(src);
        IR2_OPND mem_opnd = convert_mem_no_offset(src);
        if (latx_x87_inline() &&
            latx_x87_fast(LATX_SOFTFPU_FAST_FDIVR)) {
            if (latx_x87_float80_mask()) {
                gen_float80_ST0_MEM(pir1, mem_opnd, opnd_size, false);
            } else {
                gen_float64_ST0_MEM(pir1, mem_opnd, opnd_size, false);
            }
        } else {
            if (opnd_size == 32) {
                gen_softfpu_helper2m_32s((ADDR)helper_flds_FT0, mem_opnd);
            } else {
                gen_softfpu_helper2m_64((ADDR)helper_fldl_FT0, mem_opnd);
            }
            gen_softfpu_helper1((ADDR)helper_fdivr_ST0_FT0);
        }
        return true;
    }

    int stn = ir1_opnd_base_reg_num(src);
    if (latx_x87_inline() &&
        latx_x87_fast(LATX_SOFTFPU_FAST_FDIVR)) {
        if (latx_x87_float80_mask()) {
            gen_float80_STN_ST0(pir1, opnd_num, stn);
        } else {
            gen_float64_STN_ST0(pir1, opnd_num, stn);
        }
        return true;
    } else {
        if (opnd_num == 1) {
            gen_softfpu_helper2i((ADDR)helper_fmov_FT0_STN, stn);
            gen_softfpu_helper1((ADDR)helper_fdivr_ST0_FT0);
            return true;
        } else if (opnd_num == 2) {
            gen_softfpu_helper2i((ADDR)helper_fdivr_STN_ST0, stn);
            return true;
        }
    }
    lsassert(0);
    return false;
}

static bool translate_fdivrp_softfpu(IR1_INST *pir1)
{
    IR1_OPND *src = ir1_get_opnd(pir1, 0);
	int stn = ir1_opnd_base_reg_num(src);
    if (latx_x87_inline() &&
        latx_x87_fast(LATX_SOFTFPU_FAST_FDIVRP)) {
        if (latx_x87_float80_mask()) {
            gen_float80_STN_ST0_pop(pir1, stn);
        } else {
            gen_float64_STN_ST0_pop(pir1, stn);
        }
    } else {
        gen_softfpu_helper2i((ADDR)helper_fdivr_STN_ST0, stn);
        gen_softfpu_helper1((ADDR)helper_fpop);
    }
    return true;
}

static bool translate_ffree_softfpu(IR1_INST *pir1)
{
    if (latx_x87_inline()) {
        IR2_OPND top = ra_alloc_itemp();
        IR2_OPND empty = ra_alloc_itemp();
        int stn = ir1_opnd_base_reg_num(ir1_get_opnd(pir1, 0));

        if (option_stack) {
            la_x86mftop(top);
        } else {
            la_ld_wu(top, env_ir2_opnd, lsenv_offset_of_top(lsenv));
        }
        la_addi_d(top, top, stn);
        la_andi(top, top, 7);
        la_add_d(top, env_ir2_opnd, top);
        li_d(empty, 1);
        la_st_b(empty, top, lsenv_offset_of_tag_word(lsenv));
        ra_free_temp(empty);
        ra_free_temp(top);

    } else {
        IR1_OPND *opnd0 = ir1_get_opnd(pir1, 0);
        int stn = ir1_opnd_base_reg_num(opnd0);

        gen_softfpu_helper2i((ADDR)helper_ffree_STN, stn);

    }
    return true;
}

static bool translate_ffreep_softfpu(IR1_INST *pir1)
{
    if (latx_x87_inline()) {
        translate_ffree_softfpu(pir1);
        la_fpu_pop();
    } else {
        IR1_OPND *opnd0 = ir1_get_opnd(pir1, 0);
        int stn = ir1_opnd_base_reg_num(opnd0);

        gen_softfpu_helper2i((ADDR)helper_ffree_STN, stn);
        gen_softfpu_helper1((ADDR)helper_fpop);
    }
    return true;
}

static bool translate_fiadd_softfpu(IR1_INST *pir1)
{
    int index = get_src_index(pir1);
    IR1_OPND *opnd0 = ir1_get_opnd(pir1, index);
    int opnd_size = ir1_opnd_size(opnd0);
    IR2_OPND mem_opnd = convert_mem_no_offset(opnd0);

    if (latx_x87_inline() &&
        latx_x87_fast(LATX_SOFTFPU_FAST_FIADD)) {
        if (latx_x87_float80_mask()) {
            gen_float80_ST0_MEM(pir1, mem_opnd, opnd_size, true);
        } else {
            gen_float64_ST0_MEM(pir1, mem_opnd, opnd_size, true);
        }
    } else {
        if (opnd_size == 32) {
            gen_softfpu_helper2m_32s((ADDR)helper_fildl_FT0, mem_opnd);
        } else if (opnd_size == 16) {
            gen_softfpu_helper2m_16s((ADDR)helper_fildl_FT0, mem_opnd);
        } else {
            lsassert(0);
        }
        gen_softfpu_helper1((ADDR)helper_fadd_ST0_FT0);
    }
    return true;
}

static bool translate_ficom_softfpu(IR1_INST *pir1)
{
    if (option_hard_float80) {
        la_fcom_ST0_FT0(pir1, false, false);
        return true;
    }
    IR1_OPND *opnd0 = ir1_get_opnd(pir1, 0);
    int opnd_size = ir1_opnd_size(opnd0);
    IR2_OPND mem_opnd = convert_mem_no_offset(opnd0);

    if (opnd_size == 32) {
        gen_softfpu_helper2m_32s((ADDR)helper_fildl_FT0, mem_opnd);
    } else if (opnd_size == 16) {
        gen_softfpu_helper2m_16s((ADDR)helper_fildl_FT0, mem_opnd);
    } else {
    	lsassert(0);
	}
    gen_softfpu_helper1((ADDR)helper_fcom_ST0_FT0);
    return true;
}

static bool translate_ficomp_softfpu(IR1_INST *pir1)
{
    if (option_hard_float80) {
        la_fcom_ST0_FT0(pir1, false, false);
        return true;
    }
    IR1_OPND *opnd0 = ir1_get_opnd(pir1, 0);
    int opnd_size = ir1_opnd_size(opnd0);
    IR2_OPND mem_opnd = convert_mem_no_offset(opnd0);

    if (opnd_size == 32) {
        gen_softfpu_helper2m_32s((ADDR)helper_fildl_FT0, mem_opnd);
    } else if (opnd_size == 16) {
        gen_softfpu_helper2m_16s((ADDR)helper_fildl_FT0, mem_opnd);
    } else {
    	lsassert(0);
	}
    gen_softfpu_helper1((ADDR)helper_fcom_ST0_FT0);
    gen_softfpu_helper1((ADDR)helper_fpop);
    return true;
}

static bool translate_fidiv_softfpu(IR1_INST *pir1)
{
    int index = get_src_index(pir1);
    IR1_OPND *opnd0 = ir1_get_opnd(pir1, index);
    int opnd_size = ir1_opnd_size(opnd0);
    IR2_OPND mem_opnd = convert_mem_no_offset(opnd0);

    if (latx_x87_inline() &&
        latx_x87_fast(LATX_SOFTFPU_FAST_FIDIV)) {
        if (latx_x87_float80_mask()) {
            gen_float80_ST0_MEM(pir1, mem_opnd, opnd_size, true);
        } else {
            gen_float64_ST0_MEM(pir1, mem_opnd, opnd_size, true);
        }
    } else {
        if (opnd_size == 32) {
            gen_softfpu_helper2m_32s((ADDR)helper_fildl_FT0, mem_opnd);
        } else if (opnd_size == 16) {
            gen_softfpu_helper2m_16s((ADDR)helper_fildl_FT0, mem_opnd);
        } else {
            lsassert(0);
        }
        gen_softfpu_helper1((ADDR)helper_fdiv_ST0_FT0);
	}
    return true;
}

static bool translate_fidivr_softfpu(IR1_INST *pir1)
{
    int index = get_src_index(pir1);
    IR1_OPND *opnd0 = ir1_get_opnd(pir1, index);
    int opnd_size = ir1_opnd_size(opnd0);
    IR2_OPND mem_opnd = convert_mem_no_offset(opnd0);

    if (latx_x87_inline() &&
        latx_x87_fast(LATX_SOFTFPU_FAST_FIDIVR)) {
        if (latx_x87_float80_mask()) {
            gen_float80_ST0_MEM(pir1, mem_opnd, opnd_size, true);
        } else {
            gen_float64_ST0_MEM(pir1, mem_opnd, opnd_size, true);
        }
    } else {
        if (opnd_size == 32) {
            gen_softfpu_helper2m_32s((ADDR)helper_fildl_FT0, mem_opnd);
        } else if (opnd_size == 16) {
            gen_softfpu_helper2m_16s((ADDR)helper_fildl_FT0, mem_opnd);
        } else {
            lsassert(0);
        }
        gen_softfpu_helper1((ADDR)helper_fdivr_ST0_FT0);
	}
    return true;
}

static bool translate_fild_softfpu(IR1_INST *pir1)
{
    int index = get_src_index(pir1);
    IR1_OPND *opnd0 = ir1_get_opnd(pir1, index);
    int opnd_size = ir1_opnd_size(opnd0);
    IR2_OPND mem_opnd = convert_mem_no_offset(opnd0);

    if (latx_x87_inline() &&
        (!latx_x87_float80_mask() || (latx_x87_float80_mask() & 0xc0)) &&
        (!option_stack || (latx_x87_float80_mask() & (opnd_size == 64 ? 0x80 : 0x40)))) {
        IR2_OPND src_opnd = ra_alloc_itemp();
        IR2_OPND src_ftemp = ra_alloc_ftemp();

        IR2_OPND st0_opnd;
        if (option_stack) {
            st0_opnd = ra_alloc_st(0);
        } else {
            st0_opnd = ra_alloc_ftemp();
        }
        IR2_OPND ftemp_opnd = ra_alloc_ftemp();

        IR2_OPND label_exit = ra_alloc_label();
        if (opnd_size == 64) {
            IR2_OPND itemp1 = ra_alloc_itemp();
            IR2_OPND itemp2 = ra_alloc_itemp();
            IR2_OPND label_hard = ra_alloc_label();
            IR2_OPND label_positive = ra_alloc_label();

            la_ld_d(src_opnd, mem_opnd, 0);
            if (latx_x87_float80_mask() & 0x80) {
                la_movgr2fr_d(src_ftemp, src_opnd);
                if (option_stack) {
                    la_fpu_push();
                }
                la_x86ffint_ld_l(st0_opnd, src_ftemp);
            } else {
                la_ori(itemp1, src_opnd, 0);
                la_bge(itemp1, zero_ir2_opnd, label_positive);
                la_sub_d(itemp1, zero_ir2_opnd, src_opnd);

                /* src_opnd >=0 */
                la_label(label_positive);
                la_clz_d(itemp1, itemp1);
                li_d(itemp2, 12);
                la_bge(itemp1, itemp2, label_hard);

                bool local_region = !lsenv->tr_data->softfpu_region_active;
                if (local_region) {
                    gen_softfpu_helper_prologue(pir1);
                }
                gen_softfpu_helper2m_64((ADDR)helper_fildll_ST0, mem_opnd);
                if (local_region) {
                    gen_softfpu_helper_epilogue(pir1);
                }
                la_b(label_exit);

                la_label(label_hard);
                la_movgr2fr_d(src_ftemp, src_opnd);
                la_ffint_d_l(src_ftemp, src_ftemp);
            la_fcvt_ld_d(st0_opnd, src_ftemp);
            la_fcvt_ud_d(ftemp_opnd, src_ftemp);
            la_vextrins_h(st0_opnd, ftemp_opnd, 0x40);
            }

            ra_free_temp(itemp1);
            ra_free_temp(itemp2);

        } else if (opnd_size == 32) {
            la_ld_w(src_opnd, mem_opnd, 0);
            la_movgr2fr_d(src_ftemp, src_opnd);
            if (latx_x87_float80_mask() & 0x40) {
                if (option_stack) {
                    la_fpu_push();
                }
                la_x86ffint_ld_w(st0_opnd, src_ftemp);
            } else {
                la_ffint_d_w(src_ftemp, src_ftemp);
            la_fcvt_ld_d(st0_opnd, src_ftemp);
            la_fcvt_ud_d(ftemp_opnd, src_ftemp);
            la_vextrins_h(st0_opnd, ftemp_opnd, 0x40);
            }
        } else {
            la_ld_h(src_opnd, mem_opnd, 0);
            la_movgr2fr_d(src_ftemp, src_opnd);
            if (latx_x87_float80_mask() & 0x40) {
                if (option_stack) {
                    la_fpu_push();
                }
                la_x86ffint_ld_w(st0_opnd, src_ftemp);
            } else {
                la_ffint_d_w(src_ftemp, src_ftemp);
            la_fcvt_ld_d(st0_opnd, src_ftemp);
            la_fcvt_ud_d(ftemp_opnd, src_ftemp);
            la_vextrins_h(st0_opnd, ftemp_opnd, 0x40);
            }
        }


        if (!option_stack) {
            la_fpu_push();
            save_float80_to_stn(st0_opnd, 0);
        }

        la_label(label_exit);

    } else {
		if (latx_x87_inline())
			gen_softfpu_helper_prologue(pir1);
        if (opnd_size == 64) {
            gen_softfpu_helper2m_64((ADDR)helper_fildll_ST0, mem_opnd);
        } else if (opnd_size == 32) {
            gen_softfpu_helper2m_32s((ADDR)helper_fildl_ST0, mem_opnd);
        } else {
            gen_softfpu_helper2m_16s((ADDR)helper_fildl_ST0, mem_opnd);
        }
		if (latx_x87_inline())
			gen_softfpu_helper_epilogue(pir1);
    }

    return true;
}

static bool translate_fimul_softfpu(IR1_INST *pir1)
{
    int index = get_src_index(pir1);
    IR1_OPND *opnd0 = ir1_get_opnd(pir1, index);
    int opnd_size = ir1_opnd_size(opnd0);
    IR2_OPND mem_opnd = convert_mem_no_offset(opnd0);

    if (latx_x87_inline() &&
        latx_x87_fast(LATX_SOFTFPU_FAST_FIMUL)) {
        if (latx_x87_float80_mask()) {
            gen_float80_ST0_MEM(pir1, mem_opnd, opnd_size, true);
        } else {
            gen_float64_ST0_MEM(pir1, mem_opnd, opnd_size, true);
        }
    } else {
        if (opnd_size == 32) {
            gen_softfpu_helper2m_32s((ADDR)helper_fildl_FT0, mem_opnd);
        } else if (opnd_size == 16) {
            gen_softfpu_helper2m_16s((ADDR)helper_fildl_FT0, mem_opnd);
        } else {
            lsassert(0);
        }
        gen_softfpu_helper1((ADDR)helper_fmul_ST0_FT0);
	}
    return true;
}

static bool translate_fincstp_softfpu(IR1_INST *pir1)
{
    if (latx_x87_inline()) {
        if (option_stack) {
            la_x86inctop();
        } else {
            IR2_OPND top_opnd = ra_alloc_itemp();

            la_ld_w(top_opnd, env_ir2_opnd, lsenv_offset_of_top(lsenv));
            la_addi_d(top_opnd, top_opnd, 1);
            la_bstrpick_d(top_opnd, top_opnd, 2, 0);
            la_st_w(top_opnd, env_ir2_opnd, lsenv_offset_of_top(lsenv));
        }

        /* increments the top-of-stack pointer */
        IR2_OPND value_status = ra_alloc_itemp();
        load_x87_status(value_status); /* status_word */

        /* set C3 C2 C1 C0 flag to 0 */
        la_bstrins_d(value_status, zero_ir2_opnd, 10, 8);
        la_bstrins_d(value_status, zero_ir2_opnd, 14, 14);
        store_x87_status(value_status); /* status_word */
    } else {
        /* optimize */
        gen_softfpu_helper1((ADDR)helper_fincstp);
    }
    return true;
}

#define FLOAT80_EXPONENT_MAX 0x3fff
#define FLOAT64_EXPONENT_MAX 51
#define FLOAT32_EXPONENT_MAX 23

static void gen_hard_float80_fist(IR1_INST *pir1, bool pop, bool truncate)
{
    IR1_OPND *opnd = ir1_get_opnd(pir1, 0);
    int width = ir1_opnd_size(opnd);
    IR2_OPND address = convert_mem_no_offset(opnd);
    IR2_OPND old_fcsr = ra_alloc_itemp();
    IR2_OPND fcsr = ra_alloc_itemp();
    IR2_OPND value = ra_alloc_itemp();
    IR2_OPND tmp = ra_alloc_itemp();
    IR2_OPND converted = ra_alloc_ftemp();
    IR2_OPND invalid = ra_alloc_label();
    IR2_OPND merge_status = ra_alloc_label();
    IR2_OPND store = ra_alloc_label();
    IR2_OPND done = ra_alloc_label();

    lsassert(width == 16 || width == 32 || width == 64);
    la_movfcsr2gr(old_fcsr, fcsr_ir2_opnd);
    if (truncate) {
        li_d(fcsr, FCSR_RM_RZ << FCSR_OFF_RM);
        la_bstrins_w(fcsr, old_fcsr, FCSR_OFF_RM - 1, 0);
        la_bstrins_w(fcsr, old_fcsr, 31, FCSR_OFF_RM + 2);
        la_movgr2fcsr(fcsr_ir2_opnd, fcsr);
    }
    if (width == 64) {
        la_x86ftint_l_ld(converted, ra_alloc_st(0));
        la_movfr2gr_d(value, converted);
    } else {
        la_x86ftint_w_ld(converted, ra_alloc_st(0));
        la_movfr2gr_s(value, converted);
    }
    ra_free_temp(converted);
    la_movfcsr2gr(fcsr, fcsr_ir2_opnd);
    if (truncate) {
        la_bstrpick_w(tmp, old_fcsr, FCSR_OFF_RM + 1, FCSR_OFF_RM);
        la_bstrins_w(fcsr, tmp, FCSR_OFF_RM + 1, FCSR_OFF_RM);
        la_movgr2fcsr(fcsr_ir2_opnd, fcsr);
    }
    la_bstrpick_w(tmp, fcsr, FCSR_OFF_CAUSE_V, FCSR_OFF_CAUSE_V);
    la_bne(tmp, zero_ir2_opnd, invalid);
    if (width == 16) {
        la_ext_w_h(tmp, value);
        la_bne(tmp, value, invalid);
    }
    la_b(merge_status);

    la_label(invalid);
    /* The signed 16-bit range check can detect invalid after a successful
     * host 32-bit conversion. Invalid takes priority over new inexact. */
    la_bstrpick_w(tmp, old_fcsr, FCSR_OFF_FLAGS_I, FCSR_OFF_FLAGS_I);
    la_bstrins_w(fcsr, tmp, FCSR_OFF_FLAGS_I, FCSR_OFF_FLAGS_I);
    la_bstrins_w(fcsr, zero_ir2_opnd, FCSR_OFF_CAUSE_I, FCSR_OFF_CAUSE_I);
    li_d(tmp, 1);
    la_bstrins_w(fcsr, tmp, FCSR_OFF_FLAGS_V, FCSR_OFF_FLAGS_V);
    la_bstrins_w(fcsr, tmp, FCSR_OFF_CAUSE_V, FCSR_OFF_CAUSE_V);
    la_movgr2fcsr(fcsr_ir2_opnd, fcsr);
    li_d(value, (uint64_t)1 << (width - 1));

    la_label(merge_status);
    ra_free_temp(fcsr);
    ra_free_temp(old_fcsr);
    la_update_sw_by_fcsr(tmp);
    IR2_OPND check = ra_alloc_itemp();
    la_movfcsr2gr(check, fcsr_ir2_opnd);
    la_bstrpick_w(check, check, FCSR_OFF_CAUSE_V, FCSR_OFF_CAUSE_V);
    la_beq(check, zero_ir2_opnd, store);
    load_x87_control(check);
    la_andi(check, check, 1 << X87_CR_OFF_IM);
    la_bne(check, zero_ir2_opnd, store);
    li_d(check, (1 << X87_SR_OFF_ES) | (1 << X87_SR_OFF_B));
    la_or(tmp, tmp, check);
    store_x87_status(tmp);
    la_b(done);
    ra_free_temp(check);
    ra_free_temp(tmp);

    la_label(store);
    if (width == 16) {
        la_st_h(value, address, 0);
    } else if (width == 32) {
        la_st_w(value, address, 0);
    } else {
        la_st_d(value, address, 0);
    }
    if (pop) {
        la_fpu_pop();
    }
    la_label(done);
    ra_free_temp(value);
    ra_free_temp(address);
}

static bool translate_fist_softfpu(IR1_INST *pir1)
{
    if (option_hard_float80) {
        gen_hard_float80_fist(pir1, false, false);
        return true;
    }
    IR1_OPND *opnd0 = ir1_get_opnd(pir1, 0);
    int opnd_size = ir1_opnd_size(opnd0);

    if (latx_x87_inline() &&
        latx_x87_fast(LATX_SOFTFPU_FAST_FIST)) {
        IR2_OPND mem_opnd = convert_mem_no_offset(opnd0);

        IR2_OPND itemp = ra_alloc_itemp();
        IR2_OPND itemp2 = ra_alloc_itemp();

        IR2_OPND label_exit = ra_alloc_label();
        IR2_OPND label_softfpu = ra_alloc_label();

        int round_mode_offset = lsenv_offset_of_fp_status(lsenv) +
                                offsetof(float_status, float_rounding_mode);

        la_ld_bu(itemp, env_ir2_opnd, round_mode_offset);
        la_bstrpick_d(itemp2, itemp, 2, 2);
        la_bne(itemp2, zero_ir2_opnd, label_softfpu);

        IR2_OPND st0_opnd = ra_alloc_ftemp();
        IR2_OPND fpr_st0_high_opnd = ra_alloc_ftemp();

        /* Legacy conversions overwrite their input; preserve hardware ST(0). */
        get_float80_from_stn(st0_opnd, 0);
        IR2_OPND fpr_st0_low_opnd = st0_opnd;
        if (!(latx_x87_float80_mask() & 0x10)) {
            la_vextrins_h(fpr_st0_high_opnd, fpr_st0_low_opnd, 0x4);
            la_movfr2gr_d(itemp, fpr_st0_high_opnd);
            la_bstrpick_d(itemp, itemp, 14, 0);
            li_d(itemp2, FLOAT80_EXPONENT_MAX + FLOAT32_EXPONENT_MAX + 1);
            la_bge(itemp, itemp2, label_softfpu);
        }

        if (opnd_size == 16) {
            if (latx_x87_float80_mask() & 0x10) {
                la_x86ftint_w_ld(fpr_st0_high_opnd, st0_opnd);
                la_movfr2gr_s(itemp, fpr_st0_high_opnd);
                IR2_OPND sw_opnd = ra_alloc_itemp();
                la_update_sw_by_fcsr(sw_opnd);
                ra_free_temp(sw_opnd);
            } else {
                la_fcvt_d_ld(st0_opnd, fpr_st0_low_opnd, fpr_st0_high_opnd);
                la_ftint_w_d(st0_opnd, st0_opnd);
                la_movfr2gr_s(itemp, st0_opnd);
            }
            /* A 32-bit conversion does not detect signed 16-bit overflow. */
            la_ext_w_h(itemp2, itemp);
            la_bne(itemp, itemp2, label_softfpu);
            la_st_h(itemp, mem_opnd, 0);

        } else if (opnd_size == 32) {
            if (latx_x87_float80_mask() & 0x10) {
                la_x86ftint_w_ld(fpr_st0_high_opnd, st0_opnd);
                la_movfr2gr_s(itemp, fpr_st0_high_opnd);
				IR2_OPND sw_opnd = ra_alloc_itemp();
				la_update_sw_by_fcsr(sw_opnd);
				ra_free_temp(sw_opnd);
            } else {
                la_fcvt_d_ld(st0_opnd, fpr_st0_low_opnd, fpr_st0_high_opnd);
                la_ftint_w_d(st0_opnd, st0_opnd);
                la_movfr2gr_s(itemp, st0_opnd);
            }
            la_st_w(itemp, mem_opnd, 0);

        }
        la_b(label_exit);


        la_label(label_softfpu);
        bool local_region = !lsenv->tr_data->softfpu_region_active;
        if (local_region) {
            gen_softfpu_helper_prologue(pir1);
        }
        if (opnd_size == 16) {
            gen_softfpu_helper1((ADDR)helper_fist_ST0);
        } else if (opnd_size == 32) {
            gen_softfpu_helper1((ADDR)helper_fistl_ST0);
        }

        /* v0 */
        store_ireg_to_ir1(a0_ir2_opnd, opnd0, false);
        if (local_region) {
            gen_softfpu_helper_epilogue(pir1);
        }

        la_label(label_exit);

    } else {
        if (option_softfpu == 1) {
            gen_softfpu_helper_prologue(pir1);
        }
        if (opnd_size == 16) {
            gen_softfpu_helper1((ADDR)helper_fist_ST0);
        } else if (opnd_size == 32) {
            gen_softfpu_helper1((ADDR)helper_fistl_ST0);
        }
        if (option_softfpu == 1) {
            gen_softfpu_helper_epilogue(pir1);
        }

        /* v0 */
        store_ireg_to_ir1(a0_ir2_opnd, opnd0, false);
    }
    return true;
}

static bool translate_fistp_softfpu(IR1_INST *pir1)
{
    if (option_hard_float80) {
        gen_hard_float80_fist(pir1, true, false);
        return true;
    }
    if (latx_x87_inline() &&
        latx_x87_fast(LATX_SOFTFPU_FAST_FISTP)) {
        IR1_OPND *opnd0 = ir1_get_opnd(pir1, 0);
        int opnd_size = ir1_opnd_size(opnd0);

        IR2_OPND mem_opnd = convert_mem_no_offset(opnd0);

        IR2_OPND itemp = ra_alloc_itemp();
        IR2_OPND itemp2 = ra_alloc_itemp();

        IR2_OPND label_exit = ra_alloc_label();
        IR2_OPND label_softfpu = ra_alloc_label();

        int round_mode_offset = lsenv_offset_of_fp_status(lsenv) +
                                offsetof(float_status, float_rounding_mode);

        la_ld_bu(itemp, env_ir2_opnd, round_mode_offset);
        la_bstrpick_d(itemp2, itemp, 2, 2);
        la_bne(itemp2, zero_ir2_opnd, label_softfpu);

        IR2_OPND st0_opnd = ra_alloc_ftemp();
        IR2_OPND fpr_st0_high_opnd = ra_alloc_ftemp();

        get_float80_from_stn(st0_opnd, 0);

        IR2_OPND fpr_st0_low_opnd = st0_opnd;

        if (!(latx_x87_float80_mask() & (opnd_size == 64 ? 0x20 : 0x10))) {
            la_vextrins_h(fpr_st0_high_opnd, fpr_st0_low_opnd, 0x4);
            la_movfr2gr_d(itemp, fpr_st0_high_opnd);
            la_bstrpick_d(itemp, itemp, 14, 0);
        }

        if (opnd_size == 16) {
            if (latx_x87_float80_mask() & 0x10) {
                la_x86ftint_w_ld(fpr_st0_high_opnd, st0_opnd);
                la_movfr2gr_s(itemp, fpr_st0_high_opnd);
            } else {
                li_d(itemp2, FLOAT80_EXPONENT_MAX + FLOAT32_EXPONENT_MAX + 1);
                la_bge(itemp, itemp2, label_softfpu);

                la_fcvt_d_ld(st0_opnd, fpr_st0_low_opnd, fpr_st0_high_opnd);
                la_ftint_w_d(st0_opnd, st0_opnd);
                la_movfr2gr_s(itemp, st0_opnd);
            }
            /* Keep the source and TOP intact for the software fallback. */
            la_ext_w_h(itemp2, itemp);
            la_bne(itemp, itemp2, label_softfpu);
            la_st_h(itemp, mem_opnd, 0);

        } else if (opnd_size == 32) {
            if (latx_x87_float80_mask() & 0x10) {
                la_x86ftint_w_ld(fpr_st0_high_opnd, st0_opnd);
                la_movfr2gr_s(itemp, fpr_st0_high_opnd);
            } else {
                li_d(itemp2, FLOAT80_EXPONENT_MAX + FLOAT32_EXPONENT_MAX + 1);
                la_bge(itemp, itemp2, label_softfpu);

                la_fcvt_d_ld(st0_opnd, fpr_st0_low_opnd, fpr_st0_high_opnd);
                la_ftint_w_d(st0_opnd, st0_opnd);
                la_movfr2gr_s(itemp, st0_opnd);
            }
            la_st_w(itemp, mem_opnd, 0);

        } else if (opnd_size == 64) {
            if (latx_x87_float80_mask() & 0x20) {
                la_x86ftint_l_ld(fpr_st0_high_opnd, st0_opnd);
                la_movfr2gr_d(itemp, fpr_st0_high_opnd);
            } else {
                li_d(itemp2, FLOAT80_EXPONENT_MAX + FLOAT64_EXPONENT_MAX + 1);
                la_bge(itemp, itemp2, label_softfpu);

                la_fcvt_d_ld(st0_opnd, fpr_st0_low_opnd, fpr_st0_high_opnd);
                la_ftint_l_d(st0_opnd, st0_opnd);
                la_movfr2gr_d(itemp, st0_opnd);
            }
            la_st_d(itemp, mem_opnd, 0);
        }

        if (latx_x87_float80_mask() & (opnd_size == 64 ? 0x20 : 0x10)) {
            IR2_OPND sw_opnd = ra_alloc_itemp();
            la_update_sw_by_fcsr(sw_opnd);
            ra_free_temp(sw_opnd);
        }
        la_fpu_pop();
        la_b(label_exit);

        la_label(label_softfpu);
        bool local_region = !lsenv->tr_data->softfpu_region_active;
        if (local_region) {
            gen_softfpu_helper_prologue(pir1);
        }
        if (opnd_size == 16) {
            gen_softfpu_helper1((ADDR)helper_fist_ST0);
        } else if (opnd_size == 32) {
            gen_softfpu_helper1((ADDR)helper_fistl_ST0);
        } else if (opnd_size == 64) {
            gen_softfpu_helper1((ADDR)helper_fistll_ST0);
        }

        /* v0 */
        store_ireg_to_ir1(a0_ir2_opnd, opnd0, false);
        gen_softfpu_helper1((ADDR)helper_fpop);
        if (local_region) {
            gen_softfpu_helper_epilogue(pir1);
        }

        la_label(label_exit);

    } else {
        IR1_OPND *opnd0 = ir1_get_opnd(pir1, 0);
        int opnd_size = ir1_opnd_size(opnd0);

        if (option_softfpu == 1) {
            gen_softfpu_helper_prologue(pir1);
        }
        if (opnd_size == 16) {
            gen_softfpu_helper1((ADDR)helper_fist_ST0);
        } else if (opnd_size == 32) {
            gen_softfpu_helper1((ADDR)helper_fistl_ST0);
        } else if (opnd_size == 64) {
            gen_softfpu_helper1((ADDR)helper_fistll_ST0);
        }

        /* Mode 2 restores R8-R15 after every helper call. */
        if (option_softfpu == 1) {
            restore_gpr();
        }
        store_ireg_to_ir1(a0_ir2_opnd, opnd0, false);

        gen_softfpu_helper1((ADDR)helper_fpop);
        if (option_softfpu == 1) {
            gen_softfpu_helper_epilogue(pir1);
        }
    }
    return true;
}

static bool translate_fisttp_softfpu(IR1_INST *pir1)
{
    if (option_hard_float80) {
        gen_hard_float80_fist(pir1, true, true);
        return true;
    }
    IR1_OPND *opnd0 = ir1_get_opnd(pir1, 0);
    int opnd_size = ir1_opnd_size(opnd0);

    if (option_softfpu == 1) {
        gen_softfpu_helper_prologue(pir1);
    }
    if (opnd_size == 16) {
        gen_softfpu_helper1((ADDR)helper_fistt_ST0);
    } else if (opnd_size == 32) {
        gen_softfpu_helper1((ADDR)helper_fisttl_ST0);
    } else if (opnd_size == 64) {
        gen_softfpu_helper1((ADDR)helper_fisttll_ST0);
    }

    /* Mode 2 restores R8-R15 after every helper call. */
    if (option_softfpu == 1) {
        restore_gpr();
    }
    store_ireg_to_ir1(a0_ir2_opnd, opnd0, false);

    gen_softfpu_helper1((ADDR)helper_fpop);
    if (option_softfpu == 1) {
        gen_softfpu_helper_epilogue(pir1);
    }

    return true;
}

static bool translate_fisub_softfpu(IR1_INST *pir1)
{
    int index = get_src_index(pir1);
    IR1_OPND *opnd0 = ir1_get_opnd(pir1, index);
    int opnd_size = ir1_opnd_size(opnd0);
    IR2_OPND mem_opnd = convert_mem_no_offset(opnd0);

    if (latx_x87_inline() &&
        latx_x87_fast(LATX_SOFTFPU_FAST_FISUB)) {
        if (latx_x87_float80_mask()) {
            gen_float80_ST0_MEM(pir1, mem_opnd, opnd_size, true);
        } else {
            gen_float64_ST0_MEM(pir1, mem_opnd, opnd_size, true);
        }
    } else {
        if (opnd_size == 32) {
            gen_softfpu_helper2m_32s((ADDR)helper_fildl_FT0, mem_opnd);
        } else if (opnd_size == 16) {
            gen_softfpu_helper2m_16s((ADDR)helper_fildl_FT0, mem_opnd);
        } else {
            lsassert(0);
        }
        gen_softfpu_helper1((ADDR)helper_fsub_ST0_FT0);
	}
    return true;
}

static bool translate_fisubr_softfpu(IR1_INST *pir1)
{
    int index = get_src_index(pir1);
    IR1_OPND *opnd0 = ir1_get_opnd(pir1, index);
    int opnd_size = ir1_opnd_size(opnd0);
    IR2_OPND mem_opnd = convert_mem_no_offset(opnd0);

    if (latx_x87_inline() &&
        latx_x87_fast(LATX_SOFTFPU_FAST_FISUBR)) {
        if (latx_x87_float80_mask()) {
            gen_float80_ST0_MEM(pir1, mem_opnd, opnd_size, true);
        } else {
            gen_float64_ST0_MEM(pir1, mem_opnd, opnd_size, true);
        }
    } else {
        if (opnd_size == 32) {
            gen_softfpu_helper2m_32s((ADDR)helper_fildl_FT0, mem_opnd);
        } else if (opnd_size == 16) {
            gen_softfpu_helper2m_16s((ADDR)helper_fildl_FT0, mem_opnd);
        } else {
            lsassert(0);
        }
        gen_softfpu_helper1((ADDR)helper_fsubr_ST0_FT0);
	}
    return true;
}

static bool translate_fld1_softfpu(IR1_INST *pir1)
{
    if (latx_x87_inline() && (!latx_x87_float80_mask() || (latx_x87_float80_mask() & 0x8000))) {
        IR2_OPND st0_opnd = ra_alloc_ftemp();
        IR2_OPND ftemp = ra_alloc_ftemp();
        IR2_OPND itemp = ra_alloc_itemp();

        la_fpu_push();
        li_d(itemp, 0x8000000000000000LL);
        la_movgr2fr_d(st0_opnd, itemp);
        li_wu(itemp, 0x3fff);
        la_movgr2fr_d(ftemp, itemp);
        la_vextrins_h(st0_opnd, ftemp, 0x40);

        if (option_stack && latx_x87_float80_mask() & 0x8000) {
            IR2_OPND st0 = ra_alloc_st(0);

			la_x86fmov_ld(st0, st0_opnd);
        } else {
            save_float80_to_stn(st0_opnd, 0);
        }
    } else {
		if (latx_x87_inline())
			gen_softfpu_helper_prologue(pir1);
        gen_softfpu_helper1((ADDR)helper_fpush);
        gen_softfpu_helper1((ADDR)helper_fld1_ST0);
		if (latx_x87_inline())
			gen_softfpu_helper_epilogue(pir1);
    }
    return true;
}

static void record_load_denormal(IR2_OPND source, int bits)
{
    IR2_OPND raw = ra_alloc_itemp();
    IR2_OPND temp = ra_alloc_itemp();
    IR2_OPND sw = ra_alloc_itemp();
    IR2_OPND done = ra_alloc_label();
    IR2_OPND masked = ra_alloc_label();

    la_movfr2gr_d(raw, source);
    la_bstrpick_d(temp, raw, bits == 32 ? 30 : 62, bits == 32 ? 23 : 52);
    la_bne(temp, zero_ir2_opnd, done);
    la_bstrpick_d(temp, raw, bits == 32 ? 22 : 51, 0);
    la_beq(temp, zero_ir2_opnd, done);
    load_x87_status(sw);
    la_ori(sw, sw, 1 << X87_SR_OFF_DE);
    load_x87_control(temp);
    la_andi(temp, temp, 1 << X87_SR_OFF_DE);
    la_bne(temp, zero_ir2_opnd, masked);
    li_d(temp, (1 << 7) | (1 << 15));
    la_or(sw, sw, temp);
    la_label(masked);
    store_x87_status(sw);
    la_label(done);
    ra_free_temp(sw);
    ra_free_temp(temp);
    ra_free_temp(raw);
}

static bool translate_fld_softfpu(IR1_INST *pir1)
{
    if (latx_x87_inline() && (!latx_x87_float80_mask() || (latx_x87_float80_mask() & 0xcc00))) {
        int index = get_src_index(pir1);
        IR1_OPND *opnd0 = ir1_get_opnd(pir1, index);
        int opnd_size = ir1_opnd_size(opnd0);

        if (option_stack && ir1_opnd_is_mem(opnd0) &&
            ((opnd_size == 32 && !(latx_x87_float80_mask() & 0x400)) ||
             (opnd_size == 64 && !(latx_x87_float80_mask() & 0x800)))) {
            IR2_OPND mem_opnd = convert_mem_no_offset(opnd0);
            gen_softfpu_helper_prologue(pir1);
            if (opnd_size == 32) {
                gen_softfpu_helper2m_32u((ADDR)helper_flds_ST0, mem_opnd);
            } else {
                gen_softfpu_helper2m_64((ADDR)helper_fldl_ST0, mem_opnd);
            }
            gen_softfpu_helper_epilogue(pir1);
            return true;
        }

        IR2_OPND st0_opnd;
        IR2_OPND ftemp = ra_alloc_ftemp();
        if (option_stack) {
            st0_opnd = ra_alloc_st(0);
        } else {
            st0_opnd = ra_alloc_ftemp();
        }

        if (ir1_opnd_is_fpr(opnd0)) {
            if (option_stack) {
                IR2_OPND stn_opnd = ra_alloc_st(ir1_opnd_base_reg_num(opnd0));

                la_x86fneg_ld(ftemp, stn_opnd);
                la_fpu_push();
                la_x86fneg_ld(st0_opnd, ftemp);
            } else {
                get_float80_from_stn(st0_opnd, ir1_opnd_base_reg_num(opnd0));
                la_fpu_push();
                save_float80_to_stn(st0_opnd, 0);
            }
            return true;
        } else {
            IR2_OPND mem_opnd = convert_mem_no_offset(opnd0);
            IR2_OPND src_opnd = ra_alloc_ftemp();

            if (opnd_size == 32) {
                la_fld_s(src_opnd, mem_opnd, 0);
                if (!latx_x87_float80_mask()) {
                    record_load_denormal(src_opnd, 32);
                }

                if (latx_x87_float80_mask() & 0x400) {
                    if (option_stack) {
                        la_fpu_push();
                    }
                    la_x86fcvt_ld_s(st0_opnd, src_opnd);
                } else {
                    la_fcvt_d_s(src_opnd, src_opnd);
                    la_fcvt_ud_d(ftemp, src_opnd);
                    la_fcvt_ld_d(st0_opnd, src_opnd);
                    la_vextrins_h(st0_opnd, ftemp, 0x40);
                }
            } else if (opnd_size == 64) {
                la_fld_d(src_opnd, mem_opnd, 0);
                if (!latx_x87_float80_mask()) {
                    record_load_denormal(src_opnd, 64);
                }
                if (latx_x87_float80_mask() & 0x800) {
                    if (option_stack) {
                        la_fpu_push();
                    }
                    la_x86fcvt_ld_d(st0_opnd, src_opnd);
                } else {
                    la_fcvt_ud_d(ftemp, src_opnd);
                    la_fcvt_ld_d(st0_opnd, src_opnd);
                    la_vextrins_h(st0_opnd, ftemp, 0x40);
                }
            } else if (opnd_size == 80) {
                IR2_OPND high_itemp = ra_alloc_itemp();
                if (option_stack) {
                    la_fld_d(src_opnd, mem_opnd, 0);
                    la_ld_hu(high_itemp, mem_opnd, 8);
                    la_movgr2fr_d(ftemp, high_itemp);
                    la_vextrins_h(src_opnd, ftemp, 0x40);

                    la_fpu_push();
					la_x86fmov_ld(st0_opnd, src_opnd);
                } else {
                    la_fld_d(st0_opnd, mem_opnd, 0);
                    la_ld_hu(high_itemp, mem_opnd, 8);
                    la_movgr2fr_d(ftemp, high_itemp);
                    la_vextrins_h(st0_opnd, ftemp, 0x40);

                }
                ra_free_temp(high_itemp);
            }
        }

        if ((opnd_size == 32 && (latx_x87_float80_mask() & 0x400)) ||
            (opnd_size == 64 && (latx_x87_float80_mask() & 0x800))) {
            IR2_OPND sw_opnd = ra_alloc_itemp();
            la_update_sw_by_fcsr(sw_opnd);
            ra_free_temp(sw_opnd);
        }

        if (!option_stack) {
            la_fpu_push();
            save_float80_to_stn(st0_opnd, 0);
        }

        ra_free_temp(ftemp);
    } else {
        int index = get_src_index(pir1);
        IR1_OPND *opnd0 = ir1_get_opnd(pir1, index);
        int opnd_size = ir1_opnd_size(opnd0);

		if (latx_x87_inline())
			gen_softfpu_helper_prologue(pir1);
        if (ir1_opnd_is_fpr(opnd0)) {
            gen_softfpu_helper1((ADDR)helper_fpush);
            gen_softfpu_helper2i((ADDR)helper_fmov_ST0_STN,
                    (ir1_opnd_base_reg_num(opnd0) + 1) & 7);
            if (latx_x87_inline()) {
                gen_softfpu_helper_epilogue(pir1);
            }
            return true;
        }

        IR2_OPND mem_opnd = convert_mem_no_offset(opnd0);

        if (opnd_size == 32) {
            gen_softfpu_helper2m_32u((ADDR)helper_flds_ST0, mem_opnd);
        } else if (opnd_size == 64) {
            gen_softfpu_helper2m_64((ADDR)helper_fldl_ST0, mem_opnd);
        } else if (opnd_size == 80) {
            gen_softfpu_helper2m_ptr((ADDR)helper_fldt_ST0, mem_opnd);
        }
		if (latx_x87_inline())
			gen_softfpu_helper_epilogue(pir1);
    }
    return true;
}

static bool translate_fldcw_softfpu(IR1_INST *pir1)
{
    IR1_OPND *opnd0 = ir1_get_opnd(pir1, 0);
    IR2_OPND mem_opnd = convert_mem_no_offset(opnd0);
    IR2_OPND new_cw = ra_alloc_itemp();

    la_ld_hu(new_cw, mem_opnd, 0);
    la_st_h(new_cw, env_ir2_opnd, lsenv_offset_of_control_word(lsenv));
    la_update_fp_status(new_cw);
    ra_free_temp(new_cw);
    if (latx_softfpu_sse_sync_enabled()) {
        lsenv->tr_data->sse_rounding_prepared = false;
    }
    return true;
}

static bool translate_fldenv_softfpu(IR1_INST *pir1)
{
    IR1_OPND *opnd0 = ir1_get_opnd(pir1, 0);
    IR2_OPND mem_opnd = convert_mem_no_offset(opnd0);

    int data32 = is_data32(pir1);

    if (latx_x87_inline()) {
        IR2_OPND cw_opnd = ra_alloc_itemp();
        IR2_OPND sw_opnd = ra_alloc_itemp();
        IR2_OPND tag_opnd = ra_alloc_itemp();

        IR2_OPND label_exit = ra_alloc_label();
        IR2_OPND label_restore_fpus = ra_alloc_label();

        if (data32) {
            la_ld_hu(cw_opnd, mem_opnd, 0);
            la_ld_hu(sw_opnd, mem_opnd, 4);
            la_ld_hu(tag_opnd, mem_opnd, 8);
        } else {
            la_ld_hu(cw_opnd, mem_opnd, 0);
            la_ld_hu(sw_opnd, mem_opnd, 2);
            la_ld_hu(tag_opnd, mem_opnd, 4);
        }

        /* restore fpuc */
        la_st_h(cw_opnd, env_ir2_opnd, lsenv_offset_of_control_word(lsenv));
        la_update_fp_status(cw_opnd);

        ra_free_temp(mem_opnd);
        IR2_OPND itemp = ra_alloc_itemp();
        /* restore top */
        la_bstrpick_d(itemp, sw_opnd, 13, 11);
        if (option_stack) {
            IR2_OPND label_exit = ra_alloc_label();
            int i;

            for (i = 0; i < 8; i++) {
                la_x86mttop(i);
                la_beq(itemp, zero_ir2_opnd, label_exit);
                la_addi_w(itemp, itemp, -1);
            }
            la_label(label_exit);

        } else {
            la_st_w(itemp, env_ir2_opnd, lsenv_offset_of_top(lsenv));
        }

        /* restore fpus */
        li_d(itemp, 0x47ff);
        la_and(sw_opnd, sw_opnd, itemp);
        la_bstrpick_d(itemp, sw_opnd, 7, 7);
        la_beq(itemp, zero_ir2_opnd, label_restore_fpus);

        /* set fpus busy*/
        li_d(itemp, 0x8000);
        la_or(sw_opnd, sw_opnd, itemp);

        la_label(label_restore_fpus);
        li_d(itemp, 0x3f);
        la_andn(itemp, itemp, cw_opnd);
        la_and(itemp, sw_opnd, itemp);
        la_beq(itemp, zero_ir2_opnd, label_exit);
        li_d(itemp, 0x8080);
        la_or(sw_opnd, sw_opnd, itemp);

        la_label(label_exit);
        store_x87_status(sw_opnd);
        ra_free_temp(cw_opnd);
        if (latx_x87_float80_mask()) {
            update_fcsr_by_sw(sw_opnd);
        }
        ra_free_temp(sw_opnd);

        IR2_OPND tag_save = ra_alloc_itemp();
        IR2_OPND itemp2 = ra_alloc_itemp();
        li_wu(tag_save, 0);
        li_wu(itemp2, 0x3);

        for (int i = 7; i >= 0; i--) {
            IR2_OPND label_no_empty = ra_alloc_label();
            la_slli_d(tag_save, tag_save, 8);
            la_bstrpick_d(itemp, tag_opnd, 2 * i + 1, 2 * i);
            la_bne(itemp, itemp2, label_no_empty);
            la_ori(tag_save, tag_save, 0x1);

            la_label(label_no_empty);
        }
        la_st_d(tag_save, env_ir2_opnd, lsenv_offset_of_tag_word(lsenv));


        ra_free_temp(tag_opnd);
        ra_free_temp(tag_save);
        ra_free_temp(itemp);
        ra_free_temp(itemp2);

    } else {
        gen_softfpu_helper3i((ADDR)helper_fldenv, mem_opnd, data32);
        la_update_fp_status_from_env();
    }
    if (latx_softfpu_sse_sync_enabled()) {
        lsenv->tr_data->sse_rounding_prepared = false;
    }
    return true;
}

static bool translate_fldl2e_softfpu(IR1_INST *pir1)
{
    if (latx_x87_inline() && (!latx_x87_float80_mask() || (latx_x87_float80_mask() & 0x8000))) {
        IR2_OPND st0_opnd = ra_alloc_ftemp();
        IR2_OPND ftemp = ra_alloc_ftemp();
        IR2_OPND itemp = ra_alloc_itemp();
        IR2_OPND cw_opnd = ra_alloc_itemp();

        IR2_OPND label_default = ra_alloc_label();
        IR2_OPND label_exit = ra_alloc_label();

        la_fpu_push();
        li_wu(itemp, 0x3fff);
        la_movgr2fr_d(ftemp, itemp);
        load_x87_control(cw_opnd);
        la_bstrpick_d(cw_opnd, cw_opnd, 10, 10);

        la_beq(cw_opnd, zero_ir2_opnd, label_default);
        li_d(itemp, 0xb8aa3b295c17f0bbLL);
        la_b(label_exit);

        la_label(label_default);
        li_d(itemp, 0xb8aa3b295c17f0bcLL);

        la_label(label_exit);
        la_movgr2fr_d(st0_opnd, itemp);
        la_vextrins_h(st0_opnd, ftemp, 0x40);
        if (option_stack) {
            IR2_OPND st0 = ra_alloc_st(0);

			la_x86fmov_ld(st0, st0_opnd);
        } else {
            save_float80_to_stn(st0_opnd, 0);
        }

    } else {
		if (latx_x87_inline())
			gen_softfpu_helper_prologue(pir1);
        gen_softfpu_helper1((ADDR)helper_fpush);
        gen_softfpu_helper1((ADDR)helper_fldl2e_ST0);
		if (latx_x87_inline())
			gen_softfpu_helper_epilogue(pir1);

    }
    return true;
}

static bool translate_fldl2t_softfpu(IR1_INST *pir1)
{
    if (latx_x87_inline() && (!latx_x87_float80_mask() || (latx_x87_float80_mask() & 0x8000))) {
        IR2_OPND st0_opnd = ra_alloc_ftemp();
        IR2_OPND ftemp = ra_alloc_ftemp();
        IR2_OPND itemp = ra_alloc_itemp();
        IR2_OPND cw_opnd = ra_alloc_itemp();

        IR2_OPND label_default = ra_alloc_label();
        IR2_OPND label_exit = ra_alloc_label();

        la_fpu_push();
        li_wu(itemp, 0x4000);
        la_movgr2fr_d(ftemp, itemp);
        load_x87_control(cw_opnd);
        la_bstrpick_d(cw_opnd, cw_opnd, 11, 11);

        la_beq(cw_opnd, zero_ir2_opnd, label_default);
        li_d(itemp, 0xd49a784bcd1b8affLL);
        la_b(label_exit);

        la_label(label_default);
        li_d(itemp, 0xd49a784bcd1b8afeLL);

        la_label(label_exit);
        la_movgr2fr_d(st0_opnd, itemp);
        la_vextrins_h(st0_opnd, ftemp, 0x40);
        if (option_stack) {
            IR2_OPND st0 = ra_alloc_st(0);

			la_x86fmov_ld(st0, st0_opnd);
        } else {
            save_float80_to_stn(st0_opnd, 0);
        }
    } else {
		if (latx_x87_inline())
			gen_softfpu_helper_prologue(pir1);
        gen_softfpu_helper1((ADDR)helper_fpush);
        gen_softfpu_helper1((ADDR)helper_fldl2t_ST0);
		if (latx_x87_inline())
			gen_softfpu_helper_epilogue(pir1);

    }
    return true;
}

static bool translate_fldlg2_softfpu(IR1_INST *pir1)
{
    if (latx_x87_inline() && (!latx_x87_float80_mask() || (latx_x87_float80_mask() & 0x8000))) {
        IR2_OPND st0_opnd = ra_alloc_ftemp();
        IR2_OPND ftemp = ra_alloc_ftemp();
        IR2_OPND itemp = ra_alloc_itemp();
        IR2_OPND cw_opnd = ra_alloc_itemp();

        IR2_OPND label_default = ra_alloc_label();
        IR2_OPND label_exit = ra_alloc_label();

        la_fpu_push();
        li_wu(itemp, 0x3ffd);
        la_movgr2fr_d(ftemp, itemp);
        load_x87_control(cw_opnd);
        la_bstrpick_d(cw_opnd, cw_opnd, 10, 10);

        la_beq(cw_opnd, zero_ir2_opnd, label_default);
        li_d(itemp, 0x9a209a84fbcff798LL);
        la_b(label_exit);

        la_label(label_default);
        li_d(itemp, 0x9a209a84fbcff799LL);

        la_label(label_exit);
        la_movgr2fr_d(st0_opnd, itemp);
        la_vextrins_h(st0_opnd, ftemp, 0x40);
        if (option_stack) {
            IR2_OPND st0 = ra_alloc_st(0);

			la_x86fmov_ld(st0, st0_opnd);
        } else {
            save_float80_to_stn(st0_opnd, 0);
        }

    }  else {
		if (latx_x87_inline())
			gen_softfpu_helper_prologue(pir1);
        gen_softfpu_helper1((ADDR)helper_fpush);
        gen_softfpu_helper1((ADDR)helper_fldlg2_ST0);
		if (latx_x87_inline())
			gen_softfpu_helper_epilogue(pir1);

    }
    return true;
}

static bool translate_fldln2_softfpu(IR1_INST *pir1)
{
    if (latx_x87_inline() && (!latx_x87_float80_mask() || (latx_x87_float80_mask() & 0x8000))) {
        IR2_OPND st0_opnd = ra_alloc_ftemp();
        IR2_OPND ftemp = ra_alloc_ftemp();
        IR2_OPND itemp = ra_alloc_itemp();
        IR2_OPND cw_opnd = ra_alloc_itemp();

        IR2_OPND label_default = ra_alloc_label();
        IR2_OPND label_exit = ra_alloc_label();

        la_fpu_push();
        li_wu(itemp, 0x3ffe);
        la_movgr2fr_d(ftemp, itemp);
        load_x87_control(cw_opnd);
        la_bstrpick_d(cw_opnd, cw_opnd, 10, 10);

        la_beq(cw_opnd, zero_ir2_opnd, label_default);
        li_d(itemp, 0xb17217f7d1cf79abLL);
        la_b(label_exit);

        la_label(label_default);
        li_d(itemp, 0xb17217f7d1cf79acLL);

        la_label(label_exit);
        la_movgr2fr_d(st0_opnd, itemp);
        la_vextrins_h(st0_opnd, ftemp, 0x40);
        if (option_stack) {
            IR2_OPND st0 = ra_alloc_st(0);

			la_x86fmov_ld(st0, st0_opnd);
        } else {
            save_float80_to_stn(st0_opnd, 0);
        }

    } else {
		if (latx_x87_inline())
			gen_softfpu_helper_prologue(pir1);
        gen_softfpu_helper1((ADDR)helper_fpush);
        gen_softfpu_helper1((ADDR)helper_fldln2_ST0);
		if (latx_x87_inline())
			gen_softfpu_helper_epilogue(pir1);

    }
    return true;
}

static bool translate_fldpi_softfpu(IR1_INST *pir1)
{
    if (latx_x87_inline() && (!latx_x87_float80_mask() || (latx_x87_float80_mask() & 0x8000))) {
        IR2_OPND st0_opnd = ra_alloc_ftemp();
        IR2_OPND ftemp = ra_alloc_ftemp();
        IR2_OPND itemp = ra_alloc_itemp();
        IR2_OPND cw_opnd = ra_alloc_itemp();

        IR2_OPND label_default = ra_alloc_label();
        IR2_OPND label_exit = ra_alloc_label();

        la_fpu_push();
        li_wu(itemp, 0x4000);
        la_movgr2fr_d(ftemp, itemp);
        load_x87_control(cw_opnd);
        la_bstrpick_d(cw_opnd, cw_opnd, 10, 10);

        la_beq(cw_opnd, zero_ir2_opnd, label_default);
        li_d(itemp, 0xc90fdaa22168c234LL);
        la_b(label_exit);

        la_label(label_default);
        li_d(itemp, 0xc90fdaa22168c235LL);

        la_label(label_exit);
        la_movgr2fr_d(st0_opnd, itemp);
        la_vextrins_h(st0_opnd, ftemp, 0x40);
        if (option_stack) {
            IR2_OPND st0 = ra_alloc_st(0);

            la_x86fmov_ld(st0, st0_opnd);
        } else {
            save_float80_to_stn(st0_opnd, 0);
        }

    } else {
		if (latx_x87_inline())
			gen_softfpu_helper_prologue(pir1);
        gen_softfpu_helper1((ADDR)helper_fpush);
        gen_softfpu_helper1((ADDR)helper_fldpi_ST0);
		if (latx_x87_inline())
			gen_softfpu_helper_epilogue(pir1);

    }
    return true;
}

static bool translate_fldz_softfpu(IR1_INST *pir1)
{
    if (latx_x87_inline() && (!latx_x87_float80_mask() || (latx_x87_float80_mask() & 0x8000))) {
        IR2_OPND st0_opnd = ra_alloc_ftemp();

        la_fpu_push();
        la_vandi_b(st0_opnd, st0_opnd, 0);
        if (option_stack) {
            IR2_OPND st0 = ra_alloc_st(0);

			la_x86fmov_ld(st0, st0_opnd);
        } else {
            save_float80_to_stn(st0_opnd, 0);
        }

    } else {
		if (latx_x87_inline())
			gen_softfpu_helper_prologue(pir1);
        gen_softfpu_helper1((ADDR)helper_fpush);
        gen_softfpu_helper1((ADDR)helper_fldz_ST0);
		if (latx_x87_inline())
			gen_softfpu_helper_epilogue(pir1);

    }
    return true;
}

static bool translate_fmul_softfpu(IR1_INST *pir1)
{
    int opnd_num = ir1_opnd_num(pir1);
    lsassert(opnd_num == 1 || opnd_num == 2);

    IR1_OPND *src = ir1_get_opnd(pir1, 0);
    if (ir1_opnd_is_mem(src)) {
        int opnd_size = ir1_opnd_size(src);
        IR2_OPND mem_opnd = convert_mem_no_offset(src);
        if (latx_x87_inline() &&
            latx_x87_fast(LATX_SOFTFPU_FAST_FMUL)) {
            if (latx_x87_float80_mask()) {
                gen_float80_ST0_MEM(pir1, mem_opnd, opnd_size, false);
            } else {
                gen_float64_ST0_MEM(pir1, mem_opnd, opnd_size, false);
            }
        } else {
            if (opnd_size == 32) {
                gen_softfpu_helper2m_32s((ADDR)helper_flds_FT0, mem_opnd);
            } else {
                gen_softfpu_helper2m_64((ADDR)helper_fldl_FT0, mem_opnd);
            }
            gen_softfpu_helper1((ADDR)helper_fmul_ST0_FT0);
        }
        return true;
    }

    int stn = ir1_opnd_base_reg_num(src);
    if (latx_x87_inline() &&
        latx_x87_fast(LATX_SOFTFPU_FAST_FMUL)) {
        if (latx_x87_float80_mask()) {
            gen_float80_STN_ST0(pir1, opnd_num, stn);
        } else {
            gen_float64_STN_ST0(pir1, opnd_num, stn);
        }
        return true;
    } else {
        if (opnd_num == 1) {
            gen_softfpu_helper2i((ADDR)helper_fmov_FT0_STN, stn);
            gen_softfpu_helper1((ADDR)helper_fmul_ST0_FT0);
            return true;
        } else if (opnd_num == 2) {
            gen_softfpu_helper2i((ADDR)helper_fmul_STN_ST0, stn);
            return true;
        }
    }
    lsassert(0);
    return false;
}

static bool translate_fmulp_softfpu(IR1_INST *pir1)
{
    IR1_OPND *src = ir1_get_opnd(pir1, 0);
	int stn = ir1_opnd_base_reg_num(src);
    if (latx_x87_inline() &&
        latx_x87_fast(LATX_SOFTFPU_FAST_FMULP)) {
        if (latx_x87_float80_mask()) {
            gen_float80_STN_ST0_pop(pir1, stn);
        } else {
            gen_float64_STN_ST0_pop(pir1, stn);
        }
    } else {
        gen_softfpu_helper2i((ADDR)helper_fmul_STN_ST0, stn);
        gen_softfpu_helper1((ADDR)helper_fpop);
    }
    return true;
}

static bool translate_fnclex_softfpu(IR1_INST *pir1)
{
    if (latx_x87_inline()) {
        IR2_OPND sw_value = ra_alloc_itemp();

        load_x87_status(sw_value);
        la_bstrpick_d(sw_value, sw_value, 14, 8);
        la_slli_d(sw_value, sw_value, 8);
        store_x87_status(sw_value);

        if (latx_x87_float80_mask()) {
            IR2_OPND fcsr = ra_alloc_itemp();
            la_movfcsr2gr(fcsr, fcsr_ir2_opnd);
            la_bstrins_w(fcsr, zero_ir2_opnd,
                         FCSR_OFF_FLAGS_D, FCSR_OFF_FLAGS_I);
            la_movgr2fcsr(fcsr_ir2_opnd, fcsr);
            ra_free_temp(fcsr);
        }
        ra_free_temp(sw_value);

    } else {
        gen_softfpu_helper1((ADDR)helper_fclex);
    }
    return true;
}

static bool translate_fninit_softfpu(IR1_INST *pir1)
{
    if (latx_x87_inline()) {
        IR2_OPND temp = ra_alloc_itemp();

        /* clear status and set control*/
        int offset = lsenv_offset_of_status_word(lsenv);
        lsassert(offset <= 0x7ff);

        li_wu(temp, 0x37f0000ULL);
        la_st_w(temp, env_ir2_opnd, offset);
        la_srli_d(temp, temp, 16);
        la_update_fp_status(temp);

        if (latx_x87_float80_mask()) {
            la_movfcsr2gr(temp, fcsr_ir2_opnd);
            la_bstrins_w(temp, zero_ir2_opnd,
                         FCSR_OFF_FLAGS_D, FCSR_OFF_FLAGS_I);
            la_bstrins_w(temp, zero_ir2_opnd,
                         FCSR_OFF_EN_D, FCSR_OFF_EN_I);
            la_movgr2fcsr(fcsr_ir2_opnd, temp);
        }

        /* clear top */
        if (option_stack) {
            la_x86settm();
            la_x86mttop(0);
        } else {
            la_st_w(zero_ir2_opnd, env_ir2_opnd, lsenv_offset_of_top(lsenv));
        }

        /* set fptags */
        offset = lsenv_offset_of_tag_word(lsenv);
        lsassert(offset <= 0x7ff);
        li_d(temp, 0x101010101010101ULL);
        la_st_d(temp, env_ir2_opnd, offset);

        ra_free_temp(temp);
    } else {
        gen_softfpu_helper1((ADDR)helper_fninit);
        la_update_fp_status_from_env();
    }
    if (latx_softfpu_sse_sync_enabled()) {
        lsenv->tr_data->sse_rounding_prepared = false;
    }
    return true;
}

static bool translate_fnstenv_softfpu(IR1_INST *pir1)
{
    IR1_OPND *opnd0 = ir1_get_opnd(pir1, 0);
    IR2_OPND mem_opnd = convert_mem_no_offset(opnd0);

    int data32 = is_data32(pir1);

    if (latx_x87_inline()) {
        IR2_OPND sw_cw_opnd = ra_alloc_itemp();
        IR2_OPND tag_opnd = ra_alloc_itemp();
        IR2_OPND tag_save = ra_alloc_itemp();
        IR2_OPND gpr_stn_low_opnd = ra_alloc_itemp();
        IR2_OPND gpr_stn_high_opnd = ra_alloc_itemp();
        IR2_OPND itemp = ra_alloc_itemp();

        /* update sw_opnd by tag */
        int offset = lsenv_offset_of_status_word(lsenv);
        lsassert(offset <= 0x7ff);
        la_ld_hu(sw_cw_opnd, env_ir2_opnd, offset);
        li_d(itemp, 0xc7ff);
        la_and(sw_cw_opnd, sw_cw_opnd, itemp);

        if (option_stack) {
            la_x86mftop(itemp);
        } else {
            la_ld_wu(itemp, env_ir2_opnd, lsenv_offset_of_top(lsenv));
        }
        la_slli_w(itemp, itemp, 11);
        la_or(sw_cw_opnd, sw_cw_opnd, itemp);
        if (latx_x87_float80_mask()) {
        }
        la_slli_d(sw_cw_opnd, sw_cw_opnd, 16);

        offset = lsenv_offset_of_control_word(lsenv);
        lsassert(offset <= 0x7ff);
        la_ld_hu(itemp, env_ir2_opnd, offset);
        la_bstrins_d(sw_cw_opnd, itemp, 15, 0);

        offset = lsenv_offset_of_tag_word(lsenv);
        lsassert(offset <= 0x7ff);
        la_ld_d(tag_opnd, env_ir2_opnd, offset);

        li_d(tag_save, 0);
        if (option_stack) {
            tr_fpu_disable_top_mode();
        }
        for (int i = 7; i >= 0; i--) {
            IR2_OPND label_exit = ra_alloc_label();
            IR2_OPND label_empty = ra_alloc_label();
            IR2_OPND label_no_zero = ra_alloc_label();
            IR2_OPND label_no_valid = ra_alloc_label();

            la_slli_d(tag_save, tag_save, 2);
            la_bstrpick_d(itemp, tag_opnd, 8 * (i + 1) - 1, 8 * i);
            la_bne(itemp, zero_ir2_opnd, label_empty);

            if (option_stack) {
                IR2_OPND sti_opnd = ra_alloc_st(i);
                IR2_OPND ftemp = ra_alloc_ftemp();

                la_vextrins_h(ftemp, sti_opnd, 0x4);
                la_movfr2gr_d(gpr_stn_high_opnd, ftemp);
                la_bstrpick_d(gpr_stn_high_opnd, gpr_stn_high_opnd, 15, 0);
                la_movfr2gr_d(gpr_stn_low_opnd, sti_opnd);

                ra_free_temp(ftemp);

            } else {
                offset = lsenv_offset_of_fpr(lsenv, i);
                lsassert(offset <= 0x7ff);
                la_ld_d(gpr_stn_low_opnd, env_ir2_opnd, offset);
                la_ld_hu(gpr_stn_high_opnd, env_ir2_opnd, offset + 8);
            }


            la_bne(gpr_stn_high_opnd, zero_ir2_opnd, label_no_zero);
            la_bne(gpr_stn_low_opnd, zero_ir2_opnd, label_no_zero);

            /* zero */
            la_ori(tag_save, tag_save, 1);
            la_b(label_exit);

            la_label(label_no_zero);
            la_beq(gpr_stn_high_opnd, zero_ir2_opnd, label_no_valid);
            li_wu(itemp, 0x7fff);
            la_beq(gpr_stn_high_opnd, itemp, label_no_valid);
            li_d(itemp, 0x8000000000000000ULL);
            la_and(itemp, gpr_stn_low_opnd, itemp);
            la_beq(itemp, zero_ir2_opnd, label_no_valid);
            la_b(label_exit);

            la_label(label_no_valid);
            la_ori(tag_save, tag_save, 2);
            la_b(label_exit);

            la_label(label_empty);
            la_ori(tag_save, tag_save, 3);

            la_label(label_exit);
        }
        if (option_stack) {
            tr_fpu_enable_top_mode();
        }

        if (data32) {
            /* 32 bit */
            la_bstrpick_d(itemp, sw_cw_opnd, 15, 0);
            la_srli_d(sw_cw_opnd, sw_cw_opnd, 16);
            la_bstrins_d(itemp, sw_cw_opnd, 47, 32);
            la_st_d(itemp, mem_opnd, 0);
            la_st_w(tag_save, mem_opnd, 8);
            la_st_d(zero_ir2_opnd, mem_opnd, 12);
            la_st_d(zero_ir2_opnd, mem_opnd, 20);
        } else {
            /* 16 bit */
            la_st_w(sw_cw_opnd, mem_opnd, 0);
            la_st_h(tag_save, mem_opnd, 4);
            la_st_d(zero_ir2_opnd, mem_opnd, 6);
        }
        ra_free_temp(sw_cw_opnd);
        ra_free_temp(tag_opnd);
        ra_free_temp(tag_save);
        ra_free_temp(gpr_stn_low_opnd);
        ra_free_temp(gpr_stn_high_opnd);
        ra_free_temp(itemp);
        ra_free_temp(mem_opnd);

    } else {
        gen_softfpu_helper3i((ADDR)helper_fstenv, mem_opnd, data32);
    }
    return true;
}

static bool translate_fnop_softfpu(IR1_INST *pir1)
{
    gen_softfpu_helper1((ADDR)helper_fwait);
    return true;
}

static bool translate_fnsave_softfpu(IR1_INST *pir1)
{
    IR1_OPND *opnd0 = ir1_get_opnd(pir1, 0);

    int data32 = is_data32(pir1);

    if (latx_x87_inline()) {
        translate_fnstenv_softfpu(pir1);

        IR2_OPND mem_opnd = convert_mem_no_offset(opnd0);
        IR2_OPND gpr_stn_high_opnd = ra_alloc_itemp();
        IR2_OPND gpr_stn_low_opnd = ra_alloc_itemp();
        IR2_OPND value = ra_alloc_ftemp();

        /* The image contains logical ST(0)..ST(7), relative to TOP. */
        int ptr = 14 << data32;
        for (int i = 0; i <= 7; i++) {
            if (option_stack) {
                get_float80_from_stn(value, i);
                la_movfr2gr_d(gpr_stn_low_opnd, value);
                la_vpickve2gr_du(gpr_stn_high_opnd, value, 1);
            } else {
                IR2_OPND stn_opnd_addr = get_stn_opnd_addr(i);
                la_ld_d(gpr_stn_low_opnd, stn_opnd_addr, 0);
                la_ld_hu(gpr_stn_high_opnd, stn_opnd_addr, 8);
                ra_free_temp(stn_opnd_addr);
            }

            la_st_d(gpr_stn_low_opnd, mem_opnd, ptr + 10 * i);
            la_st_h(gpr_stn_high_opnd, mem_opnd, ptr + 10 * i + 8);
        }

        ra_free_temp(value);
        ra_free_temp(gpr_stn_low_opnd);
        ra_free_temp(gpr_stn_high_opnd);
        ra_free_temp(mem_opnd);
        translate_fninit_softfpu(pir1);

    } else {
        IR2_OPND mem_opnd = convert_mem_no_offset(opnd0);
        gen_softfpu_helper3i((ADDR)helper_fsave, mem_opnd, data32);
        la_update_fp_status_from_env();
    }
    if (latx_softfpu_sse_sync_enabled()) {
        lsenv->tr_data->sse_rounding_prepared = false;
    }
    return true;
}

static bool translate_fnstcw_softfpu(IR1_INST *pir1)
{
    if (latx_x87_inline()) {
        translate_fnstcw(pir1);
    } else {
        IR1_OPND *opnd0 = ir1_get_opnd(pir1, 0);
        gen_softfpu_helper_prologue(pir1);
        gen_softfpu_helper1((ADDR)helper_fnstcw);
        gen_softfpu_helper_epilogue(pir1);
        /* v0 */
        if (ir1_opnd_is_mem(opnd0)) {
            int mem_imm;
            IR2_OPND mem_opnd = convert_mem(opnd0, &mem_imm);
            la_st_h(a0_ir2_opnd, mem_opnd, mem_imm);
        } else {
            store_ireg_to_ir1(a0_ir2_opnd, opnd0, false);
        }
    }
    return true;
}

static bool translate_fnstsw_softfpu(IR1_INST *pir1)
{
    if (latx_x87_inline()) {
        IR1_OPND *opnd0 = ir1_get_opnd(pir1, 0);

        IR2_OPND sw_opnd = ra_alloc_itemp();
        IR2_OPND top_opnd = ra_alloc_itemp();
        IR2_OPND tmp_opnd = ra_alloc_itemp();

        int status_offset = lsenv_offset_of_status_word(lsenv);
        lsassert(status_offset <= 0x7ff);
        la_ld_h(sw_opnd, env_ir2_opnd, status_offset);

        if (option_stack) {
            la_x86mftop(top_opnd);
        } else {
            la_ld_wu(top_opnd, env_ir2_opnd, lsenv_offset_of_top(lsenv));
        }
        la_slli_w(top_opnd, top_opnd, 11);

        la_lu12i_w(tmp_opnd, 0xc);
        la_ori(tmp_opnd, tmp_opnd, 0x7ff);
        la_and(sw_opnd, sw_opnd, tmp_opnd);

        la_or(sw_opnd, sw_opnd, top_opnd);

        if (ir1_opnd_is_mem(opnd0)) {
            int mem_imm;
            IR2_OPND mem_opnd = convert_mem(opnd0, &mem_imm);
            la_st_h(sw_opnd, mem_opnd, mem_imm);
        } else {
            store_ireg_to_ir1(sw_opnd, opnd0, false);
        }

        if (latx_x87_float80_mask()) {
        }
        ra_free_temp(sw_opnd);

    } else {
        IR1_OPND *opnd0 = ir1_get_opnd(pir1, 0);
        gen_softfpu_helper_prologue(pir1);
        gen_softfpu_helper1((ADDR)helper_fnstsw);
        gen_softfpu_helper_epilogue(pir1);
        /* v0 */
        if (ir1_opnd_is_mem(opnd0)) {
            int mem_imm;
            IR2_OPND mem_opnd = convert_mem(opnd0, &mem_imm);
            la_st_h(a0_ir2_opnd, mem_opnd, mem_imm);
        } else {
            store_ireg_to_ir1(a0_ir2_opnd, opnd0, false);
        }
    }
    return true;
}

/* Branch for NaN or an unsupported x87 encoding. Infinity is valid. */
static void gen_fp80_branch_unordered(IR2_OPND value, IR2_OPND target)
{
    IR2_OPND exp = ra_alloc_itemp();
    IR2_OPND sig = ra_alloc_itemp();
    IR2_OPND limit = ra_alloc_itemp();
    IR2_OPND done = ra_alloc_label();

    la_vpickve2gr_du(exp, value, 1);
    la_bstrpick_w(exp, exp, 14, 0);
    la_beq(exp, zero_ir2_opnd, done);
    la_movfr2gr_d(sig, value);
    la_bge(sig, zero_ir2_opnd, target);
    li_d(limit, 0x7fff);
    la_bne(exp, limit, done);
    la_slli_d(sig, sig, 1);
    la_bne(sig, zero_ir2_opnd, target);
    la_label(done);
    ra_free_temp(limit);
    ra_free_temp(sig);
    ra_free_temp(exp);
}

/* Pi constants are all between their lower 80-bit neighbor and its
 * successor, and closer to the successor. Choose with the guest RC. */
static void gen_fp80_rounded_pi(IR2_OPND out, IR2_OPND signs,
                               unsigned exp, uint64_t sig)
{
    IR2_OPND cw = ra_alloc_itemp();
    IR2_OPND sign = ra_alloc_itemp();
    IR2_OPND high = ra_alloc_itemp();
    IR2_OPND lower = ra_alloc_label();
    IR2_OPND higher = ra_alloc_label();
    IR2_OPND pack = ra_alloc_label();

    la_bstrpick_w(sign, signs, 1, 1);
    load_x87_control(cw);
    la_bstrpick_w(cw, cw, X87_CR_OFF_RC + 1, X87_CR_OFF_RC);
    la_beq(cw, zero_ir2_opnd, higher);
    li_d(high, 3);
    la_beq(cw, high, lower);
    /* RD with a negative result or RU with a positive result. */
    la_xor(cw, cw, sign);
    la_andi(cw, cw, 1);
    la_bne(cw, zero_ir2_opnd, lower);
    la_label(higher);
    li_d(cw, sig + 1);
    la_b(pack);
    la_label(lower);
    li_d(cw, sig);
    la_label(pack);
    li_d(high, exp);
    la_bstrins_w(high, sign, 15, 15);
    la_vinsgr2vr_d(out, cw, 0);
    la_vinsgr2vr_d(out, high, 1);
    ra_free_temp(high);
    ra_free_temp(sign);
    ra_free_temp(cw);
}

/* Add the requested multiple of pi to the leading value and keep the error
 * of that addition in low. The pi term always has the larger magnitude. */
static void gen_fp80_atan_pi(IR2_OPND value, IR2_OPND low, IR2_OPND pi,
                             IR2_OPND sum, unsigned exp, bool subtract)
{
    gen_fp80_const(pi, exp, UINT64_C(0xc90fdaa22168c235));
    if (subtract) {
        la_x86fneg_ld(value, value);
        la_x86fneg_ld(low, low);
    }
    la_x86fadd_ld(sum, pi, value);
    la_x86fsub_ld(pi, sum, pi);
    la_x86fsub_ld(pi, value, pi);
    la_x86fadd_ld(low, low, pi);
    gen_fp80_const(pi, (exp - 66) | 0x8000, UINT64_C(0xece675d1fc8f8cbb));
    la_x86fadd_ld(low, low, pi);
    la_x86fmov_ld(value, sum);
}

static void gen_hard_float80_fpatan(void)
{
    IR2_OPND st0 = ra_alloc_st(0);
    IR2_OPND st1 = ra_alloc_st(1);
    IR2_OPND x = ra_alloc_ftemp();
    IR2_OPND y = ra_alloc_ftemp();
    IR2_OPND t = ra_alloc_ftemp();
    IR2_OPND term = ra_alloc_ftemp();
    IR2_OPND one = ra_alloc_ftemp();
    IR2_OPND p = ra_alloc_ftemp();
    IR2_OPND sq = ra_alloc_ftemp();
    IR2_OPND low = ra_alloc_ftemp();
    IR2_OPND signs = ra_alloc_itemp();
    IR2_OPND exchanged = ra_alloc_itemp();
    IR2_OPND shifted = ra_alloc_itemp();
    IR2_OPND tmp = ra_alloc_itemp();
    IR2_OPND it = ra_alloc_itemp();
    IR2_OPND special = ra_alloc_label();
    IR2_OPND axes = ra_alloc_label();
    IR2_OPND both_inf = ra_alloc_label();
    IR2_OPND pi = ra_alloc_label();
    IR2_OPND half_pi = ra_alloc_label();
    IR2_OPND quarter_pi = ra_alloc_label();
    IR2_OPND pi_inexact = ra_alloc_label();
    IR2_OPND tiny_ratio = ra_alloc_label();
    IR2_OPND tiny_ie = ra_alloc_label();
    IR2_OPND x_finite = ra_alloc_label();
    IR2_OPND ratio_yx = ra_alloc_label();
    IR2_OPND range = ra_alloc_label();
    IR2_OPND series = ra_alloc_label();
    IR2_OPND undo_shift = ra_alloc_label();
    IR2_OPND undo_exchange = ra_alloc_label();
    IR2_OPND quadrant = ra_alloc_label();
    IR2_OPND apply_sign = ra_alloc_label();
    IR2_OPND restore = ra_alloc_label();
    IR2_OPND commit = ra_alloc_label();

    la_x86fmov_ld(x, st0);
    la_x86fmov_ld(y, st1);
    /* Keep signs independently of the magnitude comparisons. */
    la_vpickve2gr_du(signs, x, 1);
    la_bstrpick_w(signs, signs, 15, 15);
    la_vpickve2gr_du(tmp, y, 1);
    la_bstrpick_w(tmp, tmp, 15, 15);
    la_bstrins_w(signs, tmp, 1, 1);
    ra_free_temp(it);
    gen_fp80_branch_unordered(x, special);
    gen_fp80_branch_unordered(y, special);
    gen_fp80_nearest_extended();
    la_x86fabs_ld(x, x);
    la_x86fabs_ld(y, y);
    la_mov64(exchanged, zero_ir2_opnd);
    la_mov64(shifted, zero_ir2_opnd);

    la_movfr2gr_d(tmp, y);
    la_beq(tmp, zero_ir2_opnd, axes);   /* Y == 0: angle is 0 or pi. */
    la_movfr2gr_d(tmp, x);
    la_beq(tmp, zero_ir2_opnd, half_pi);
    la_vpickve2gr_du(tmp, x, 1);
    la_vpickve2gr_du(exchanged, y, 1);
    li_d(shifted, 0x7fff);
    la_bne(tmp, shifted, x_finite);
    la_beq(exchanged, shifted, both_inf);
    la_b(axes);
    la_label(x_finite);
    la_beq(exchanged, shifted, half_pi);
    la_sub_d(tmp, tmp, exchanged);
    li_d(shifted, 80);
    la_bge(tmp, shifted, tiny_ratio);
    li_d(shifted, -80);
    la_bge(shifted, tmp, half_pi);
    la_x86fucom_ld(term, x, y);
    la_movfr2gr_d(tmp, term);
    la_andi(exchanged, tmp, 1);        /* x < y: compute x/y instead. */
    la_beq(exchanged, zero_ir2_opnd, ratio_yx);
    la_x86fmov_ld(p, x);
    la_x86fmov_ld(x, y);
    la_x86fmov_ld(y, p);
    la_label(ratio_yx);
    /* A common scale leaves the quotient unchanged while keeping the
     * product used to recover its error away from overflow or underflow. */
    IR2_OPND scale_down = ra_alloc_label();
    IR2_OPND scale = ra_alloc_label();
    IR2_OPND divide = ra_alloc_label();
    la_vpickve2gr_du(tmp, x, 1);
    li_d(shifted, 0x7f7f);
    la_blt(shifted, tmp, scale_down);
    li_d(shifted, 256);
    la_bge(tmp, shifted, divide);
    gen_fp80_const(p, 0x407f, FP80_INT_BIT);
    la_b(scale);
    la_label(scale_down);
    gen_fp80_const(p, 0x3f7f, FP80_INT_BIT);
    la_label(scale);
    la_x86fmul_ld(x, x, p);
    la_x86fmul_ld(y, y, p);
    la_label(divide);
    ra_free_temp(tmp);
    la_x86fdiv_ld(t, y, x);
    la_x86fmul_ld(p, t, x);
    gen_fp80_product_error(low, t, x, p);
    la_x86fsub_ld(y, y, p);
    la_x86fsub_ld(y, y, low);
    la_x86fdiv_ld(low, y, x);
    tmp = ra_alloc_itemp();
    la_b(range);
    la_label(axes);
    la_vxor_v(t, t, t);
    la_vxor_v(low, low, low);
    la_andi(tmp, signs, 1);
    la_bne(tmp, zero_ir2_opnd, pi);
    la_b(apply_sign);
    la_label(both_inf);
    la_andi(tmp, signs, 1);
    la_beq(tmp, zero_ir2_opnd, quarter_pi);
    gen_fp80_rounded_pi(t, signs, 0x4000, UINT64_C(0x96cbe3f9990e91a7));
    la_b(pi_inexact);
    la_label(quarter_pi);
    gen_fp80_rounded_pi(t, signs, 0x3ffe, UINT64_C(0xc90fdaa22168c234));
    la_b(pi_inexact);
    la_label(half_pi);
    gen_fp80_rounded_pi(t, signs, 0x3fff, UINT64_C(0xc90fdaa22168c234));
    la_b(pi_inexact);
    la_label(pi);
    gen_fp80_rounded_pi(t, signs, 0x4000, UINT64_C(0xc90fdaa22168c234));
    la_label(pi_inexact);
    gen_hard_float80_raise(1 << X87_SR_OFF_PE, restore);
    la_b(restore);

    la_label(tiny_ratio);
    la_andi(tmp, signs, 1);
    la_bne(tmp, zero_ir2_opnd, pi);
    /* A positive dominant X makes atan(Y/X) indistinguishable from the
     * quotient except at an exact rounding boundary. No square is taken. */
    gen_softfpu_x87_fcsr_enter();
    li_d(tmp, 3);
    update_fcsr_pm(tmp);
    la_x86fdiv_ld(t, st1, st0);
    la_vpickve2gr_du(tmp, x, 1);
    li_d(exchanged, 0x7fff);
    la_beq(tmp, exchanged, restore);
    la_vpickve2gr_du(tmp, t, 1);
    la_bstrpick_w(tmp, tmp, 14, 0);
    la_bne(tmp, zero_ir2_opnd, tiny_ie);
    gen_hard_float80_raise(1 << X87_SR_OFF_UE, tiny_ie);
    la_label(tiny_ie);
    gen_hard_float80_raise(1 << X87_SR_OFF_PE, restore);
    la_b(restore);

    la_label(range);
    gen_fp80_const(one, 0x3fff, FP80_INT_BIT);
    /* Apply the low part of the division through atan'(t). */
    la_x86fmul_ld(sq, t, t);
    la_x86fadd_ld(sq, sq, one);
    la_x86fdiv_ld(low, low, sq);
    gen_fp80_const(term, 0x3ffe, FP80_INT_BIT);
    la_x86fucom_ld(p, term, t);
    la_movfr2gr_d(tmp, p);
    la_andi(shifted, tmp, 1);
    la_beq(shifted, zero_ir2_opnd, series);
    /* atan(t) = pi/4 + atan((t-1)/(t+1)). */
    ra_free_temp(tmp);
    la_x86fsub_ld(x, t, one);
    la_x86fadd_ld(y, t, one);
    la_x86fsub_ld(sq, y, one);
    la_x86fsub_ld(sq, t, sq);
    la_x86fdiv_ld(t, x, y);
    la_x86fmul_ld(p, t, y);
    gen_fp80_product_error(term, t, y, p);
    la_x86fsub_ld(x, x, p);
    la_x86fsub_ld(x, x, term);
    la_x86fmul_ld(p, t, sq);
    la_x86fsub_ld(x, x, p);
    la_x86fdiv_ld(x, x, y);
    la_x86fmul_ld(sq, t, t);
    la_x86fadd_ld(sq, sq, one);
    la_x86fdiv_ld(x, x, sq);
    la_x86fadd_ld(low, low, x);
    tmp = ra_alloc_itemp();

    la_label(series);
    la_vpickve2gr_du(tmp, t, 1);
    la_bstrpick_w(tmp, tmp, 14, 0);
    it = ra_alloc_itemp();
    li_d(it, 0x3fdd);
    la_blt(tmp, it, undo_shift);
    la_x86fmul_ld(sq, t, t);
    la_vxor_v(p, p, p);
    li_d(it, 73);
    li_d(tmp, 1);
    IR2_OPND loop = ra_alloc_label();
    la_label(loop);
    la_movgr2fr_w(term, it);
    la_x86ffint_ld_w(term, term);
    la_x86fdiv_ld(term, one, term);
    la_x86fmul_ld(p, p, sq);
    la_x86fsub_ld(p, term, p);
    la_addi_d(it, it, -2);
    la_blt(tmp, it, loop);
    ra_free_temp(it);
    la_x86fmul_ld(p, p, sq);
    la_x86fmul_ld(p, p, t);
    la_x86fsub_ld(low, low, p);

    la_label(undo_shift);
    la_beq(shifted, zero_ir2_opnd, undo_exchange);
    gen_fp80_atan_pi(t, low, x, y, 0x3ffe, false);
    la_label(undo_exchange);
    la_beq(exchanged, zero_ir2_opnd, quadrant);
    gen_fp80_atan_pi(t, low, x, y, 0x3fff, true);
    la_label(quadrant);
    la_andi(tmp, signs, 1);
    la_beq(tmp, zero_ir2_opnd, apply_sign);
    gen_fp80_atan_pi(t, low, x, y, 0x4000, true);
    la_label(apply_sign);
    la_andi(tmp, signs, 2);
    IR2_OPND round = ra_alloc_label();
    la_beq(tmp, zero_ir2_opnd, round);
    la_x86fneg_ld(t, t);
    la_x86fneg_ld(low, low);
    la_label(round);
    gen_fp80_guest_round_extended();
    la_x86fadd_ld(t, t, low);
    la_label(restore);
    ra_free_temp(tmp);
    ra_free_temp(shifted);
    ra_free_temp(exchanged);
    ra_free_temp(signs);
    gen_softfpu_x87_fcsr_enter();
    la_b(commit);

    la_label(special);
    la_x86fadd_ld(t, x, y);
    la_label(commit);
    IR2_OPND sw = ra_alloc_itemp();
    la_update_sw_by_fcsr(sw);
    ra_free_temp(sw);
    la_x86fmov_ld(st1, t);
    la_fpu_pop();
    ra_free_temp(low);
    ra_free_temp(sq);
    ra_free_temp(p);
    ra_free_temp(one);
    ra_free_temp(term);
    ra_free_temp(t);
    ra_free_temp(y);
    ra_free_temp(x);
}

static bool translate_fpatan_softfpu(IR1_INST *pir1)
{
    if (option_hard_float80) {
        gen_hard_float80_fpatan();
        return true;
    }
    gen_softfpu_helper1((ADDR)helper_fpatan);
    return true;
}

static void gen_hard_float80_fprem(bool nearest)
{
    IR2_OPND st0 = ra_alloc_st(0);
    IR2_OPND st1 = ra_alloc_st(1);
    IR2_OPND a = ra_alloc_ftemp();
    IR2_OPND b = ra_alloc_ftemp();
    IR2_OPND rem = ra_alloc_itemp();
    IR2_OPND divisor = ra_alloc_itemp();
    IR2_OPND q = ra_alloc_itemp();       /* Initially the dividend exponent. */
    IR2_OPND exp = ra_alloc_itemp();
    IR2_OPND sign = ra_alloc_itemp();    /* Bit 16 marks a partial remainder. */
    IR2_OPND tmp = ra_alloc_itemp();
    IR2_OPND count = ra_alloc_itemp();
    IR2_OPND a_normal = ra_alloc_label();
    IR2_OPND b_normal = ra_alloc_label();
    IR2_OPND a_nonfinite = ra_alloc_label();
    IR2_OPND b_nonfinite = ra_alloc_label();
    IR2_OPND nan = ra_alloc_label();
    IR2_OPND invalid = ra_alloc_label();
    IR2_OPND unchanged = ra_alloc_label();
    IR2_OPND divide = ra_alloc_label();
    IR2_OPND first_bit = ra_alloc_label();
    IR2_OPND loop = ra_alloc_label();
    IR2_OPND subtract = ra_alloc_label();
    IR2_OPND next = ra_alloc_label();
    IR2_OPND divided = ra_alloc_label();
    IR2_OPND pack = ra_alloc_label();
    IR2_OPND pack_zero = ra_alloc_label();
    IR2_OPND store = ra_alloc_label();
    IR2_OPND cc = ra_alloc_label();
    IR2_OPND status = ra_alloc_label();
    IR2_OPND done = ra_alloc_label();

    la_x86fmov_ld(a, st0);
    la_x86fmov_ld(b, st1);
    la_movfr2gr_d(rem, a);
    la_movfr2gr_d(divisor, b);
    la_vpickve2gr_du(sign, a, 1);
    la_vpickve2gr_du(exp, b, 1);
    la_bstrpick_w(q, sign, 14, 0);
    la_bstrpick_w(exp, exp, 14, 0);
    la_bstrpick_w(sign, sign, 15, 15);
    la_slli_d(sign, sign, 15);
    li_d(tmp, 0x7fff);
    la_beq(exp, tmp, b_nonfinite);
    la_beq(q, tmp, a_nonfinite);
    la_beq(q, zero_ir2_opnd, a_normal);
    la_bge(rem, zero_ir2_opnd, nan);
    la_label(a_normal);
    la_beq(exp, zero_ir2_opnd, b_normal);
    la_bge(divisor, zero_ir2_opnd, nan);
    la_label(b_normal);
    la_beq(divisor, zero_ir2_opnd, invalid);
    la_beq(rem, zero_ir2_opnd, unchanged);
    IR2_OPND a_ready = ra_alloc_label();
    IR2_OPND b_ready = ra_alloc_label();
    la_bne(q, zero_ir2_opnd, a_ready);
    la_clz_d(tmp, rem);
    la_sll_d(rem, rem, tmp);
    la_sub_d(q, q, tmp);
    la_addi_d(q, q, 1);
    la_label(a_ready);
    la_bne(exp, zero_ir2_opnd, b_ready);
    la_clz_d(tmp, divisor);
    la_sll_d(divisor, divisor, tmp);
    la_sub_d(exp, exp, tmp);
    la_addi_d(exp, exp, 1);
    la_label(b_ready);

    la_sub_d(count, q, exp);
    la_mov64(q, zero_ir2_opnd);
    if (nearest) {
        la_bge(count, zero_ir2_opnd, divide);
        li_d(tmp, -1);
        la_bne(count, tmp, unchanged);
        /* For a gap of -1 the magnitude is below 1. It rounds to 1
         * only above the halfway point, since 0 is even. */
        la_bgeu(divisor, rem, unchanged);
        la_slli_d(divisor, divisor, 1);
        la_sub_d(rem, divisor, rem);
        la_addi_d(exp, exp, -1);
        li_d(tmp, 0x8000);
        la_xor(sign, sign, tmp);
        li_d(q, 1);
        la_b(pack);
    } else {
        la_blt(count, zero_ir2_opnd, unchanged);
    }

    la_label(divide);
    li_d(tmp, 64);
    la_blt(count, tmp, first_bit);
    /* Reduce 32 + (gap mod 32) bits this time. Store the remainder
     * at the exponent of the shifted divisor and report C2 = 1. */
    la_andi(tmp, count, 31);
    la_addi_d(tmp, tmp, 32);
    la_add_d(exp, exp, count);
    la_sub_d(exp, exp, tmp);
    la_mov64(count, tmp);
    li_d(tmp, 0x10000);
    la_or(sign, sign, tmp);

    la_label(first_bit);
    la_bltu(rem, divisor, next);
    la_sub_d(rem, rem, divisor);
    li_d(q, 1);
    la_b(next);
    la_label(loop);
    la_addi_d(count, count, -1);
    la_slli_d(q, q, 1);
    la_slli_d(tmp, rem, 1);
    /* The doubled remainder can have a 65th bit. In that case it
     * is necessarily >= divisor and subtraction fits in 64 bits. */
    la_blt(rem, zero_ir2_opnd, subtract);
    la_mov64(rem, tmp);
    la_bltu(rem, divisor, next);
    la_label(subtract);
    la_sub_d(rem, tmp, divisor);
    la_ori(q, q, 1);
    la_label(next);
    la_bne(count, zero_ir2_opnd, loop);
    la_b(divided);

    la_label(divided);
    if (nearest) {
        la_srli_d(tmp, sign, 16);
        la_bne(tmp, zero_ir2_opnd, pack);
        IR2_OPND round_up = ra_alloc_label();
        la_blt(rem, zero_ir2_opnd, round_up);
        la_slli_d(tmp, rem, 1);
        la_bltu(tmp, divisor, pack);
        la_bltu(divisor, tmp, round_up);
        la_andi(tmp, q, 1);
        la_beq(tmp, zero_ir2_opnd, pack);
        la_label(round_up);
        la_sub_d(rem, divisor, rem);
        la_addi_d(q, q, 1);
        li_d(tmp, 0x8000);
        la_xor(sign, sign, tmp);
    }

    la_label(pack);
    la_beq(rem, zero_ir2_opnd, pack_zero);
    la_clz_d(tmp, rem);
    la_sll_d(rem, rem, tmp);
    la_sub_d(exp, exp, tmp);
    la_blt(zero_ir2_opnd, exp, store);
    la_sub_d(tmp, zero_ir2_opnd, exp);
    la_addi_d(tmp, tmp, 1);
    la_srl_d(rem, rem, tmp);
    la_label(pack_zero);
    la_mov64(exp, zero_ir2_opnd);
    la_label(store);
    la_bstrpick_w(tmp, sign, 15, 0);
    la_or(exp, exp, tmp);
    la_vinsgr2vr_d(a, rem, 0);
    la_vinsgr2vr_d(a, exp, 1);
    la_x86fmov_ld(st0, a);
    la_b(cc);

    la_label(b_nonfinite);
    li_d(tmp, UINT64_C(1) << 63);
    la_bne(divisor, tmp, nan);
    li_d(tmp, 0x7fff);
    la_beq(q, tmp, a_nonfinite);
    la_beq(q, zero_ir2_opnd, unchanged);
    la_bge(rem, zero_ir2_opnd, nan);
    la_b(unchanged);
    la_label(a_nonfinite);
    li_d(tmp, UINT64_C(1) << 63);
    la_beq(rem, tmp, invalid);
    la_label(nan);
    la_x86fadd_ld(a, a, b);
    la_b(status);
    la_label(invalid);
    la_vxor_v(a, a, a);
    la_x86fdiv_ld(a, a, a);
    la_label(status);
    la_x86fmov_ld(st0, a);
    la_label(unchanged);
    la_mov64(sign, zero_ir2_opnd);
    la_mov64(q, zero_ir2_opnd);

    la_label(cc);
    IR2_OPND full = ra_alloc_label();
    load_x87_status(tmp);
    li_d(count, ~UINT64_C(0x4700));
    la_and(tmp, tmp, count);
    la_srli_d(count, sign, 16);
    la_beq(count, zero_ir2_opnd, full);
    la_ori(tmp, tmp, 0x400);
    la_b(done);
    la_label(full);
    la_bstrpick_w(count, q, 2, 2);
    la_bstrins_w(tmp, count, 8, 8);
    la_bstrpick_w(count, q, 1, 1);
    la_bstrins_w(tmp, count, 14, 14);
    la_bstrins_w(tmp, q, 9, 9);
    la_label(done);
    ra_free_temp(count);
    ra_free_temp(sign);
    ra_free_temp(exp);
    ra_free_temp(q);
    ra_free_temp(divisor);
    ra_free_temp(rem);
    store_x87_status(tmp);
    la_update_sw_by_fcsr(tmp);
    ra_free_temp(tmp);
    ra_free_temp(b);
    ra_free_temp(a);
}

static bool translate_fprem1_softfpu(IR1_INST *pir1)
{
    if (option_hard_float80) {
        gen_hard_float80_fprem(true);
        return true;
    }
    gen_softfpu_helper1((ADDR)helper_fprem1);
    return true;
}

static bool translate_fprem_softfpu(IR1_INST *pir1)
{
    if (option_hard_float80) {
        gen_hard_float80_fprem(false);
        return true;
    }
    gen_softfpu_helper1((ADDR)helper_fprem);
    return true;
}

/* Reduce a positive, finite normal operand to [-pi/4, pi/4]. The
 * three limbs carry 192 bits of the significand; reducing with a
 * rounded 80-bit pi/2 loses significant bits for large arguments. */
static void gen_fp80_trig_reduce(IR2_OPND x, IR2_OPND q)
{
    const uint64_t p0 = UINT64_C(0xc90fdaa22168c234);
    const uint64_t p1 = UINT64_C(0xc4c6628b80dc1cd1);
    const uint64_t p2 = UINT64_C(0x948127044533e63a);
    IR2_OPND h = ra_alloc_itemp();
    IR2_OPND m = ra_alloc_itemp();
    IR2_OPND l = ra_alloc_itemp();
    IR2_OPND n = ra_alloc_itemp();
    IR2_OPND t = ra_alloc_itemp();
    IR2_OPND p = ra_alloc_itemp();
    IR2_OPND half = ra_alloc_label();
    IR2_OPND loop = ra_alloc_label();
    IR2_OPND subtract = ra_alloc_label();
    IR2_OPND next = ra_alloc_label();
    IR2_OPND reflect_test = ra_alloc_label();
    IR2_OPND reflect = ra_alloc_label();
    IR2_OPND pack = ra_alloc_label();
    IR2_OPND shift = ra_alloc_label();
    IR2_OPND round = ra_alloc_label();
    IR2_OPND increment = ra_alloc_label();
    IR2_OPND write = ra_alloc_label();
    IR2_OPND zero = ra_alloc_label();
    IR2_OPND done = ra_alloc_label();

    la_mov64(q, zero_ir2_opnd);
    la_vpickve2gr_du(n, x, 1);
    la_bstrpick_w(n, n, 14, 0);
    li_d(p, 0x3fff);
    la_sub_d(n, n, p);
    li_d(p, -1);
    la_blt(n, p, done);                 /* Already below 1/2. */
    la_movfr2gr_d(h, x);
    la_mov64(m, zero_ir2_opnd);
    la_mov64(l, zero_ir2_opnd);
    la_mov64(t, zero_ir2_opnd);
    la_beq(n, p, half);

    la_label(loop);
    la_slli_d(q, q, 1);
    la_bne(t, zero_ir2_opnd, subtract);
    li_d(p, p0);
    la_bltu(h, p, next);
    la_bltu(p, h, subtract);
    li_d(p, p1);
    la_bltu(m, p, next);
    la_bltu(p, m, subtract);
    li_d(p, p2);
    la_bltu(l, p, next);
    la_label(subtract);
    li_d(p, p2);
    la_sltu(t, l, p);
    la_sub_d(l, l, p);
    li_d(p, p1);
    la_add_d(p, p, t);
    la_sltu(t, m, p);
    la_sub_d(m, m, p);
    li_d(p, p0);
    la_add_d(p, p, t);
    la_sub_d(h, h, p);
    la_ori(q, q, 1);
    la_label(next);
    la_beq(n, zero_ir2_opnd, reflect_test);
    la_addi_d(n, n, -1);
    la_srli_d(t, h, 63);
    la_srli_d(p, m, 63);
    la_slli_d(h, h, 1);
    la_or(h, h, p);
    la_srli_d(p, l, 63);
    la_slli_d(m, m, 1);
    la_or(m, m, p);
    la_slli_d(l, l, 1);
    la_b(loop);

    la_label(half);
    la_slli_d(m, h, 63);
    la_srli_d(h, h, 1);
    la_label(reflect_test);
    la_andi(q, q, 3);
    li_d(p, p0 >> 1);
    la_bltu(h, p, pack);
    la_bltu(p, h, reflect);
    li_d(p, (p0 << 63) | (p1 >> 1));
    la_bltu(m, p, pack);
    la_bltu(p, m, reflect);
    li_d(p, (p1 << 63) | (p2 >> 1));
    la_bgeu(p, l, pack);
    la_label(reflect);
    li_d(p, p2);
    la_sltu(t, p, l);
    la_sub_d(l, p, l);
    li_d(p, p1);
    la_sub_d(p, p, t);
    la_sltu(t, p, m);
    la_sub_d(m, p, m);
    li_d(p, p0);
    la_sub_d(p, p, t);
    la_sub_d(h, p, h);
    la_addi_d(q, q, 1);
    la_andi(q, q, 3);
    la_ori(q, q, 4);          /* Negative reduced angle, not a quadrant bit. */

    la_label(pack);
    li_d(n, 0x3fff);
    la_bne(h, zero_ir2_opnd, shift);
    la_addi_d(n, n, -64);
    la_mov64(h, m);
    la_mov64(m, l);
    la_mov64(l, zero_ir2_opnd);
    la_bne(h, zero_ir2_opnd, shift);
    la_addi_d(n, n, -64);
    la_mov64(h, m);
    la_mov64(m, zero_ir2_opnd);
    la_beq(h, zero_ir2_opnd, zero);
    la_label(shift);
    la_clz_d(t, h);
    la_beq(t, zero_ir2_opnd, round);
    la_sub_d(n, n, t);
    la_sll_d(h, h, t);
    la_sub_d(p, zero_ir2_opnd, t);
    la_srl_d(p, m, p);
    la_or(h, h, p);
    la_sll_d(m, m, t);
    la_sub_d(p, zero_ir2_opnd, t);
    la_srl_d(p, l, p);
    la_or(m, m, p);
    la_sll_d(l, l, t);
    la_label(round);
    li_d(t, FP80_INT_BIT);
    la_bltu(m, t, write);
    la_bltu(t, m, increment);
    la_bne(l, zero_ir2_opnd, increment);
    la_andi(t, h, 1);
    la_beq(t, zero_ir2_opnd, write);
    la_label(increment);
    la_addi_d(h, h, 1);
    la_bne(h, zero_ir2_opnd, write);
    li_d(h, FP80_INT_BIT);
    la_addi_d(n, n, 1);
    la_b(write);
    la_label(zero);
    la_mov64(n, zero_ir2_opnd);
    la_label(write);
    la_bstrpick_w(t, q, 2, 2);
    la_bstrins_w(n, t, 15, 15);
    la_vinsgr2vr_d(x, h, 0);
    la_vinsgr2vr_d(x, n, 1);
    la_label(done);
    ra_free_temp(p);
    ra_free_temp(t);
    ra_free_temp(n);
    ra_free_temp(l);
    ra_free_temp(m);
    ra_free_temp(h);
}

static void gen_fp80_trig_series(IR2_OPND p, IR2_OPND square, IR2_OPND one,
                                IR2_OPND divisor, bool cosine)
{
    IR2_OPND n = ra_alloc_itemp();
    IR2_OPND tmp = ra_alloc_itemp();
    IR2_OPND loop = ra_alloc_label();

    la_vxor_v(p, p, p);
    li_d(n, 26 - cosine);
    la_label(loop);
    la_addi_d(tmp, n, 1);
    la_mul_w(tmp, tmp, n);
    la_movgr2fr_w(divisor, tmp);
    la_x86ffint_ld_w(divisor, divisor);
    la_x86fmul_ld(p, square, p);
    la_x86fsub_ld(p, one, p);
    la_x86fdiv_ld(p, p, divisor);
    la_addi_d(n, n, -2);
    la_blt(zero_ir2_opnd, n, loop);
    la_x86fmul_ld(p, square, p);
    la_x86fsub_ld(p, one, p);
    ra_free_temp(tmp);
    ra_free_temp(n);
}

static void gen_hard_float80_trig(unsigned kind)
{
    IR2_OPND st0 = ra_alloc_st(0);
    IR2_OPND x = ra_alloc_ftemp();
    IR2_OPND sin = ra_alloc_ftemp();
    IR2_OPND cos = ra_alloc_ftemp();
    IR2_OPND one = ra_alloc_ftemp();
    IR2_OPND square = ra_alloc_ftemp();
    IR2_OPND divisor = ra_alloc_ftemp();
    IR2_OPND q = ra_alloc_itemp();
    IR2_OPND tmp = ra_alloc_itemp();
    IR2_OPND exp = ra_alloc_itemp();
    IR2_OPND special = ra_alloc_label();
    IR2_OPND inf = ra_alloc_label();
    IR2_OPND bad = ra_alloc_label();
    IR2_OPND out_of_range = ra_alloc_label();
    IR2_OPND tiny = ra_alloc_label();
    IR2_OPND sin_sign = ra_alloc_label();
    IR2_OPND cos_sign = ra_alloc_label();
    IR2_OPND source_sign = ra_alloc_label();
    IR2_OPND evaluated = ra_alloc_label();
    IR2_OPND commit = ra_alloc_label();
    IR2_OPND done = ra_alloc_label();

    la_x86fmov_ld(x, st0);
    gen_fp80_const(one, 0x3fff, FP80_INT_BIT);
    gen_fp80_branch_unordered(x, special);
    la_vpickve2gr_du(exp, x, 1);
    la_bstrpick_w(exp, exp, 14, 0);
    li_d(tmp, 0x7fff);
    la_beq(exp, tmp, inf);
    li_d(tmp, 0x403e);
    la_bge(exp, tmp, out_of_range);
    li_d(tmp, 0x3fdf);
    la_blt(exp, tmp, tiny);
    ra_free_temp(exp);
    ra_free_temp(tmp);

    gen_fp80_nearest_extended();
    la_x86fabs_ld(x, x);
    gen_fp80_trig_reduce(x, q);
    la_x86fmul_ld(square, x, x);
    gen_fp80_trig_series(sin, square, one, divisor, false);
    la_x86fmul_ld(sin, sin, x);
    gen_fp80_trig_series(cos, square, one, divisor, true);
    tmp = ra_alloc_itemp();
    la_andi(tmp, q, 1);
    la_beq(tmp, zero_ir2_opnd, sin_sign);
    la_x86fmov_ld(divisor, sin);
    la_x86fmov_ld(sin, cos);
    la_x86fmov_ld(cos, divisor);
    la_label(sin_sign);
    la_andi(tmp, q, 2);
    la_beq(tmp, zero_ir2_opnd, cos_sign);
    la_x86fneg_ld(sin, sin);
    la_label(cos_sign);
    la_addi_d(tmp, q, 1);
    la_andi(tmp, tmp, 2);
    la_beq(tmp, zero_ir2_opnd, source_sign);
    la_x86fneg_ld(cos, cos);
    la_label(source_sign);
    la_x86fmov_ld(x, st0);
    la_vpickve2gr_du(tmp, x, 1);
    la_bstrpick_w(tmp, tmp, 15, 15);
    la_beq(tmp, zero_ir2_opnd, evaluated);
    la_x86fneg_ld(sin, sin);
    la_label(evaluated);
    ra_free_temp(tmp);
    ra_free_temp(q);
    if (kind == FP80_TAN) {
        la_x86fdiv_ld(sin, sin, cos);
    }
    gen_softfpu_x87_fcsr_enter();
    la_b(commit);

    la_label(tiny);
    la_x86fmov_ld(sin, x);
    la_x86fmov_ld(cos, one);
    tmp = ra_alloc_itemp();
    la_movfr2gr_d(tmp, x);
    la_beq(tmp, zero_ir2_opnd, commit);
    ra_free_temp(tmp);
    gen_hard_float80_raise(1 << X87_SR_OFF_PE, commit);
    la_b(commit);
    la_label(special);
    la_x86fadd_ld(sin, x, x);
    la_b(bad);
    la_label(inf);
    la_x86fsub_ld(sin, x, x);
    la_label(bad);
    la_x86fmov_ld(cos, sin);

    la_label(commit);
    IR2_OPND sw = ra_alloc_itemp();
    la_update_sw_by_fcsr(sw);
    la_bstrins_w(sw, zero_ir2_opnd, 10, 10);
    store_x87_status(sw);
    if (kind == FP80_COS) {
        la_x86fmov_ld(st0, cos);
    } else {
        la_x86fmov_ld(st0, sin);
        if (kind != FP80_SIN) {
            la_fpu_push();
            la_x86fmov_ld(st0, kind == FP80_TAN ? one : cos);
        }
    }
    la_b(done);
    la_label(out_of_range);
    load_x87_status(sw);
    la_ori(sw, sw, 0x400);
    store_x87_status(sw);
    la_label(done);
    ra_free_temp(sw);
    ra_free_temp(divisor);
    ra_free_temp(square);
    ra_free_temp(one);
    ra_free_temp(cos);
    ra_free_temp(sin);
    ra_free_temp(x);
}

static bool translate_fptan_softfpu(IR1_INST *pir1)
{
    if (option_hard_float80) {
        gen_hard_float80_trig(FP80_TAN);
        return true;
    }
    gen_softfpu_helper1((ADDR)helper_fptan);
    return true;
}

/* Raise a status bit for a special case handled by integer instructions,
 * not by an instruction that updates FCSR. The caller chooses whether an
 * unmasked exception prevents the result from being committed. */
static void gen_hard_float80_raise(unsigned exception, IR2_OPND unmasked)
{
    IR2_OPND sw = ra_alloc_itemp();
    IR2_OPND cw = ra_alloc_itemp();
    IR2_OPND masked = ra_alloc_label();

    load_x87_status(sw);
    la_ori(sw, sw, exception);
    load_x87_control(cw);
    la_andi(cw, cw, exception);
    la_bne(cw, zero_ir2_opnd, masked);
    li_d(cw, (1 << X87_SR_OFF_B) | (1 << X87_SR_OFF_ES));
    la_or(sw, sw, cw);
    /* On an exception, write unconditionally instead of allocating a
     * third register to compare against the cached status word. */
    la_st_h(sw, env_ir2_opnd, lsenv_offset_of_status_word(lsenv));
    if (lsenv->tr_data->softfpu_stack_state_cached) {
        la_gr2scr(scr2_ir2_opnd, sw);
    }
    la_b(unmasked);
    la_label(masked);
    la_st_h(sw, env_ir2_opnd, lsenv_offset_of_status_word(lsenv));
    if (lsenv->tr_data->softfpu_stack_state_cached) {
        la_gr2scr(scr2_ir2_opnd, sw);
    }
    ra_free_temp(cw);
    ra_free_temp(sw);
}

static void gen_hard_float80_frndint(void)
{
    IR2_OPND st = ra_alloc_st(0);
    IR2_OPND value = ra_alloc_ftemp();
    IR2_OPND sig = ra_alloc_itemp();
    IR2_OPND high = ra_alloc_itemp();
    IR2_OPND exp = ra_alloc_itemp();
    IR2_OPND tmp = ra_alloc_itemp();
    IR2_OPND normal = ra_alloc_label();
    IR2_OPND special = ra_alloc_label();
    IR2_OPND convert = ra_alloc_label();
    IR2_OPND zero = ra_alloc_label();
    IR2_OPND commit = ra_alloc_label();
    IR2_OPND done = ra_alloc_label();

    la_x86fmov_ld(value, st);
    la_movfr2gr_d(sig, value);
    la_vpickve2gr_du(high, value, 1);
    la_bstrpick_w(high, high, 15, 0);
    la_bstrpick_w(exp, high, 14, 0);
    la_bne(exp, zero_ir2_opnd, normal);
    la_beq(sig, zero_ir2_opnd, done);
    gen_hard_float80_raise(1 << X87_SR_OFF_DE, done);
    la_b(convert);

    la_label(normal);
    li_d(tmp, 0x7fff);
    la_beq(exp, tmp, special);
    la_bge(sig, zero_ir2_opnd, special);  /* Unsupported encoding. */
    li_d(tmp, 0x403e);
    la_bge(exp, tmp, done);              /* Magnitude >= 2^63 is integral. */

    /* +2^63 - 0.5 rounds outside signed int64 with nearest or upward. */
    la_addi_d(tmp, tmp, -1);
    la_bne(high, tmp, convert);
    la_addi_d(tmp, sig, 1);
    la_bne(tmp, zero_ir2_opnd, convert);
    load_x87_control(tmp);
    la_andi(tmp, tmp, 1 << X87_CR_OFF_RC);
    la_bne(tmp, zero_ir2_opnd, convert);
    li_d(sig, UINT64_C(1) << 63);
    li_d(high, 0x403e);
    la_vinsgr2vr_d(value, sig, 0);
    la_vinsgr2vr_d(value, high, 1);
    gen_hard_float80_raise(1 << X87_SR_OFF_PE, commit);
    la_b(commit);

    la_label(special);
    la_x86fadd_ld(value, st, st);         /* Quiet a NaN; preserve infinity. */
    la_movfcsr2gr(tmp, fcsr_ir2_opnd);
    la_bstrpick_w(tmp, tmp, FCSR_OFF_CAUSE_V, FCSR_OFF_CAUSE_V);
    la_beq(tmp, zero_ir2_opnd, commit);
    gen_hard_float80_raise(1 << X87_SR_OFF_IE, done);
    la_b(commit);

    la_label(convert);
    la_x86ftint_l_ld(value, st);
    la_movfr2gr_d(sig, value);
    la_beq(sig, zero_ir2_opnd, zero);
    la_x86ffint_ld_l(value, value);
    ra_free_temp(tmp);
    ra_free_temp(exp);
    /* Integer-to-extended conversion is exact. The preceding conversion's
     * inexact flag remains sticky in FCSR. */
    IR2_OPND sw = ra_alloc_itemp();
    la_update_sw_by_fcsr(sw);
    ra_free_temp(sw);
    la_b(commit);

    la_label(zero);
    la_vxor_v(value, value, value);
    li_d(sig, 0x8000);
    la_and(high, high, sig);
    la_vinsgr2vr_d(value, high, 1);
    sw = ra_alloc_itemp();
    la_update_sw_by_fcsr(sw);
    ra_free_temp(sw);
    la_label(commit);
    la_x86fmov_ld(st, value);
    la_label(done);
    ra_free_temp(high);
    ra_free_temp(sig);
    ra_free_temp(value);
}

static bool translate_frndint_softfpu(IR1_INST *pir1)
{
    if (option_hard_float80) {
        gen_hard_float80_frndint();
        return true;
    }
    /* No native 80-bit round instruction: do not narrow extended values. */
    if (latx_x87_inline() &&
        !latx_x87_float80_mask() &&
        latx_x87_fast(LATX_SOFTFPU_FAST_FRNDINT)) {
        IR2_OPND st0_opnd = ra_alloc_ftemp();

        get_float80_from_stn(st0_opnd, 0);
        la_calcute_float64(pir1, st0_opnd, st0_opnd, false);
        save_float80_to_stn(st0_opnd, 0);

        ra_free_temp(st0_opnd);
    } else {
        gen_softfpu_helper1((ADDR)helper_frndint);
    }
    return true;
}

static bool translate_frstor_softfpu(IR1_INST *pir1)
{
    IR1_OPND *opnd0 = ir1_get_opnd(pir1, 0);

    int data32 = is_data32(pir1);

    if (latx_x87_inline()) {
        translate_fldenv_softfpu(pir1);

        IR2_OPND mem_opnd = convert_mem_no_offset(opnd0);
        IR2_OPND gpr_stn_low_opnd = ra_alloc_itemp();
        IR2_OPND gpr_stn_high_opnd = ra_alloc_itemp();
        IR2_OPND value = ra_alloc_ftemp();

        /* FLDENV restored TOP; write the logical slots in image order. */
        int ptr = 14 << data32;
        for (int i = 0; i <= 7; i++) {
            la_ld_d(gpr_stn_low_opnd, mem_opnd, ptr + 10 * i);
            la_ld_hu(gpr_stn_high_opnd, mem_opnd, ptr + 10 * i + 8);

            if (option_stack) {
                la_vinsgr2vr_d(value, gpr_stn_low_opnd, 0);
                la_vinsgr2vr_d(value, gpr_stn_high_opnd, 1);
                save_float80_to_stn(value, i);
            } else {
                IR2_OPND stn_opnd_addr = get_stn_opnd_addr(i);
                la_st_d(gpr_stn_low_opnd, stn_opnd_addr, 0);
                la_st_h(gpr_stn_high_opnd, stn_opnd_addr, 8);
                ra_free_temp(stn_opnd_addr);
            }
        }
        ra_free_temp(value);
        ra_free_temp(gpr_stn_low_opnd);
        ra_free_temp(gpr_stn_high_opnd);
        ra_free_temp(mem_opnd);

    } else {
        IR2_OPND mem_opnd = convert_mem_no_offset(opnd0);
        gen_softfpu_helper3i((ADDR)helper_frstor, mem_opnd, data32);
        la_update_fp_status_from_env();
    }
    if (latx_softfpu_sse_sync_enabled()) {
        lsenv->tr_data->sse_rounding_prepared = false;
    }
    return true;
}

static void gen_hard_float80_fscale(void)
{
    IR2_OPND st0 = ra_alloc_st(0);
    IR2_OPND st1 = ra_alloc_st(1);
    IR2_OPND value = ra_alloc_ftemp();
    IR2_OPND scale = ra_alloc_ftemp();
    IR2_OPND sig = ra_alloc_itemp();
    IR2_OPND high = ra_alloc_itemp();
    IR2_OPND exp = ra_alloc_itemp();
    IR2_OPND n = ra_alloc_itemp();
    IR2_OPND tmp = ra_alloc_itemp();
    IR2_OPND a_normal = ra_alloc_label();
    IR2_OPND b_normal = ra_alloc_label();
    IR2_OPND b_inf_nan = ra_alloc_label();
    IR2_OPND b_inf = ra_alloc_label();
    IR2_OPND b_neg_inf = ra_alloc_label();
    IR2_OPND special = ra_alloc_label();
    IR2_OPND report = ra_alloc_label();
    IR2_OPND shift = ra_alloc_label();
    IR2_OPND sign = ra_alloc_label();
    IR2_OPND no_scale = ra_alloc_label();
    IR2_OPND scaled = ra_alloc_label();
    IR2_OPND overflow = ra_alloc_label();
    IR2_OPND underflow = ra_alloc_label();
    IR2_OPND tiny = ra_alloc_label();
    IR2_OPND mul = ra_alloc_label();
    IR2_OPND commit = ra_alloc_label();
    IR2_OPND done = ra_alloc_label();

    la_x86fmov_ld(value, st0);
    la_x86fmov_ld(scale, st1);
    la_vpickve2gr_du(high, value, 1);
    la_bstrpick_w(exp, high, 14, 0);
    la_movfr2gr_d(sig, value);
    la_beq(exp, zero_ir2_opnd, a_normal);
    la_bge(sig, zero_ir2_opnd, special);  /* Unsupported encoding. */
    la_label(a_normal);
    la_vpickve2gr_du(n, scale, 1);
    la_bstrpick_w(n, n, 14, 0);
    li_d(tmp, 0x7fff);
    la_beq(n, tmp, b_inf_nan);
    la_beq(exp, tmp, special);           /* Quiet NaN or preserve infinity. */
    la_movfr2gr_d(tmp, scale);
    la_beq(n, zero_ir2_opnd, no_scale);
    la_bge(tmp, zero_ir2_opnd, special);

    li_d(tmp, 0x3fff);
    la_sub_d(n, n, tmp);
    la_blt(n, zero_ir2_opnd, no_scale);
    li_d(tmp, 16);
    la_blt(n, tmp, shift);
    li_d(n, 0x10000);                    /* Beyond the entire 80-bit range. */
    la_b(sign);
    la_label(shift);
    la_xori(n, n, 63);
    la_movfr2gr_d(tmp, scale);
    la_srl_d(n, tmp, n);                  /* Truncate without FP exceptions. */
    la_label(sign);
    la_vpickve2gr_du(tmp, scale, 1);
    la_bstrpick_w(tmp, tmp, 15, 15);
    la_beq(tmp, zero_ir2_opnd, scaled);
    la_sub_d(n, zero_ir2_opnd, n);
    la_b(scaled);

    la_label(no_scale);
    la_vpickve2gr_du(tmp, scale, 1);
    la_bstrpick_w(tmp, tmp, 14, 0);
    la_bne(tmp, zero_ir2_opnd, b_normal);
    la_movfr2gr_d(tmp, scale);
    la_beq(tmp, zero_ir2_opnd, b_normal);
    gen_hard_float80_raise(1 << X87_SR_OFF_DE, done);
    la_label(b_normal);
    la_mov64(n, zero_ir2_opnd);

    la_label(scaled);
    la_beq(sig, zero_ir2_opnd, done);
    IR2_OPND normalized = ra_alloc_label();
    la_bne(exp, zero_ir2_opnd, normalized);
    gen_hard_float80_raise(1 << X87_SR_OFF_DE, done);
    la_clz_d(tmp, sig);
    la_sll_d(sig, sig, tmp);
    la_sub_d(exp, exp, tmp);
    la_addi_d(exp, exp, 1);
    la_label(normalized);
    la_add_d(exp, exp, n);
    la_bstrins_w(high, zero_ir2_opnd, 14, 0);
    la_bstrpick_w(high, high, 15, 0);
    la_bge(zero_ir2_opnd, exp, underflow);
    li_d(tmp, 0x7fff);
    la_bge(exp, tmp, overflow);
    la_or(high, high, exp);
    la_vinsgr2vr_d(value, sig, 0);
    la_vinsgr2vr_d(value, high, 1);
    la_b(commit);

    la_label(overflow);
    li_d(tmp, 0x7ffe);
    la_or(high, high, tmp);
    li_d(n, 0x4000);
    la_b(mul);
    la_label(underflow);
    la_ori(high, high, 1);
    li_d(tmp, -65);
    la_bge(exp, tmp, tiny);
    la_mov64(exp, tmp);
    la_label(tiny);
    li_d(tmp, 0x3ffe);
    la_add_d(n, exp, tmp);
    la_label(mul);
    la_vinsgr2vr_d(value, sig, 0);
    la_vinsgr2vr_d(value, high, 1);
    li_d(tmp, UINT64_C(1) << 63);
    la_vinsgr2vr_d(scale, tmp, 0);
    la_vinsgr2vr_d(scale, n, 1);
    /* FSCALE always keeps 64 significand bits, independently of x87 PC. */
    li_d(tmp, 3);
    update_fcsr_pm(tmp);
    la_x86fmul_ld(value, value, scale);
    load_x87_control(tmp);
    la_bstrpick_w(tmp, tmp, 9, 8);
    update_fcsr_pm(tmp);
    la_b(report);

    la_label(b_inf_nan);
    la_movfr2gr_d(tmp, scale);
    li_d(n, UINT64_C(1) << 63);
    la_beq(tmp, n, b_inf);
    la_b(special);
    la_label(b_inf);
    li_d(tmp, 0x7fff);
    la_vpickve2gr_du(n, scale, 1);
    la_bstrpick_w(n, n, 15, 15);
    la_bne(n, zero_ir2_opnd, b_neg_inf);
    la_vinsgr2vr_d(scale, tmp, 1);        /* Positive infinity factor. */
    la_x86fmul_ld(value, value, scale);
    la_b(report);
    la_label(b_neg_inf);
    la_vxor_v(scale, scale, scale);       /* Positive zero factor. */
    la_x86fmul_ld(value, value, scale);
    la_b(report);
    la_label(special);
    la_x86fadd_ld(value, value, scale);    /* Propagate NaN/invalid encodings. */

    la_label(report);
    ra_free_temp(tmp);
    ra_free_temp(n);
    ra_free_temp(exp);
    ra_free_temp(high);
    ra_free_temp(sig);
    IR2_OPND sw = ra_alloc_itemp();
    la_update_sw_by_fcsr(sw);
    ra_free_temp(sw);
    la_label(commit);
    la_x86fmov_ld(st0, value);
    la_label(done);
    ra_free_temp(scale);
    ra_free_temp(value);
}

static bool translate_fscale_softfpu(IR1_INST *pir1)
{
    if (option_hard_float80) {
        gen_hard_float80_fscale();
        return true;
    }
    /* Binary64 scaling cannot preserve the x87 exponent range or precision. */
    if (latx_x87_inline() &&
        !latx_x87_float80_mask() &&
        latx_x87_fast(LATX_SOFTFPU_FAST_FSCALE)) {
        IR2_OPND st0_opnd = ra_alloc_ftemp();
        IR2_OPND st1_opnd = ra_alloc_ftemp();

        get_float80_from_stn(st0_opnd, 0);
        get_float80_from_stn(st1_opnd, 1);
        la_calcute_float64(pir1, st0_opnd, st1_opnd, true);
        save_float80_to_stn(st0_opnd, 0);

        ra_free_temp(st0_opnd);
        ra_free_temp(st1_opnd);
    } else {
        gen_softfpu_helper1((ADDR)helper_fscale);
    }
    return true;
}

static bool translate_fsetpm_softfpu(IR1_INST *pir1)
{
    return false;
}

static bool translate_fsin_softfpu(IR1_INST *pir1)
{
    if (option_hard_float80) {
        gen_hard_float80_trig(FP80_SIN);
        return true;
    }
    gen_softfpu_helper1((ADDR)helper_fsin);
    if (latx_softfpu_sse_sync_enabled()) {
        lsenv->tr_data->sse_rounding_prepared = false;
    }
    return true;
}

static bool translate_fsincos_softfpu(IR1_INST *pir1)
{
    if (option_hard_float80) {
        gen_hard_float80_trig(FP80_SIN | FP80_COS);
        return true;
    }
    gen_softfpu_helper1((ADDR)helper_fsincos);
    return true;
}

static bool translate_fsqrt_softfpu(IR1_INST *pir1)
{
    if (latx_x87_inline() &&
        latx_x87_fast(LATX_SOFTFPU_FAST_FSQRT)) {
        if (option_stack) {
            IR2_OPND st0_opnd = ra_alloc_st(0);

            /* Keep the hardware-stack path's exception status in x87 SW. */
        gen_float80_arith(pir1, st0_opnd, st0_opnd, false);
        } else {
            IR2_OPND st0_opnd = ra_alloc_ftemp();

            get_float80_from_stn(st0_opnd, 0);
            if (latx_x87_float80_mask()) {
                gen_float80_arith(pir1, st0_opnd, st0_opnd, false);
            } else {
                la_calcute_float64(pir1, st0_opnd, st0_opnd, false);
            }
            save_float80_to_stn(st0_opnd, 0);

            ra_free_temp(st0_opnd);
        }
    } else {
        gen_softfpu_helper1((ADDR)helper_fsqrt);
    }
    return true;
}

static bool translate_fst_softfpu(IR1_INST *pir1)
{
    if (latx_x87_inline() &&
        latx_x87_fast(LATX_SOFTFPU_FAST_FST)) {
        IR1_OPND *opnd0 = ir1_get_opnd(pir1, 0);
        int opnd_size = ir1_opnd_size(opnd0);

        if (ir1_opnd_is_fpr(opnd0)) {
            int opnd0_base_num = ir1_opnd_base_reg_num(opnd0);

            fmov_STN_STM(opnd0_base_num, 0);
        } else {
            IR2_OPND mem_opnd = convert_mem_no_offset(opnd0);

            IR2_OPND st0_opnd;
            IR2_OPND src_opnd = ra_alloc_ftemp();
            IR2_OPND high_opnd = ra_alloc_ftemp();

            if (option_stack) {
                st0_opnd = ra_alloc_st(0);
            } else {
                st0_opnd = ra_alloc_ftemp();
                get_float80_from_stn(src_opnd, 0);
                la_vextrins_h(high_opnd, src_opnd, 0x4);

            }

            if (option_stack) {
                get_float80_from_stn(src_opnd, 0);
                la_vextrins_h(high_opnd, src_opnd, 0x4);
            }

            if (opnd_size == 80) {
                IR2_OPND gpr_high_opnd = ra_alloc_itemp();

                if (option_stack) {
					la_x86fmov_ld(src_opnd, st0_opnd);
                    la_vextrins_h(high_opnd, src_opnd, 0x4);
                }
                la_movfr2gr_d(gpr_high_opnd, high_opnd);
                la_fst_d(src_opnd, mem_opnd, 0);
                la_st_h(gpr_high_opnd, mem_opnd, 8);
                ra_free_temp(src_opnd);
                ra_free_temp(high_opnd);
                ra_free_temp(gpr_high_opnd);
                return true;
            }

            if (opnd_size == 32) {
                if (latx_x87_float80_mask() & 0x100) {
                    if (option_stack) {
                        la_x86fcvt_s_ld(src_opnd, st0_opnd);
                    } else {
                        la_x86fcvt_s_ld(src_opnd, src_opnd);
                    }
					IR2_OPND sw_opnd = ra_alloc_itemp();
					la_update_sw_by_fcsr(sw_opnd);
					ra_free_temp(sw_opnd);
                } else {
                    la_fcvt_d_ld(src_opnd, src_opnd, high_opnd);
                    la_fcvt_s_d(src_opnd, src_opnd);
                }
                la_fst_s(src_opnd, mem_opnd, 0);
            } else if (opnd_size == 64) {
                if (latx_x87_float80_mask() & 0x200) {
                    if (option_stack) {
                        la_x86fcvt_d_ld(src_opnd, st0_opnd);
                    } else {
                        la_x86fcvt_d_ld(src_opnd, src_opnd);
                    }
    IR2_OPND sw_opnd = ra_alloc_itemp();
    la_update_sw_by_fcsr(sw_opnd);
    ra_free_temp(sw_opnd);
                } else {
                    la_fcvt_d_ld(src_opnd, src_opnd, high_opnd);
                }
                la_fst_d(src_opnd, mem_opnd, 0);
            }
        }

    } else {
        IR1_OPND *opnd0 = ir1_get_opnd(pir1, 0);
        int opnd_size = ir1_opnd_size(opnd0);
        int opnd0_base_num = ir1_opnd_base_reg_num(opnd0);

        if (option_softfpu == 1) {
            gen_softfpu_helper_prologue(pir1);
        }
        if (ir1_opnd_is_fpr(opnd0)) {
            gen_softfpu_helper2i((ADDR)helper_fmov_STN_ST0,
                                    opnd0_base_num);
            if (option_softfpu == 1) {
                gen_softfpu_helper_epilogue(pir1);
            }
            return true;
        }

        if (opnd_size == 32) {
            gen_softfpu_helper1((ADDR)helper_fsts_ST0);
        } else if (opnd_size == 64) {
            gen_softfpu_helper1((ADDR)helper_fstl_ST0);
        }
        if (option_softfpu == 1) {
            gen_softfpu_helper_epilogue(pir1);
        }

        /* v0 */
        store_ireg_to_ir1(a0_ir2_opnd, opnd0, false);
    }
    return true;
}

static bool translate_fstp_softfpu(IR1_INST *pir1)
{
    if (latx_x87_inline() &&
        latx_x87_fast(LATX_SOFTFPU_FAST_FST)) {
        translate_fst_softfpu(pir1);
        la_fpu_pop();

    } else {
        IR1_OPND *opnd0 = ir1_get_opnd(pir1, 0);
        int opnd_size = ir1_opnd_size(opnd0);

        if (option_softfpu == 1) {
            gen_softfpu_helper_prologue(pir1);
        }
        if (ir1_opnd_is_fpr(opnd0)) {
            int opnd0_base_num = ir1_opnd_base_reg_num(opnd0);
            gen_softfpu_helper2i((ADDR)helper_fmov_STN_ST0,
                                    opnd0_base_num);
            gen_softfpu_helper1((ADDR)helper_fpop);
            if (option_softfpu == 1) {
                gen_softfpu_helper_epilogue(pir1);
            }
            return true;
        }


        if (opnd_size == 80) {
            IR2_OPND mem_opnd = convert_mem_no_offset(opnd0);
            gen_softfpu_helper2m_ptr((ADDR)helper_fstt_ST0, mem_opnd);
            gen_softfpu_helper1((ADDR)helper_fpop);
            if (option_softfpu == 1) {
                gen_softfpu_helper_epilogue(pir1);
            }
            return true;
        }

        if (opnd_size == 32) {
            gen_softfpu_helper1((ADDR)helper_fsts_ST0);
        } else if (opnd_size == 64) {
            gen_softfpu_helper1((ADDR)helper_fstl_ST0);
        }
        /* Mode 2 restores R8-R15 after every helper call. */
        if (option_softfpu == 1) {
            restore_gpr();
        }
        store_ireg_to_ir1(a0_ir2_opnd, opnd0, false);
        gen_softfpu_helper1((ADDR)helper_fpop);
        if (option_softfpu == 1) {
            gen_softfpu_helper_epilogue(pir1);
        }

    }
    return true;
}

static bool translate_fsub_softfpu(IR1_INST *pir1)
{
    int opnd_num = ir1_opnd_num(pir1);
    lsassert(opnd_num == 1 || opnd_num == 2);

    IR1_OPND *src = ir1_get_opnd(pir1, 0);
    if (ir1_opnd_is_mem(src)) {
        int opnd_size = ir1_opnd_size(src);
        IR2_OPND mem_opnd = convert_mem_no_offset(src);
        if (latx_x87_inline() &&
            latx_x87_fast(LATX_SOFTFPU_FAST_FSUB)) {
            if (latx_x87_float80_mask()) {
                gen_float80_ST0_MEM(pir1, mem_opnd, opnd_size, false);
            } else {
                gen_float64_ST0_MEM(pir1, mem_opnd, opnd_size, false);
            }
        } else {
            if (opnd_size == 32) {
                gen_softfpu_helper2m_32s((ADDR)helper_flds_FT0, mem_opnd);
            } else {
                gen_softfpu_helper2m_64((ADDR)helper_fldl_FT0, mem_opnd);
            }
            gen_softfpu_helper1((ADDR)helper_fsub_ST0_FT0);
        }
        return true;
    }

    int stn = ir1_opnd_base_reg_num(src);
    if (latx_x87_inline() &&
        latx_x87_fast(LATX_SOFTFPU_FAST_FSUB)) {
        if (latx_x87_float80_mask()) {
            gen_float80_STN_ST0(pir1, opnd_num, stn);
        } else {
            gen_float64_STN_ST0(pir1, opnd_num, stn);
        }
        return true;
    } else {
        if (opnd_num == 1) {
            gen_softfpu_helper2i((ADDR)helper_fmov_FT0_STN, stn);
            gen_softfpu_helper1((ADDR)helper_fsub_ST0_FT0);
            return true;
        } else if (opnd_num == 2) {
            gen_softfpu_helper2i((ADDR)helper_fsub_STN_ST0, stn);
            return true;
        }
    }
    lsassert(0);
    return false;
}

static bool translate_fsubp_softfpu(IR1_INST *pir1)
{
    IR1_OPND *src = ir1_get_opnd(pir1, 0);
	int stn = ir1_opnd_base_reg_num(src);
    if (latx_x87_inline() &&
        latx_x87_fast(LATX_SOFTFPU_FAST_FSUBP)) {
        if (latx_x87_float80_mask()) {
            gen_float80_STN_ST0_pop(pir1, stn);
        } else {
            gen_float64_STN_ST0_pop(pir1, stn);
        }
    } else {
        gen_softfpu_helper2i((ADDR)helper_fsub_STN_ST0, stn);
        gen_softfpu_helper1((ADDR)helper_fpop);
    }
    return true;
}

static bool translate_fsubr_softfpu(IR1_INST *pir1)
{
    int opnd_num = ir1_opnd_num(pir1);
    lsassert(opnd_num == 1 || opnd_num == 2);

    IR1_OPND *src = ir1_get_opnd(pir1, 0);
    if (ir1_opnd_is_mem(src)) {
        int opnd_size = ir1_opnd_size(src);
        IR2_OPND mem_opnd = convert_mem_no_offset(src);
        if (latx_x87_inline() &&
            latx_x87_fast(LATX_SOFTFPU_FAST_FSUBR)) {
            if (latx_x87_float80_mask()) {
                gen_float80_ST0_MEM(pir1, mem_opnd, opnd_size, false);
            } else {
                gen_float64_ST0_MEM(pir1, mem_opnd, opnd_size, false);
            }
        } else {
            if (opnd_size == 32) {
                gen_softfpu_helper2m_32s((ADDR)helper_flds_FT0, mem_opnd);
            } else {
                gen_softfpu_helper2m_64((ADDR)helper_fldl_FT0, mem_opnd);
            }
            gen_softfpu_helper1((ADDR)helper_fsubr_ST0_FT0);
        }
        return true;
    }

    int stn = ir1_opnd_base_reg_num(src);
    if (latx_x87_inline() &&
        latx_x87_fast(LATX_SOFTFPU_FAST_FSUBR)) {
        if (latx_x87_float80_mask()) {
            gen_float80_STN_ST0(pir1, opnd_num, stn);
        } else {
            gen_float64_STN_ST0(pir1, opnd_num, stn);
        }
        return true;
    } else {
        if (opnd_num == 1) {
            gen_softfpu_helper2i((ADDR)helper_fmov_FT0_STN, stn);
            gen_softfpu_helper1((ADDR)helper_fsubr_ST0_FT0);
            return true;
        } else if (opnd_num == 2) {
            gen_softfpu_helper2i((ADDR)helper_fsubr_STN_ST0, stn);
            return true;
        }
    }
    lsassert(0);
    return false;
}

static bool translate_fsubrp_softfpu(IR1_INST *pir1)
{
    IR1_OPND *src = ir1_get_opnd(pir1, 0);
	int stn = ir1_opnd_base_reg_num(src);
    if (latx_x87_inline() &&
        latx_x87_fast(LATX_SOFTFPU_FAST_FSUBRP)) {
        if (latx_x87_float80_mask()) {
            gen_float80_STN_ST0_pop(pir1, stn);
        } else {
            gen_float64_STN_ST0_pop(pir1, stn);
        }
    } else {
        gen_softfpu_helper2i((ADDR)helper_fsubr_STN_ST0, stn);
        gen_softfpu_helper1((ADDR)helper_fpop);
    }
    return true;
}

static bool translate_ftst_softfpu(IR1_INST *pir1)
{
    if (option_hard_float80) {
        la_fcom_ST0_FT0(pir1, false, false);
        return true;
    }
    gen_softfpu_helper1((ADDR)helper_fldz_FT0);
    gen_softfpu_helper1((ADDR)helper_fcom_ST0_FT0);
    return true;
}

static bool translate_fucom_softfpu(IR1_INST *pir1)
{
    if (latx_x87_inline() && latx_x87_float80_mask() && (latx_x87_fast(0x20000000))) {
        la_fcom_ST0_FT0(pir1, false, true);
        return true;
    } else {
        int opnd_num = ir1_opnd_num(pir1);
        int stn = 1;
        if (opnd_num) {
            IR1_OPND *opnd0 = ir1_get_opnd(pir1, 0);
            stn = ir1_opnd_base_reg_num(opnd0);
        }
        gen_softfpu_helper2i((ADDR)helper_fmov_FT0_STN, stn);
        gen_softfpu_helper1((ADDR)helper_fucom_ST0_FT0);
        return true;
    }
}

static bool translate_fucomi_softfpu(IR1_INST *pir1)
{
    if (latx_x87_inline() && latx_x87_float80_mask() && (latx_x87_fast(0x40000000))) {
        la_fcom_ST0_FT0(pir1, true, true);
        return true;
    } else {
        IR1_OPND *opnd0 = ir1_get_opnd(pir1, 0);
        int stn = ir1_opnd_base_reg_num(opnd0);
        gen_softfpu_helper2i((ADDR)helper_fmov_FT0_STN, stn);
        gen_softfpu_helper1((ADDR)helper_fucomi_ST0_FT0);
        return true;
    }
}

static bool translate_fucomip_softfpu(IR1_INST *pir1)
{
    if (latx_x87_inline() && latx_x87_float80_mask() && (latx_x87_fast(0x80000000))) {
        la_fcom_ST0_FT0(pir1, true, true);
        if (!option_hard_float80) {
            la_fpu_pop();
        }
        return true;
    } else {
        IR1_OPND *opnd0 = ir1_get_opnd(pir1, 0);
        int stn = ir1_opnd_base_reg_num(opnd0);
        gen_softfpu_helper2i((ADDR)helper_fmov_FT0_STN, stn);
        gen_softfpu_helper1((ADDR)helper_fucomi_ST0_FT0);
        gen_softfpu_helper1((ADDR)helper_fpop);
        return true;
    }
}

static bool translate_fucomp_softfpu(IR1_INST *pir1)
{
    if (latx_x87_inline() && latx_x87_float80_mask() && (latx_x87_fast(0x100000000))) {
        la_fcom_ST0_FT0(pir1, false, true);
        if (!option_hard_float80) {
            la_fpu_pop();
        }
        return true;
    } else {
        int opnd_num = ir1_opnd_num(pir1);
        int stn = 1;
        if (opnd_num) {
            IR1_OPND *opnd0 = ir1_get_opnd(pir1, 0);
            stn = ir1_opnd_base_reg_num(opnd0);
        }
        gen_softfpu_helper2i((ADDR)helper_fmov_FT0_STN, stn);
        gen_softfpu_helper1((ADDR)helper_fucom_ST0_FT0);
        gen_softfpu_helper1((ADDR)helper_fpop);
        return true;
    }
}

static bool translate_fucompp_softfpu(IR1_INST *pir1)
{
    if (latx_x87_inline() && latx_x87_float80_mask() && (latx_x87_fast(0x200000000))) {
        la_fcom_ST0_FT0(pir1, false, true);
        if (!option_hard_float80) {
            la_fpu_pop();
            la_fpu_pop();
        }
        return true;
    } else {
        gen_softfpu_helper2i((ADDR)helper_fmov_FT0_STN, 1);
        gen_softfpu_helper1((ADDR)helper_fucom_ST0_FT0);
        gen_softfpu_helper1((ADDR)helper_fpop);
        gen_softfpu_helper1((ADDR)helper_fpop);
        return true;
    }
}

static bool translate_fxam_softfpu(IR1_INST *pir1)
{
    if (latx_x87_inline() && (!latx_x87_float80_mask() || (latx_x87_float80_mask() & 0x8000))) {
        IR2_OPND fpr_st0_low_opnd = ra_alloc_ftemp();
        IR2_OPND ftemp = ra_alloc_ftemp();
        IR2_OPND gpr_st0_high_opnd = ra_alloc_itemp();

        IR2_OPND fpu_tag = ra_alloc_itemp();
        IR2_OPND top_opnd = ra_alloc_itemp();
        IR2_OPND fpus = ra_alloc_itemp();
        IR2_OPND temp1 = ra_alloc_itemp();
        IR2_OPND temp2 = ra_alloc_itemp();
        int status_offset = lsenv_offset_of_status_word(lsenv);
        IR2_OPND not_set_c1 = ra_alloc_label();
        IR2_OPND label_next = ra_alloc_label();
        IR2_OPND label_exit = ra_alloc_label();
        IR2_OPND label_infinity_nan = ra_alloc_label();
        IR2_OPND label_zero_denormal = ra_alloc_label();
        IR2_OPND label_infinity = ra_alloc_label();
        IR2_OPND label_zero = ra_alloc_label();


        if (option_stack) {
            IR2_OPND st0_opnd = ra_alloc_st(0);

			la_x86fmov_ld(fpr_st0_low_opnd, st0_opnd);

        } else {
            get_float80_from_stn(fpr_st0_low_opnd, 0);

        }
        la_movgr2fr_d(ftemp, zero_ir2_opnd);
        la_vextrins_h(ftemp, fpr_st0_low_opnd, 0x4);
        la_movfr2gr_d(gpr_st0_high_opnd, ftemp);
        /*
         * C3, C2, C1, C0 ← 0000
         */
        li_wu(temp1, 0xb8ff);
        la_ld_h(fpus, env_ir2_opnd, status_offset);
        la_and(fpus, fpus, temp1);

        /*
         * C1 ← sign bit of ST0
         */
        li_d(temp1, 0x8000ULL);
        la_and(temp2, gpr_st0_high_opnd, temp1);
        la_bne(temp2, temp1, not_set_c1);
        la_ori(fpus, fpus, 0x200);
        la_label(not_set_c1);

        if (option_stack) {
            la_x86mftop(top_opnd);
        } else {
            la_ld_wu(top_opnd, env_ir2_opnd, lsenv_offset_of_top(lsenv));
        }
        if (option_hard_float80 && !option_fputag) {
            /* Same empty-stack approximation as the binary64 path. */
            la_bne(top_opnd, zero_ir2_opnd, label_next);
        } else {
            int tag_offset = lsenv_offset_of_tag_word(lsenv);
            lsassert(tag_offset <= 0x7ff);
            la_ld_d(fpu_tag, env_ir2_opnd, tag_offset);
            la_slli_d(top_opnd, top_opnd, 3);
            la_srl_d(fpu_tag, fpu_tag, top_opnd);
            la_andi(fpu_tag, fpu_tag, 0xff);
            la_beq(fpu_tag, zero_ir2_opnd, label_next);
        }

        li_wu(temp1, 0x4100UL);
        la_or(fpus, fpus, temp1);
        la_b(label_exit);

        ra_free_temp(fpu_tag);
        /*
         * slow path
         */
        IR2_OPND gpr_st0_low_opnd = ra_alloc_itemp();

        la_label(label_next);
        li_wu(temp1, 0x7fffULL);
        la_and(temp2, gpr_st0_high_opnd, temp1);
        la_beq(temp2, temp1, label_infinity_nan);
        la_beq(temp2, zero_ir2_opnd, label_zero_denormal);
        li_d(temp1, 0x8000000000000000ULL);
        la_movfr2gr_d(gpr_st0_low_opnd, fpr_st0_low_opnd);
        la_and(temp2, gpr_st0_low_opnd, temp1);
        /* Unsupported number */
        la_beq(temp2, zero_ir2_opnd, label_exit);
        /* Normal finite number */
        la_ori(fpus, fpus, 0x400);
        la_b(label_exit);

        la_label(label_infinity_nan);
        li_d(temp1, 0x8000000000000000ULL);
        la_movfr2gr_d(gpr_st0_low_opnd, fpr_st0_low_opnd);
        la_beq(gpr_st0_low_opnd, temp1, label_infinity);
        la_and(temp2, gpr_st0_low_opnd, temp1);
        /* Unsupported number */
        la_beq(temp2, zero_ir2_opnd, label_exit);
        /* NaN */
        la_ori(fpus, fpus, 0x100);
        la_b(label_exit);

        /* Infinity */
        la_label(label_infinity);
        la_ori(fpus, fpus, 0x500);
        la_b(label_exit);

        la_label(label_zero_denormal);
        li_d(temp1, 0x8000000000000000ULL);
        la_movfr2gr_d(gpr_st0_low_opnd, fpr_st0_low_opnd);
        la_beq(gpr_st0_low_opnd, zero_ir2_opnd, label_zero);
        /* Denormal */
        li_wu(temp1, 0x4400UL);
        la_or(fpus, fpus, temp1);
        la_b(label_exit);
        /* Zero */
        la_label(label_zero);
        li_w(temp1, 0x4000UL);
        la_or(fpus, fpus, temp1);
        la_b(label_exit);
        /*
         * exit
         */
        la_label(label_exit);
        la_st_h(fpus, env_ir2_opnd, status_offset);

        ra_free_temp(temp1);
        ra_free_temp(temp2);

    } else {
		if (latx_x87_inline())
			gen_softfpu_helper_prologue(pir1);
        gen_softfpu_helper1((ADDR)helper_fxam_ST0_softfpu);
		if (latx_x87_inline())
			gen_softfpu_helper_epilogue(pir1);

    }
    return true;
}

static bool translate_fxch_softfpu(IR1_INST *pir1)
{
    int index = get_src_index(pir1);

    IR1_OPND *src = ir1_get_opnd(pir1, index);
	int stn = ir1_opnd_base_reg_num(src);
    if (latx_x87_inline() && (!latx_x87_float80_mask() || (latx_x87_float80_mask() & 0x8000))) {
        if (option_stack) {
            IR2_OPND st0_opnd = ra_alloc_st(0);
            IR2_OPND stn_opnd = ra_alloc_st(stn);
            IR2_OPND ftemp = ra_alloc_ftemp();

			la_x86fmov_ld(ftemp, st0_opnd);
			la_x86fmov_ld(st0_opnd, stn_opnd);
			la_x86fmov_ld(stn_opnd, ftemp);

        } else {
            IR2_OPND st0_opnd = ra_alloc_ftemp();
            IR2_OPND stn_opnd = ra_alloc_ftemp();

            get_float80_from_stn(st0_opnd, 0);
            get_float80_from_stn(stn_opnd, stn);

            save_float80_to_stn(st0_opnd, stn);
            save_float80_to_stn(stn_opnd, 0);
        }

    } else {
		if (latx_x87_inline())
			gen_softfpu_helper_prologue(pir1);
        gen_softfpu_helper2i((ADDR)helper_fxchg_ST0_STN, stn);
		if (latx_x87_inline())
			gen_softfpu_helper_epilogue(pir1);
    }
    return true;
}

static bool translate_fxrstor_softfpu(IR1_INST *pir1)
{
    IR1_OPND *opnd0 = ir1_get_opnd(pir1, 0);
    IR2_OPND mem_opnd = convert_mem_no_offset(opnd0);

    gen_softfpu_helper2m_ptr((ADDR)helper_fxrstor, mem_opnd);
    la_update_fp_status_from_env();

    if (latx_softfpu_sse_sync_enabled()) {
        /* Discard old flags only after the restore succeeds. */
        clear_sse_fcsr_flags();
        lsenv->tr_data->sse_rounding_prepared = false;
    }

    return true;
}

static bool translate_fxsave_softfpu(IR1_INST *pir1)
{
    IR1_OPND *opnd0 = ir1_get_opnd(pir1, 0);
    IR2_OPND mem_opnd = convert_mem_no_offset(opnd0);

    if (latx_softfpu_sse_sync_enabled()) {
        /* helper_fxsave stores the merged env->mxcsr after alignment check. */
        IR2_OPND mxcsr = ra_alloc_itemp();
        submit_sse_flags_to_mxcsr(mxcsr);
        ra_free_temp(mxcsr);
    }

    gen_softfpu_helper2m_ptr((ADDR)helper_fxsave, mem_opnd);
    return true;
}

static void gen_hard_float80_fxtract(void)
{
    IR2_OPND st = ra_alloc_st(0);
    IR2_OPND significand = ra_alloc_ftemp();
    IR2_OPND exponent = ra_alloc_ftemp();
    IR2_OPND sig = ra_alloc_itemp();
    IR2_OPND high = ra_alloc_itemp();
    IR2_OPND exp = ra_alloc_itemp();
    IR2_OPND tmp = ra_alloc_itemp();
    IR2_OPND nonzero_exp = ra_alloc_label();
    IR2_OPND subnormal = ra_alloc_label();
    IR2_OPND finite = ra_alloc_label();
    IR2_OPND unsupported = ra_alloc_label();
    IR2_OPND nan = ra_alloc_label();
    IR2_OPND quiet = ra_alloc_label();
    IR2_OPND copy_nan = ra_alloc_label();
    IR2_OPND signed_inf_exp = ra_alloc_label();
    IR2_OPND commit = ra_alloc_label();
    IR2_OPND done = ra_alloc_label();

    la_x86fmov_ld(significand, st);
    la_movfr2gr_d(sig, significand);
    la_vpickve2gr_du(high, significand, 1);
    la_bstrpick_w(exp, high, 14, 0);
    la_bne(exp, zero_ir2_opnd, nonzero_exp);
    la_bne(sig, zero_ir2_opnd, subnormal);
    gen_hard_float80_raise(1 << X87_SR_OFF_ZE, done);
    li_d(tmp, 0xffff);                  /* Exponent of signed zero is -Inf. */
    la_b(signed_inf_exp);

    la_label(subnormal);
    gen_hard_float80_raise(1 << X87_SR_OFF_DE, done);
    la_clz_d(tmp, sig);
    la_sll_d(sig, sig, tmp);
    li_d(exp, 1);
    la_sub_d(exp, exp, tmp);
    la_b(finite);

    la_label(nonzero_exp);
    la_bge(sig, zero_ir2_opnd, unsupported);
    li_d(tmp, 0x7fff);
    la_bne(exp, tmp, finite);
    la_slli_d(exp, sig, 1);
    la_bne(exp, zero_ir2_opnd, nan);
    la_b(signed_inf_exp);               /* Inf significand keeps its sign. */

    la_label(unsupported);
    gen_hard_float80_raise(1 << X87_SR_OFF_IE, done);
    li_d(sig, UINT64_C(0xc000000000000000));
    li_d(high, 0xffff);
    la_b(copy_nan);

    la_label(nan);
    la_bstrpick_d(tmp, sig, 62, 62);
    la_bne(tmp, zero_ir2_opnd, quiet);
    gen_hard_float80_raise(1 << X87_SR_OFF_IE, done);
    li_d(tmp, UINT64_C(1) << 62);
    la_or(sig, sig, tmp);
    la_label(quiet);
    la_bstrpick_w(high, high, 15, 0);
    la_label(copy_nan);
    la_vinsgr2vr_d(significand, sig, 0);
    la_vinsgr2vr_d(significand, high, 1);
    la_x86fmov_ld(exponent, significand);
    la_b(commit);

    la_label(signed_inf_exp);
    li_d(sig, UINT64_C(1) << 63);
    la_vinsgr2vr_d(exponent, sig, 0);
    la_vinsgr2vr_d(exponent, tmp, 1);
    la_b(commit);

    la_label(finite);
    li_d(tmp, 0x3fff);
    la_sub_d(exp, exp, tmp);
    la_movgr2fr_w(exponent, exp);
    la_x86ffint_ld_w(exponent, exponent);
    la_bstrpick_w(high, high, 15, 15);
    la_slli_d(high, high, 15);
    la_or(high, high, tmp);
    la_vinsgr2vr_d(significand, sig, 0);
    la_vinsgr2vr_d(significand, high, 1);

    la_label(commit);
    ra_free_temp(tmp);
    ra_free_temp(exp);
    ra_free_temp(high);
    ra_free_temp(sig);
    la_x86fmov_ld(st, exponent);
    la_fpu_push();
    la_x86fmov_ld(st, significand);
    la_label(done);
    ra_free_temp(exponent);
    ra_free_temp(significand);
}

static bool translate_fxtract_softfpu(IR1_INST *pir1)
{
    if (option_hard_float80) {
        gen_hard_float80_fxtract();
        return true;
    }
    gen_softfpu_helper1((ADDR)helper_fxtract);
    return true;
}

static void gen_hard_float80_fyl2x(bool plus_one)
{
    IR2_OPND st0 = ra_alloc_st(0);
    IR2_OPND st1 = ra_alloc_st(1);
    IR2_OPND x = ra_alloc_ftemp();
    IR2_OPND y = ra_alloc_ftemp();
    IR2_OPND one = ra_alloc_ftemp();
    IR2_OPND z = ra_alloc_ftemp();
    IR2_OPND sq = ra_alloc_ftemp();
    IR2_OPND p = ra_alloc_ftemp();
    IR2_OPND term = ra_alloc_ftemp();
    IR2_OPND low = ra_alloc_ftemp();
    IR2_OPND high = ra_alloc_itemp();
    IR2_OPND sig = ra_alloc_itemp();
    IR2_OPND exp = ra_alloc_itemp();
    IR2_OPND tmp = ra_alloc_itemp();
    IR2_OPND special = ra_alloc_label();
    IR2_OPND invalid = ra_alloc_label();
    IR2_OPND restore = ra_alloc_label();
    IR2_OPND multiply = ra_alloc_label();
    IR2_OPND reduce = ra_alloc_label();
    IR2_OPND commit = ra_alloc_label();

    la_x86fmov_ld(x, st0);
    la_x86fmov_ld(y, st1);
    gen_fp80_branch_unordered(x, special);
    gen_fp80_branch_unordered(y, special);
    gen_fp80_nearest_extended();
    la_vpickve2gr_du(high, x, 1);
    la_movfr2gr_d(sig, x);
    la_bstrpick_w(exp, high, 14, 0);
    gen_fp80_const(one, 0x3fff, FP80_INT_BIT);

    if (plus_one) {
        IR2_OPND positive = ra_alloc_label();
        IR2_OPND check_limit = ra_alloc_label();
        IR2_OPND valid = ra_alloc_label();
        IR2_OPND tiny = ra_alloc_label();

        /* As in the software implementation, accept the interval
         * [sqrt(2)/2 - 1, sqrt(2) - 1]. */
        li_d(tmp, 0x3ffd);
        la_blt(exp, tmp, valid);
        la_bne(exp, tmp, invalid);
        la_bstrpick_w(tmp, high, 15, 15);
        la_beq(tmp, zero_ir2_opnd, positive);
        li_d(tmp, UINT64_C(0x95f619980c4336f7));
        la_b(check_limit);
        la_label(positive);
        li_d(tmp, UINT64_C(0xd413cccfe7799211));
        la_label(check_limit);
        la_bltu(tmp, sig, invalid);
        la_label(valid);
        la_x86fmov_ld(z, x);
        la_beq(sig, zero_ir2_opnd, multiply);
        li_d(tmp, 0x3fba);
        la_blt(exp, tmp, tiny);
        la_x86fmov_ld(y, x);
        la_b(reduce);

        la_label(tiny);
        /* log2(1+x) ~= x*log2(e). Scale x before multiplying by y
         * so an intermediate near zero keeps its full significand. */
        gen_fp80_const(term, 0x403f, FP80_INT_BIT);
        la_x86fmul_ld(z, z, term);
        la_x86fmul_ld(z, z, y);
        gen_fp80_const(term, 0x3fbf, UINT64_C(0xb8aa3b295c17f0bc));
        la_x86fmul_ld(z, z, term);
        la_b(restore);
    } else {
        IR2_OPND nonzero = ra_alloc_label();
        IR2_OPND finite = ra_alloc_label();
        IR2_OPND normal = ra_alloc_label();
        IR2_OPND upper_mantissa = ra_alloc_label();
        IR2_OPND split = ra_alloc_label();
        IR2_OPND zero_log = ra_alloc_label();

        la_bne(sig, zero_ir2_opnd, nonzero);
        la_movfr2gr_d(tmp, y);
        la_beq(tmp, zero_ir2_opnd, invalid);
        la_vpickve2gr_du(tmp, y, 1);
        la_bstrpick_w(tmp, tmp, 14, 0);
        li_d(high, 0x7fff);
        la_beq(tmp, high, zero_log);
        gen_fp80_const(term, 0xbfff, FP80_INT_BIT);
        la_vxor_v(z, z, z);
        la_x86fdiv_ld(z, term, z);      /* log2(+/-0) = -Inf. */
        la_b(multiply);
        la_label(zero_log);
        gen_fp80_const(z, 0xffff, FP80_INT_BIT);
        la_b(multiply);

        la_label(nonzero);
        la_bstrpick_w(tmp, high, 15, 15);
        la_bne(tmp, zero_ir2_opnd, invalid);
        li_d(tmp, 0x7fff);
        la_bne(exp, tmp, finite);
        la_x86fmov_ld(z, x);
        la_b(multiply);
        la_label(finite);
        la_bne(exp, zero_ir2_opnd, normal);
        la_clz_d(tmp, sig);
        la_sll_d(sig, sig, tmp);
        la_sub_d(exp, exp, tmp);
        la_addi_d(exp, exp, 1);
        la_label(normal);
        /* Pick m in [sqrt(2)/2, sqrt(2)] such that x = m*2^e.
         * In particular m-1 stays exact for x just below 1. */
        li_d(tmp, UINT64_C(0xb504f333f9de6484));
        la_bltu(tmp, sig, upper_mantissa);
        li_d(high, 0x3fff);
        la_b(split);
        la_label(upper_mantissa);
        li_d(high, 0x3ffe);
        la_addi_d(exp, exp, 1);
        la_label(split);
        la_vinsgr2vr_d(term, sig, 0);
        la_vinsgr2vr_d(term, high, 1);
        li_d(tmp, 0x3fff);
        la_sub_d(exp, exp, tmp);
        la_movgr2fr_w(x, exp);
        la_x86ffint_ld_w(x, x);
        li_d(tmp, FP80_INT_BIT);
        la_x86fmov_ld(z, x);
        la_beq(sig, tmp, multiply);     /* Powers of two give exact logs. */
        la_x86fsub_ld(y, term, one);
    }

    la_label(reduce);
    ra_free_temp(exp);
    ra_free_temp(sig);
    ra_free_temp(high);
    ra_free_temp(tmp);
    /* y = m - 1 (or the input to FYL2XP1). Recover the low part of
     * z = y/(2+y), including the rounding error of the denominator. */
    gen_fp80_const(p, 0x4000, FP80_INT_BIT);
    la_x86fadd_ld(term, p, y);
    la_x86fsub_ld(sq, term, p);
    la_x86fsub_ld(sq, y, sq);
    la_x86fdiv_ld(z, y, term);
    la_x86fmul_ld(p, z, term);
    gen_fp80_product_error(low, z, term, p);
    la_x86fsub_ld(y, y, p);
    la_x86fsub_ld(y, y, low);
    la_x86fmul_ld(p, z, sq);
    la_x86fsub_ld(y, y, p);
    la_x86fdiv_ld(low, y, term);

    la_x86fmul_ld(sq, z, z);
    la_vxor_v(p, p, p);
    tmp = ra_alloc_itemp();
    IR2_OPND limit = ra_alloc_itemp();
    li_d(tmp, 33);
    li_d(limit, 1);
    IR2_OPND loop = ra_alloc_label();
    la_label(loop);
    /* log2((1+z)/(1-z)) = 2*log2(e)*z*(1 + z^2/3 + ...). */
    la_movgr2fr_w(term, tmp);
    la_x86ffint_ld_w(term, term);
    la_x86fdiv_ld(term, one, term);
    la_x86fmul_ld(p, p, sq);
    la_x86fadd_ld(p, p, term);
    la_addi_d(tmp, tmp, -2);
    la_blt(limit, tmp, loop);         /* Stop before the linear term. */
    ra_free_temp(limit);
    ra_free_temp(tmp);
    la_x86fmul_ld(p, p, sq);
    la_x86fmul_ld(p, p, z);
    gen_fp80_const(term, 0x4000, UINT64_C(0xb8aa3b295c17f0bc));
    la_x86fmul_ld(p, p, term);
    la_x86fmul_ld(low, low, term);
    la_x86fadd_ld(low, low, p);
    la_x86fmul_ld(p, z, term);
    gen_fp80_product_error(sq, z, term, p);
    la_x86fadd_ld(low, low, sq);
    gen_fp80_const(term, 0xbfbf, UINT64_C(0x834972fe2d7bab1b));
    la_x86fmul_ld(term, z, term);
    la_x86fadd_ld(low, low, term);
    la_x86fmov_ld(z, p);
    if (!plus_one) {
        IR2_OPND skip_add = ra_alloc_label();
        tmp = ra_alloc_itemp();
        la_movfr2gr_d(tmp, x);
        la_beq(tmp, zero_ir2_opnd, skip_add);
        /* |x| >= 1 and |z| <= 0.5: recover the error of x+z. */
        la_x86fadd_ld(z, x, p);
        la_x86fsub_ld(term, z, x);
        la_x86fsub_ld(term, p, term);
        la_x86fadd_ld(low, low, term);
        la_label(skip_add);
        ra_free_temp(tmp);
    }

    la_x86fmov_ld(y, st1);
    IR2_OPND extreme = ra_alloc_label();
    tmp = ra_alloc_itemp();
    limit = ra_alloc_itemp();
    la_vpickve2gr_du(tmp, y, 1);
    la_bstrpick_w(tmp, tmp, 14, 0);
    li_d(limit, 128);
    la_blt(tmp, limit, extreme);
    li_d(limit, 0x7f80);
    la_bge(tmp, limit, extreme);
    ra_free_temp(limit);
    ra_free_temp(tmp);
    la_x86fmul_ld(term, z, y);
    gen_fp80_product_error(sq, z, y, term);
    la_x86fmul_ld(low, low, y);
    la_x86fadd_ld(low, low, sq);
    gen_fp80_guest_round_extended();
    la_x86fadd_ld(z, term, low);
    la_b(restore);
    la_label(extreme);
    la_x86fadd_ld(z, z, low);
    la_label(multiply);
    gen_fp80_guest_round_extended();
    la_x86fmul_ld(z, z, y);
    la_b(restore);
    la_label(invalid);
    la_vxor_v(z, z, z);
    la_x86fdiv_ld(z, z, z);
    la_label(restore);
    gen_softfpu_x87_fcsr_enter();
    la_b(commit);
    la_label(special);
    la_x86fadd_ld(z, x, y);
    la_label(commit);
    IR2_OPND sw = ra_alloc_itemp();
    la_update_sw_by_fcsr(sw);
    ra_free_temp(sw);
    la_x86fmov_ld(st1, z);
    la_fpu_pop();
    ra_free_temp(low);
    ra_free_temp(term);
    ra_free_temp(p);
    ra_free_temp(sq);
    ra_free_temp(z);
    ra_free_temp(one);
    ra_free_temp(y);
    ra_free_temp(x);
}

static bool translate_fyl2x_softfpu(IR1_INST *pir1)
{
    if (option_hard_float80) {
        gen_hard_float80_fyl2x(false);
        return true;
    }
    gen_softfpu_helper1((ADDR)helper_fyl2x);
    return true;
}

static bool translate_fyl2xp1_softfpu(IR1_INST *pir1)
{
    if (option_hard_float80) {
        gen_hard_float80_fyl2x(true);
        return true;
    }
    gen_softfpu_helper1((ADDR)helper_fyl2xp1);
    return true;
}

#ifdef CONFIG_LATX_AVX_OPT
static bool translate_xgetbv_softfpu(IR1_INST *pir1)
{
    IR2_OPND ecx_opnd = ra_alloc_gpr(ecx_index);
    gen_softfpu_helper2m_ptr((ADDR)helper_xgetbv, ecx_opnd);
    
    IR2_OPND eax_opnd = ra_alloc_gpr(eax_index);
    IR2_OPND edx_opnd = ra_alloc_gpr(edx_index);

    la_bstrpick_d(eax_opnd, a0_ir2_opnd, 31, 0);
    la_bstrpick_d(edx_opnd, a0_ir2_opnd, 63, 32);
    return true;
}

static bool translate_xsetbv_softfpu(IR1_INST *pir1)
{
    IR2_OPND eax_opnd = ra_alloc_gpr(eax_index);
    IR2_OPND ecx_opnd = ra_alloc_gpr(ecx_index);
    IR2_OPND edx_opnd = ra_alloc_gpr(edx_index);
    IR2_OPND temp_rfbm = ra_alloc_itemp();

    la_bstrins_d(temp_rfbm, eax_opnd, 31, 0);
    la_bstrins_d(temp_rfbm, edx_opnd, 63, 32);
    gen_softfpu_helper3_ll((ADDR)helper_xsetbv, ecx_opnd, temp_rfbm);
    return true;
}

static bool translate_xsave_softfpu(IR1_INST *pir1)
{
    IR2_OPND eax_opnd = ra_alloc_gpr(eax_index);
    IR2_OPND edx_opnd = ra_alloc_gpr(edx_index);
    IR2_OPND temp_rfbm = ra_alloc_itemp();
    IR1_OPND *opnd0 = ir1_get_opnd(pir1, 0);
    IR2_OPND mem_opnd = convert_mem_no_offset(opnd0);

    la_bstrins_d(temp_rfbm, eax_opnd, 31, 0);
    la_bstrins_d(temp_rfbm, edx_opnd, 63, 32);

    if (latx_softfpu_sse_sync_enabled()) {
        IR2_OPND mxcsr = ra_alloc_itemp();

        submit_sse_flags_to_mxcsr(mxcsr);
        ra_free_temp(mxcsr);
    }
    gen_softfpu_helper3_ll((ADDR)helper_xsave, mem_opnd, temp_rfbm);
    return true;
}

static bool translate_xsaveopt_softfpu(IR1_INST *pir1)
{
    IR2_OPND eax_opnd = ra_alloc_gpr(eax_index);
    IR2_OPND edx_opnd = ra_alloc_gpr(edx_index);
    IR2_OPND temp_rfbm = ra_alloc_itemp();
    IR1_OPND *opnd0 = ir1_get_opnd(pir1, 0);
    IR2_OPND mem_opnd = convert_mem_no_offset(opnd0);

    la_bstrins_d(temp_rfbm, eax_opnd, 31, 0);
    la_bstrins_d(temp_rfbm, edx_opnd, 63, 32);

    if (latx_softfpu_sse_sync_enabled()) {
        IR2_OPND mxcsr = ra_alloc_itemp();

        submit_sse_flags_to_mxcsr(mxcsr);
        ra_free_temp(mxcsr);
    }
    gen_softfpu_helper3_ll((ADDR)helper_xsaveopt, mem_opnd, temp_rfbm);
    return true;
}

static bool translate_xrstor_softfpu(IR1_INST *pir1)
{
    if (latx_softfpu_sse_sync_enabled()) {
        IR2_OPND mxcsr = ra_alloc_itemp();

        /* Preserve pending flags if RFBM excludes SSE.  If SSE is selected,
         * helper_xrstor replaces this value with the restored MXCSR. */
        submit_sse_flags_to_mxcsr(mxcsr);
        ra_free_temp(mxcsr);
    }

    IR2_OPND eax_opnd = ra_alloc_gpr(eax_index);
    IR2_OPND edx_opnd = ra_alloc_gpr(edx_index);
    IR2_OPND temp_rfbm = ra_alloc_itemp();
    IR1_OPND *opnd0 = ir1_get_opnd(pir1, 0);
    IR2_OPND mem_opnd = convert_mem_no_offset(opnd0);

    la_bstrins_d(temp_rfbm, eax_opnd, 31, 0);
    la_bstrins_d(temp_rfbm, edx_opnd, 63, 32);
    gen_softfpu_helper3_ll((ADDR)helper_xrstor, mem_opnd, temp_rfbm);
    update_fcsr_rm_from_mxcsr();

    if (latx_softfpu_sse_sync_enabled()) {
        clear_sse_fcsr_flags();
        lsenv->tr_data->sse_rounding_prepared = false;
    }
    return true;
}
#endif

TRANS_FPU_WRAP_GEN(wait);
TRANS_FPU_WRAP_GEN(f2xm1);
TRANS_FPU_WRAP_GEN(fabs);
TRANS_FPU_WRAP_GEN(fadd);
TRANS_FPU_WRAP_GEN(faddp);
TRANS_FPU_WRAP_GEN(fbld);
TRANS_FPU_WRAP_GEN(fbstp);
TRANS_FPU_WRAP_GEN(fchs);
TRANS_FPU_WRAP_GEN(fcmovcc);
TRANS_FPU_WRAP_GEN(fcom);
TRANS_FPU_WRAP_GEN(fcomi);
TRANS_FPU_WRAP_GEN(fcomip);
TRANS_FPU_WRAP_GEN(fcomp);
TRANS_FPU_WRAP_GEN(fcompp);
TRANS_FPU_WRAP_GEN(fcos);
TRANS_FPU_WRAP_GEN(fdecstp);
TRANS_FPU_WRAP_GEN(fdiv);
TRANS_FPU_WRAP_GEN(fdivp);
TRANS_FPU_WRAP_GEN(fdivr);
TRANS_FPU_WRAP_GEN(fdivrp);
TRANS_FPU_WRAP_GEN(ffree);
TRANS_FPU_WRAP_GEN(ffreep);
TRANS_FPU_WRAP_GEN(fiadd);
TRANS_FPU_WRAP_GEN(ficom);
TRANS_FPU_WRAP_GEN(ficomp);
TRANS_FPU_WRAP_GEN(fidiv);
TRANS_FPU_WRAP_GEN(fidivr);
TRANS_FPU_WRAP_GEN(fild);
TRANS_FPU_WRAP_GEN(fimul);
TRANS_FPU_WRAP_GEN(fincstp);
TRANS_FPU_WRAP_GEN_NO_PROLOGUE(fist);
TRANS_FPU_WRAP_GEN_NO_PROLOGUE(fistp);
TRANS_FPU_WRAP_GEN_NO_PROLOGUE(fisttp);
TRANS_FPU_WRAP_GEN(fisub);
TRANS_FPU_WRAP_GEN(fisubr);
TRANS_FPU_WRAP_GEN(fld1);
TRANS_FPU_WRAP_GEN(fld);
TRANS_FPU_WRAP_GEN_NO_PROLOGUE(fldcw);
TRANS_FPU_WRAP_GEN(fldenv);
TRANS_FPU_WRAP_GEN(fldl2e);
TRANS_FPU_WRAP_GEN(fldl2t);
TRANS_FPU_WRAP_GEN(fldlg2);
TRANS_FPU_WRAP_GEN(fldln2);
TRANS_FPU_WRAP_GEN(fldpi);
TRANS_FPU_WRAP_GEN(fldz);
TRANS_FPU_WRAP_GEN(fmul);
TRANS_FPU_WRAP_GEN(fmulp);
TRANS_FPU_WRAP_GEN(fnclex);
TRANS_FPU_WRAP_GEN(fninit);
TRANS_FPU_WRAP_GEN(fnop);
TRANS_FPU_WRAP_GEN(fnsave);
TRANS_FPU_WRAP_GEN_NO_PROLOGUE(fnstcw);
TRANS_FPU_WRAP_GEN(fnstenv);
TRANS_FPU_WRAP_GEN_NO_PROLOGUE(fnstsw);
TRANS_FPU_WRAP_GEN(fpatan);
TRANS_FPU_WRAP_GEN(fprem1);
TRANS_FPU_WRAP_GEN(fprem);
TRANS_FPU_WRAP_GEN(fptan);
TRANS_FPU_WRAP_GEN(frndint);
TRANS_FPU_WRAP_GEN(frstor);
TRANS_FPU_WRAP_GEN(fscale);
TRANS_FPU_WRAP_GEN(fsetpm);
TRANS_FPU_WRAP_GEN(fsin);
TRANS_FPU_WRAP_GEN(fsincos);
TRANS_FPU_WRAP_GEN(fsqrt);
TRANS_FPU_WRAP_GEN_NO_PROLOGUE(fst);
TRANS_FPU_WRAP_GEN_NO_PROLOGUE(fstp);
TRANS_FPU_WRAP_GEN(fsub);
TRANS_FPU_WRAP_GEN(fsubp);
TRANS_FPU_WRAP_GEN(fsubr);
TRANS_FPU_WRAP_GEN(fsubrp);
TRANS_FPU_WRAP_GEN(ftst);
TRANS_FPU_WRAP_GEN(fucom);
TRANS_FPU_WRAP_GEN(fucomi);
TRANS_FPU_WRAP_GEN(fucomip);
TRANS_FPU_WRAP_GEN(fucomp);
TRANS_FPU_WRAP_GEN(fucompp);
TRANS_FPU_WRAP_GEN(fxam);
TRANS_FPU_WRAP_GEN(fxch);
TRANS_FPU_WRAP_GEN(fxrstor);
TRANS_FPU_WRAP_GEN(fxsave);
TRANS_FPU_WRAP_GEN(fxtract);
TRANS_FPU_WRAP_GEN(fyl2x);
TRANS_FPU_WRAP_GEN(fyl2xp1);
#ifdef CONFIG_LATX_AVX_OPT
TRANS_FPU_WRAP_GEN(xgetbv);
TRANS_FPU_WRAP_GEN(xsetbv);
TRANS_FPU_WRAP_GEN(xsave);
TRANS_FPU_WRAP_GEN(xsaveopt);
TRANS_FPU_WRAP_GEN(xrstor);
#endif
