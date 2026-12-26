// Headless helper for the original Chrono Trigger SNES program in Ghidra.
// Run through scripts/ghidra-snes.ps1; it passes "out=<file>" plus a command:
//   seed                         disassemble the reset vector (emulation mode)
//   dump <addr> [m] [x] [count]  disassemble from addr with the given M/X flags
//                                (1 = 8-bit, default 1 1), print the listing and
//                                the decompiled function containing addr
//   xrefs <addr>                 list references to addr
//   label <addr> <name>          name an address; the project keeps it
// Addresses accept C0FF00, $C0:FF00 or 0xC0FF00 in the 24-bit bus space.
// @category ChronoTrigger
import java.io.PrintWriter;
import java.math.BigInteger;
import java.nio.file.Files;
import java.nio.file.Path;

import ghidra.app.cmd.disassemble.DisassembleCommand;
import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileResults;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.address.AddressSet;
import ghidra.program.model.lang.Register;
import ghidra.program.model.lang.RegisterValue;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.Instruction;
import ghidra.program.model.symbol.Reference;
import ghidra.program.model.symbol.SourceType;

public class CtSnes extends GhidraScript {
    private PrintWriter out;

    @Override
    protected void run() throws Exception {
        String[] args = getScriptArgs();
        if (args.length < 2 || !args[0].startsWith("out=")) {
            throw new IllegalArgumentException("usage: out=<file> seed|dump|xrefs|label ...");
        }
        out = new PrintWriter(Files.newBufferedWriter(Path.of(args[0].substring(4))));
        try {
            switch (args[1]) {
                case "seed" -> seed();
                case "dump" -> dump(parse(arg(args, 2, null)), flag(arg(args, 3, "1")),
                        flag(arg(args, 4, "1")), Integer.parseInt(arg(args, 5, "64")),
                        arg(args, 6, "-"), arg(args, 7, "-"));
                case "xrefs" -> xrefs(parse(arg(args, 2, null)));
                case "label" -> label(parse(arg(args, 2, null)), arg(args, 3, null));
                default -> throw new IllegalArgumentException("unknown command " + args[1]);
            }
        } finally {
            out.close();
        }
    }

    private static String arg(String[] args, int index, String fallback) {
        if (index < args.length) return args[index];
        if (fallback == null) throw new IllegalArgumentException("missing argument " + index);
        return fallback;
    }

    private static int flag(String value) {
        if (!value.equals("0") && !value.equals("1")) throw new IllegalArgumentException("M/X flags are 0 or 1");
        return Integer.parseInt(value);
    }

    private Address parse(String text) {
        String hex = text.replace("$", "").replace(":", "").replaceFirst("^0[xX]", "");
        return currentProgram.getAddressFactory().getDefaultAddressSpace().getAddress(Long.parseLong(hex, 16));
    }

    private void setContext(Address start, int m, int x, int e) throws Exception {
        var context = currentProgram.getProgramContext();
        Register base = context.getBaseContextRegister();
        RegisterValue value = new RegisterValue(base)
                .assign(currentProgram.getRegister("ctx_MF"), BigInteger.valueOf(m))
                .assign(currentProgram.getRegister("ctx_XF"), BigInteger.valueOf(x))
                .assign(currentProgram.getRegister("ctx_EF"), BigInteger.valueOf(e));
        context.setRegisterValue(start, start, value);
    }

    private void disassembleFrom(Address start, int m, int x, int e) throws Exception {
        if (getInstructionAt(start) == null) {
            clearListing(start);
            setContext(start, m, x, e);
            new DisassembleCommand(start, null, true).applyTo(currentProgram, monitor);
        }
        if (getFunctionContaining(start) == null && getInstructionAt(start) != null) {
            createFunction(start, null);
        }
    }

    private void seed() throws Exception {
        Address vector = parse("00FFFC");
        int target = (getByte(vector) & 0xFF) | ((getByte(vector.add(1)) & 0xFF) << 8);
        Address reset = parse(String.format("C0%04X", target));
        disassembleFrom(reset, 1, 1, 1);
        createLabel(reset, "reset", true, SourceType.USER_DEFINED);
        out.printf("reset vector -> %s%n", reset);
        listing(reset, 32);
    }

    private void dump(Address start, int m, int x, int count, String dp, String dbr) throws Exception {
        disassembleFrom(start, m, x, 0);
        // Known direct page / data bank values at entry let the decompiler fold
        // DP-relative and absolute operands into fixed addresses.
        setEntryRegister(start, "DP", dp);
        setEntryRegister(start, "DBR", dbr);
        listing(start, count);
        Function function = getFunctionContaining(start);
        if (function == null) {
            out.println("\n(no function at this address)");
            return;
        }
        DecompInterface decompiler = new DecompInterface();
        try {
            decompiler.openProgram(currentProgram);
            DecompileResults results = decompiler.decompileFunction(function, 120, monitor);
            out.printf("%n// decompiled %s @ %s (65816 decompilation is approximate)%n", function.getName(), function.getEntryPoint());
            out.println(results.decompileCompleted() ? results.getDecompiledFunction().getC() : "// " + results.getErrorMessage());
        } finally {
            decompiler.dispose();
        }
    }

    private void setEntryRegister(Address start, String name, String hex) throws Exception {
        if (hex.equals("-")) return;
        Function function = getFunctionContaining(start);
        Address entry = function == null ? start : function.getEntryPoint();
        BigInteger value = new BigInteger(hex.replace("$", "").replaceFirst("^0[xX]", ""), 16);
        currentProgram.getProgramContext().setValue(currentProgram.getRegister(name), entry, entry, value);
    }

    private void listing(Address start, int count) {
        Instruction instruction = getInstructionAt(start);
        for (int i = 0; i < count && instruction != null; i++) {
            var symbol = getSymbolAt(instruction.getAddress());
            if (symbol != null) out.printf("%s:%n", symbol.getName());
            StringBuilder bytes = new StringBuilder();
            try {
                for (byte b : instruction.getBytes()) bytes.append(String.format("%02X ", b & 0xFF));
            } catch (Exception ignored) {
                bytes.append("?? ");
            }
            out.printf("  %s  %-12s %s%n", instruction.getAddress(), bytes, instruction);
            // Stop at the first gap so unrelated code is not printed as a continuation.
            Address next = instruction.getMaxAddress().next();
            instruction = next == null ? null : getInstructionAt(next);
        }
    }

    private void xrefs(Address target) {
        for (Reference reference : getReferencesTo(target)) {
            Function from = getFunctionContaining(reference.getFromAddress());
            out.printf("%s %s %s%n", reference.getFromAddress(), reference.getReferenceType(),
                    from == null ? "" : from.getName());
        }
    }

    private void label(Address address, String name) throws Exception {
        createLabel(address, name, true, SourceType.USER_DEFINED);
        out.printf("%s = %s%n", address, name);
    }
}
