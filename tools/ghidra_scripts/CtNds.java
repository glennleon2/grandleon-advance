// Focused static ARM/Thumb inspection of extracted DS code. No target execution.
// @category ChronoTrigger
import java.io.PrintWriter;
import java.math.BigInteger;
import java.nio.file.Files;
import java.nio.file.Path;
import ghidra.app.cmd.disassemble.DisassembleCommand;
import ghidra.app.decompiler.DecompInterface;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;
import ghidra.program.model.lang.Register;

public class CtNds extends ghidra.app.script.GhidraScript {
    private Address addr(String text) {
        return currentProgram.getAddressFactory().getDefaultAddressSpace()
            .getAddress(Long.parseUnsignedLong(text.replaceFirst("^0[xX]", ""), 16));
    }
    @Override
    protected void run() throws Exception {
        String[] args = getScriptArgs();
        if (args.length < 2) throw new IllegalArgumentException("output-file function-address ...");
        try (PrintWriter out = new PrintWriter(Files.newBufferedWriter(Path.of(args[0])))) {
            out.println("Static Ghidra ARM output; pseudocode is generated, not original source.");
            out.println("Program: " + currentProgram.getExecutablePath());
            DecompInterface decompiler = new DecompInterface();
            decompiler.openProgram(currentProgram);
            try {
                for (int i = 1; i < args.length; i++) {
                    boolean thumb = args[i].endsWith("t");
                    Address start = addr(thumb ? args[i].substring(0, args[i].length()-1) : args[i]);
                    Register mode = currentProgram.getRegister("TMode");
                    if (getInstructionAt(start) == null) {
                        currentProgram.getProgramContext().setValue(mode, start, start,
                            thumb ? BigInteger.ONE : BigInteger.ZERO);
                        new DisassembleCommand(start, null, true).applyTo(currentProgram, monitor);
                    }
                    Function function = getFunctionAt(start);
                    if (function == null && getInstructionAt(start) != null) function = createFunction(start, null);
                    out.println("\n=== " + start + " ===");
                    if (function == null) { out.println("Function unavailable"); continue; }
                    out.println("Body: " + function.getBody());
                    var result = decompiler.decompileFunction(function, 45, monitor);
                    if (result.decompileCompleted() && result.getDecompiledFunction() != null)
                        out.println(result.getDecompiledFunction().getC());
                    else out.println("Decompiler: " + result.getErrorMessage());
                    var instructions = currentProgram.getListing().getInstructions(function.getBody(), true);
                    while (instructions.hasNext()) {
                        var instruction = instructions.next();
                        out.println(instruction.getAddress() + " " + instruction);
                    }
                }
            } finally { decompiler.dispose(); }
        }
    }
}
