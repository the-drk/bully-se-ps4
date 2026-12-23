#!/usr/bin/env python3
"""Add missing PPC/VMX instruction lowerings required by Bully SE (XDK 6534).

Idempotently patches XenonRecomp/XenonRecomp/recompiler.cpp after
patches/xenonrecomp-mw2.patch has been applied:
  vaddsws, vmaxsh, vminsh, vandc, vctuxs, vcmpgtsh(.), vcmpgtsw(.),
  vslo, vslo128, vpkswus, vpkuhus, vaddsbs, vrlh, vsububm, vsrab, cror, crorc
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

MARKER = "BULLY_VMX_CR_EXTRAS"

EXTRA_CASES = f"""    // {MARKER}: missing XDK 6534 VMX/CR lowerings for Bully SE
    case PPC_INST_VADDSBS:
        println("\\tsimde_mm_store_si128((simde__m128i*){{}}.s8, simde_mm_adds_epi8(simde_mm_load_si128((simde__m128i*){{}}.s8), simde_mm_load_si128((simde__m128i*){{}}.s8)));", v(insn.operands[0]), v(insn.operands[1]), v(insn.operands[2]));
        break;

    case PPC_INST_VADDSWS:
        for (size_t i = 0; i < 4; i++)
        {{
            println("\\t{{}}.s64 = int64_t({{}}.s32[{{}}]) + int64_t({{}}.s32[{{}}]);", temp(), v(insn.operands[1]), i, v(insn.operands[2]), i);
            println("\\t{{}}.s32[{{}}] = {{}}.s64 > INT_MAX ? INT_MAX : {{}}.s64 < INT_MIN ? INT_MIN : int32_t({{}}.s64);", v(insn.operands[0]), i, temp(), temp(), temp());
        }}
        break;

    case PPC_INST_VMAXSH:
        println("\\tsimde_mm_store_si128((simde__m128i*){{}}.s16, simde_mm_max_epi16(simde_mm_load_si128((simde__m128i*){{}}.s16), simde_mm_load_si128((simde__m128i*){{}}.s16)));", v(insn.operands[0]), v(insn.operands[1]), v(insn.operands[2]));
        break;

    case PPC_INST_VMINSH:
        println("\\tsimde_mm_store_si128((simde__m128i*){{}}.s16, simde_mm_min_epi16(simde_mm_load_si128((simde__m128i*){{}}.s16), simde_mm_load_si128((simde__m128i*){{}}.s16)));", v(insn.operands[0]), v(insn.operands[1]), v(insn.operands[2]));
        break;

    case PPC_INST_VCMPGTSH:
        println("\\tsimde_mm_store_si128((simde__m128i*){{}}.u16, simde_mm_cmpgt_epi16(simde_mm_load_si128((simde__m128i*){{}}.s16), simde_mm_load_si128((simde__m128i*){{}}.s16)));", v(insn.operands[0]), v(insn.operands[1]), v(insn.operands[2]));
        if (strchr(insn.opcode->name, '.'))
            println("\\t{{}}.setFromMask(simde_mm_load_si128((simde__m128i*){{}}.u8), 0xFFFF);", cr(6), v(insn.operands[0]));
        break;

    case PPC_INST_VCMPGTSW:
        println("\\tsimde_mm_store_si128((simde__m128i*){{}}.u32, simde_mm_cmpgt_epi32(simde_mm_load_si128((simde__m128i*){{}}.s32), simde_mm_load_si128((simde__m128i*){{}}.s32)));", v(insn.operands[0]), v(insn.operands[1]), v(insn.operands[2]));
        if (strchr(insn.opcode->name, '.'))
            println("\\t{{}}.setFromMask(simde_mm_load_si128((simde__m128i*){{}}.u8), 0xFFFF);", cr(6), v(insn.operands[0]));
        break;

    case PPC_INST_VPKSWUS:
        // Operands swapped for reversed vector order (matches VPKSWSS).
        println("\\tsimde_mm_store_si128((simde__m128i*){{}}.u16, simde_mm_packus_epi32(simde_mm_load_si128((simde__m128i*){{}}.s32), simde_mm_load_si128((simde__m128i*){{}}.s32)));", v(insn.operands[0]), v(insn.operands[2]), v(insn.operands[1]));
        break;

    case PPC_INST_VPKUHUS:
        for (size_t i = 0; i < 8; i++)
        {{
            println("\\t{{}}.u8[{{}}] = {{}}.u16[{{}}] > 255 ? 255 : uint8_t({{}}.u16[{{}}]);", v(insn.operands[0]), i, v(insn.operands[2]), i, v(insn.operands[2]), i);
            println("\\t{{}}.u8[{{}}] = {{}}.u16[{{}}] > 255 ? 255 : uint8_t({{}}.u16[{{}}]);", v(insn.operands[0]), i + 8, v(insn.operands[1]), i, v(insn.operands[1]), i);
        }}
        break;

    case PPC_INST_VRLH:
        for (size_t i = 0; i < 8; i++)
        {{
            println("\\t{{}}.u16 = {{}}.u16[{{}}] & 0xF;", temp(), v(insn.operands[2]), i);
            println("\\t{{}}.u16[{{}}] = uint16_t(({{}}.u16[{{}}] << {{}}.u16) | ({{}}.u16[{{}}] >> ((16 - {{}}.u16) & 0xF)));", v(insn.operands[0]), i, v(insn.operands[1]), i, temp(), v(insn.operands[1]), i, temp());
        }}
        break;

    case PPC_INST_VSUBUBM:
        println("\\tsimde_mm_store_si128((simde__m128i*){{}}.u8, simde_mm_sub_epi8(simde_mm_load_si128((simde__m128i*){{}}.u8), simde_mm_load_si128((simde__m128i*){{}}.u8)));", v(insn.operands[0]), v(insn.operands[1]), v(insn.operands[2]));
        break;

    case PPC_INST_VSRAB:
        for (size_t i = 0; i < 16; i++)
            println("\\t{{}}.s8[{{}}] = int8_t({{}}.s8[{{}}] >> ({{}}.u8[{{}}] & 0x7));", v(insn.operands[0]), i, v(insn.operands[1]), i, v(insn.operands[2]), i);
        break;

    case PPC_INST_VSLO:
    case PPC_INST_VSLO128:
        println("\\t{{{{");
        println("\\t\\tuint32_t sh = ({{}}.u8[0] >> 3) & 0xF;", v(insn.operands[2]));
        println("\\t\\tPPCVRegister tmp{{{{}}}};");
        println("\\t\\tfor (uint32_t i = sh; i < 16; i++) tmp.u8[i] = {{}}.u8[i - sh];", v(insn.operands[1]));
        println("\\t\\t{{}} = tmp;", v(insn.operands[0]));
        println("\\t}}}}");
        break;

    case PPC_INST_CROR:
    case PPC_INST_CRORC:
        println("\\t{{{{");
        {{
            const uint32_t bt = insn.operands[0];
            const uint32_t ba = insn.operands[1];
            const uint32_t bb = insn.operands[2];
            const char* fields[4] = {{ "lt", "gt", "eq", "so" }};
            const bool comp = (id == PPC_INST_CRORC);
            println("\\t\\t{{}}.{{}} = {{}}.{{}} | {{}}{{}}.{{}};",
                cr(bt / 4), fields[bt & 3],
                cr(ba / 4), fields[ba & 3],
                comp ? "!" : "",
                cr(bb / 4), fields[bb & 3]);
        }}
        println("\\t}}}}");
        break;
"""


def patch_file(path: Path) -> str:
    text = path.read_text(encoding="utf-8")
    if MARKER in text:
        return "already-patched"

    # 1. Fallthrough VANDC -> VANDC128
    old_vandc = "    case PPC_INST_VANDC128:\n"
    if old_vandc not in text:
        raise ValueError("Missing PPC_INST_VANDC128 anchor")
    text = text.replace(old_vandc, "    case PPC_INST_VANDC:\n    case PPC_INST_VANDC128:\n", 1)

    # 2. Fallthrough VCTUXS -> VCFPUXWS128
    old_vctuxs = "    case PPC_INST_VCFPUXWS128:\n"
    if old_vctuxs not in text:
        raise ValueError("Missing PPC_INST_VCFPUXWS128 anchor")
    text = text.replace(old_vctuxs, "    case PPC_INST_VCTUXS:\n    case PPC_INST_VCFPUXWS128:\n", 1)

    # 3. Emit CR6 mask for PPC_INST_VCMPGTUH when RC bit ('.') is set
    old_vcmpgtuh = (
        '    case PPC_INST_VCMPGTUH:\n'
        '        println("\\tsimde_mm_store_si128((simde__m128i*){}.u8, simde_mm_cmpgt_epu16(simde_mm_load_si128((simde__m128i*){}.u16), simde_mm_load_si128((simde__m128i*){}.u16)));", v(insn.operands[0]), v(insn.operands[1]), v(insn.operands[2]));\n'
        '        break;\n'
    )
    new_vcmpgtuh = (
        '    case PPC_INST_VCMPGTUH:\n'
        '        println("\\tsimde_mm_store_si128((simde__m128i*){}.u8, simde_mm_cmpgt_epu16(simde_mm_load_si128((simde__m128i*){}.u16), simde_mm_load_si128((simde__m128i*){}.u16)));", v(insn.operands[0]), v(insn.operands[1]), v(insn.operands[2]));\n'
        '        if (strchr(insn.opcode->name, \'.\'))\n'
        '            println("\\t{}.setFromMask(simde_mm_load_si128((simde__m128i*){}.u8), 0xFFFF);", cr(6), v(insn.operands[0]));\n'
        '        break;\n'
    )
    if old_vcmpgtuh in text:
        text = text.replace(old_vcmpgtuh, new_vcmpgtuh, 1)

    # 4. Insert EXTRA_CASES right before PPC_INST_VMAXSW
    anchor = "    case PPC_INST_VMAXSW:\n"
    if anchor not in text:
        raise ValueError("Missing PPC_INST_VMAXSW anchor")
    text = text.replace(anchor, EXTRA_CASES + "\n" + anchor, 1)

    path.write_text(text, encoding="utf-8")
    return "patched"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("recompiler_cpp", type=Path)
    args = parser.parse_args()
    try:
        status = patch_file(args.recompiler_cpp)
    except (OSError, ValueError) as err:
        print(str(err), file=sys.stderr)
        return 1
    print(f"patch_xenonrecomp_bully: {status}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
