"""Test-only, resumable execution of the original Epoch scaling leaf.

This shares the bounded instruction implementation used by the ROM math tests.
It is never linked into a cartridge. In particular, checkpoints are instruction
boundaries, rather than treating a scaler call as instantaneous.
"""

import ast
import inspect
import textwrap

import toolpath  # noqa: F401
from snes_leaf import Leaf, ProjectionLeaf, ROM


def _steps():
    tree = ast.parse(textwrap.dedent(inspect.getsource(Leaf.run)))
    method = tree.body[0]
    method.name = "steps"
    method.args.args = method.args.args[:1]
    method.args.defaults = []
    for node in ast.walk(method):
        if isinstance(node, ast.Assign) and any(
            isinstance(t, ast.Name) and t.id == "modes" for t in node.targets
        ):
            for opcode, kind, mode in ((0xEF, "sbc", "long"), (0x4D, "eor", "abs")):
                node.value.keys.append(ast.Constant(opcode))
                node.value.values.append(
                    ast.Tuple([ast.Constant(kind), ast.Constant(mode)], ast.Load())
                )
        if isinstance(node, ast.If) and ast.unparse(node.test) == "op in modes":
            for statement in ast.walk(node):
                if (
                    isinstance(statement, ast.Assign)
                    and isinstance(statement.value, ast.Call)
                    and ast.unparse(statement.value) == "self.read(addr, width)"
                ):
                    statement.value = ast.IfExp(
                        ast.Compare(
                            ast.Name("kind", ast.Load()), [ast.Eq()], [ast.Constant("sta")]
                        ),
                        ast.Constant(0),
                        statement.value,
                    )
    # Keep only the loop: the caller sets the entry PC and the return address.
    loop = next(node for node in method.body if isinstance(node, ast.For))
    method.body = method.body[method.body.index(loop) :]
    # The caller picks its own checkpoints, so the loop yields before each
    # instruction in place of its stop and observer checks.
    fetch = next(i for i, node in enumerate(loop.body) if isinstance(node, ast.Assign))
    loop.body = [ast.Expr(ast.Yield(ast.Constant(None)))] + loop.body[fetch:]
    loop.iter = ast.Call(ast.Name("range", ast.Load()), [ast.Constant(2_000_000)], [])
    # MVN is interruptible between bytes. Its PC remains on the opcode while
    # A counts down, so an atomic host copy loses valid VBlank checkpoints.
    for node in ast.walk(tree):
        if isinstance(node, ast.If) and ast.unparse(node.test) == "op == 84":
            node.body = ast.parse("""dest=self.next();source=self.next()
return_pc=self.pc
self.db=dest
while True:
    self.write(dest*65536+self.y,self.read(source*65536+self.x,8),8)
    self.x=(self.x+1)&65535;self.y=(self.y+1)&65535
    self.a=(self.a-1)&65535
    if self.a==65535:break
    self.pc=ip
    yield None
self.pc=return_pc
""").body
    # A bounded NMI timing probe also needs the vector trampoline and RTI.
    for node in ast.walk(tree):
        if isinstance(node, ast.If) and node.orelse and isinstance(node.orelse[0], ast.Raise):
            extension = ast.parse("""if op==0x5c:
    destination=self.next(16)|(self.next()<<16)
    self.bank=destination>>16;self.pc=destination&65535
elif op==0x40:
    self.p=self.pop(8);self.pc=self.pop(16);self.bank=self.pop(8)
    self.did_rti=True
elif op==0x58:
    self.p&=~4
else:
    pass
""").body[0]
            tail = extension
            while isinstance(tail.orelse[0], ast.If):
                tail = tail.orelse[0]
            tail.orelse = node.orelse
            node.orelse = [extension]
    scope = {}
    exec(compile(ast.fix_missing_locations(tree), __file__, "exec"), scope)
    return scope["steps"]


class EpochScaleLeaf(ProjectionLeaf):
    steps = _steps()

    def read(self, address, width=16):
        if address == 0x2180 and width == 16 and self.db != 0x7F:
            # A 16-bit LDA reads consecutive B-bus registers. $2181 is
            # write-only/open bus, so only $2180 advances the WRAM pointer.
            # Entry6 sign-extends the low byte immediately after this read.
            return super().read(address, 8) | 0x2100
        return super().read(address, width)

    def next(self, width=8):
        if self.bank == 0:
            value = self.mem[self.pc] if self.pc < 0x2000 else ROM[self.pc]
            self.pc = (self.pc + 1) & 65535
            if width == 16:
                value |= self.next() << 8
            return value
        return super().next(width)

    @classmethod
    def snapshot(cls, wram, registers):
        c = cls(wram[:65536])
        c.bank7f[:] = wram[65536:]
        for key, name in (
            ("pb", "bank"),
            ("db", "db"),
            ("p", "p"),
            ("a", "a"),
            ("d", "dp"),
            ("s", "s"),
            ("x", "x"),
            ("y", "y"),
            ("pc", "pc"),
        ):
            setattr(c, name, registers[key])
        # $00:FF10 is the real NMI-vector trampoline, not the interrupted PC.
        # At that boundary hardware has already pushed P, PC and PB.
        if c.bank == 0 and c.pc == 0xFF10:
            c.p = c.pop(8)
            c.pc = c.pop(16)
            c.bank = c.pop(8)
        return c

    def checkpoint(self):
        return (self.bank, self.pc, self.a, self.x, self.y, self.p, self.db, self.dp, self.s)

    def opcode(self):
        if self.bank == 0:
            return self.mem[self.pc] if self.pc < 0x2000 else ROM[self.pc]
        return self.mem[self.pc] if self.bank == 0x7E else ROM[(self.bank - 0xC0) * 65536 + self.pc]

    def work_cycles(self):
        """Master-clock costs of the bounded C3/0307 instruction subset.

        FastROM instruction bytes cost 6 clocks; WRAM data bytes cost 8.
        Internal CPU cycles cost 6. This excludes NMI, HDMA and refresh;
        callers must not interpret it as the total frame budget.
        """
        op = self.opcode()
        fetch = 8 if self.bank == 0x7E else 6
        m = 1 if self.p & 0x20 else 2
        x = 1 if self.p & 0x10 else 2
        if op in (0xA5, 0x85, 0x65, 0xE5, 0xC5, 0x64):
            return 2 * fetch + m * 8
        if op in (0xA4, 0xA6, 0x84, 0x86):
            return 2 * fetch + x * 8
        if op in (0x46, 0xC6):
            return 2 * fetch + 2 * m * 8 + 6
        if op in (0xA9, 0x69, 0xE9, 0x29):
            return (1 + m) * fetch
        if op == 0xA2:
            return (1 + x) * fetch
        if op in (0xC2, 0xE2):
            return 2 * fetch + 6
        if op == 0xEB:
            return fetch + 12
        if op == 0xB1:
            return 2 * fetch + 16 + 6 + m * 8
        if op in (0x99, 0x9E):
            return 3 * fetch + 6 + m * 8
        if op == 0x54:
            return 3 * fetch + 12 + 16
        if op == 0x4C:
            return 3 * fetch
        if op == 0xAD:
            return 3 * fetch + m * 8
        if op in (0x0B, 0xF4):
            return (3 if op == 0xF4 else 1) * fetch + 16 + (0 if op == 0xF4 else 6)
        if op == 0x2B:
            return fetch + 12 + 16
        if op == 0xAB:
            return fetch + 12 + 8
        if op == 0x20:
            return 3 * fetch + 6 + 16
        if op == 0x6B:
            return fetch + 12 + 24
        if op == 0x60:
            return fetch + 18 + 16
        if op in (0xF0, 0xD0, 0x30):
            take = (
                bool(self.p & 2)
                if op == 0xF0
                else not self.p & 2
                if op == 0xD0
                else bool(self.p & 128)
            )
            return 2 * fetch + 6 * bool(take)
        if op in (0xAA, 0xA8, 0x8A, 0x98, 0x9B, 0xC8, 0x18, 0x38, 0x2A, 0x4A, 0x5B):
            return fetch + 6
        raise ValueError("Uncosted scaler opcode", hex(self.bank), hex(self.pc), hex(op))
