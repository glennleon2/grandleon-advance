"""Run the ROM-derived Wait-menu enemy segment fixture on emulated ARM."""

import struct
import toolpath  # noqa: F401
from arm_program import build_program
from roms import snes_rom
from emulator_test import ROOT
from gba_oracle import GbaOracle


def main():
    root = ROOT / "build/battle-wait-move-test"
    root.mkdir(exist_ok=True)
    source = root / "test.c"
    original = snes_rom().read_bytes()
    sine = original[0xF900:0xFD00:4]
    source.write_text(
        """#include <stdint.h>\n#include "battle_anim.h"\nvoid *memset(void *p,int v,unsigned n){unsigned char *q=p;while(n--)*q++=(unsigned char)v;return p;}\nconst uint8_t ct_battle_move_sine[256]={"""
        + ",".join(map(str, sine))
        + """};
void test(void){volatile uint32_t *out=(void*)0x02000000;CtBattleEnemyMove m={0};EventActor a={0};unsigned i;
 m.base_x=168;m.base_y=83;m.period=2;m.step=1;m.divider=1;m.active=1;m.cadence=7;a.x=168;a.y=83;
 for(i=0;i<15;i++){unsigned phase=i==14?0:(i+2)/2,dx=i==14?7:(i+2)/2-1;battle_anim_enemy_step(&m,&a);if(m.phase!=phase||a.x!=168+dx||a.y!=83||m.cadence!=7){out[1]=i;out[2]=m.phase;out[3]=a.x;out[0]=0xdead0001;for(;;);}}
 out[0]=0x600d600d;for(;;);}
"""
    )
    rom = build_program(root, [source, "src/battle/battle_anim.c"])
    with GbaOracle(rom) as o:
        o.run(20)
        result = struct.unpack("<4I", o.read(0x02000000, 16))
    print("GBA Wait movement result:", *[hex(x) for x in result])
    assert result[0] == 0x600D600D, result


if __name__ == "__main__":
    main()
