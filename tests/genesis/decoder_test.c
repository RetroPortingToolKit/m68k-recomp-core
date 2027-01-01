/* Synthetic instructions only: no game ROM or external consumer required. */
#include <stdio.h>

#include "m68k_decoder.h"
#include "m68k_validator.h"
#include "rom_parser.h"

static unsigned failures;
static unsigned checks;

uint16_t rom_read16(const GenesisRom *rom, uint32_t addr)
{
    if (addr >= rom->rom_size || rom->rom_size - addr < 2)
        return 0;
    return (uint16_t)(((uint16_t)rom->rom_data[addr] << 8)
                    | rom->rom_data[addr + 1]);
}

uint32_t rom_read32(const GenesisRom *rom, uint32_t addr)
{
    return ((uint32_t)rom_read16(rom, addr) << 16) | rom_read16(rom, addr + 2);
}

static void expect(bool ok, const char *name, uint16_t opcode, const char *what)
{
    checks++;
    if (!ok) {
        fprintf(stderr, "FAIL %s ($%04X): %s\n", name, opcode, what);
        failures++;
    }
}

/* Decode `opcode` followed by three extension-looking words, with both the
 * family decoder and the explicit MC68000 decoder. */
static void decode_both(uint16_t opcode, M68KInstr out[2])
{
    const uint8_t bytes[8] = {
        (uint8_t)(opcode >> 8), (uint8_t)opcode, 0x12, 0x34, 0x56, 0x78, 0x00, 0x02
    };
    GenesisRom rom = {bytes, sizeof bytes};
    if (!m68k_decode(&rom, 0, &out[0]) || !m68k_decode_68000(&rom, 0, &out[1])) {
        expect(false, "decode", opcode, "decoder returned false");
    }
}

/* MOVEA is word or long only. Size 01 with destination mode 001 is not a
 * MOVE either (An is not a MOVE destination), so the MC68000 takes the
 * illegal-instruction exception at the opcode word. */
static void check_illegal(uint16_t opcode)
{
    M68KInstr out[2];
    decode_both(opcode, out);
    for (int i = 0; i < 2; i++) {
        const char *name = i == 0 ? "m68k_decode" : "m68k_decode_68000";
        expect(out[i].mnemonic != MN_MOVEA && out[i].mnemonic != MN_MOVE,
               name, opcode, "decoded as a register move");
        expect(out[i].mnemonic == MN_OTHER, name, opcode, "not MN_OTHER");
        expect(out[i].byte_length == 2 && out[i].word_count == 1, name, opcode,
               "consumed extension words");
        expect(m68k_validate(&out[i], NULL) != M68K_LEGAL, name, opcode,
               "validator accepted it");
    }
}

static void check_move(uint16_t opcode, M68KMnemonic mnemonic, M68KSize size,
                       int reg, uint32_t byte_length)
{
    M68KInstr out[2];
    decode_both(opcode, out);
    for (int i = 0; i < 2; i++) {
        const char *name = i == 0 ? "m68k_decode" : "m68k_decode_68000";
        expect(out[i].mnemonic == mnemonic, name, opcode, "wrong mnemonic");
        expect(out[i].size == size, name, opcode, "wrong size");
        if (mnemonic == MN_MOVEA)
            expect(out[i].reg == reg, name, opcode, "wrong destination register");
        expect(out[i].byte_length == byte_length, name, opcode, "wrong length");
        expect(m68k_validate(&out[i], NULL) == M68K_LEGAL, name, opcode,
               "validator rejected it");
    }
}

int main(void)
{
    /* move.b d0,a1 */
    check_illegal(0x1240);
    /* move.b (xxx).W,a0 and move.b #imm,a7: no extension words consumed */
    check_illegal(0x1078);
    check_illegal(0x1E7C);
    /* Every source EA and destination register of the $1x4x pattern. */
    for (unsigned w = 0x1000; w <= 0x1FFF; w++) {
        if ((w & 0xF1C0) == 0x1040)
            check_illegal((uint16_t)w);
    }

    /* Controls: the legal neighbours keep their decode. */
    check_move(0x3240, MN_MOVEA, M68K_SIZE_W, 1, 2);   /* movea.w d0,a1 */
    check_move(0x2240, MN_MOVEA, M68K_SIZE_L, 1, 2);   /* movea.l d0,a1 */
    check_move(0x3278, MN_MOVEA, M68K_SIZE_W, 1, 4);   /* movea.w (xxx).W,a1 */
    check_move(0x2E7C, MN_MOVEA, M68K_SIZE_L, 7, 6);   /* movea.l #imm,a7 */
    check_move(0x1200, MN_MOVE, M68K_SIZE_B, -1, 2);   /* move.b d0,d1 */
    check_move(0x1280, MN_MOVE, M68K_SIZE_B, -1, 2);   /* move.b d0,(a1) */

    if (failures) {
        fprintf(stderr, "%u of %u decoder checks failed\n", failures, checks);
        return 1;
    }
    printf("%u decoder checks passed\n", checks);
    return 0;
}
