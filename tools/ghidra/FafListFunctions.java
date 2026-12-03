// Headless Ghidra post-script: write every function's entry and body size to the file named
// by the FAF_OUT environment variable ("addr<TAB>size<TAB>name"). Ghidra 12 rejected a
// file path given as a script argument ("Invalid choice"), so it comes from the environment.
// (Named Faf* because Ghidra ships its own ListFunctions.java, which wins.)
// Used by tools/ghidra/run.sh for the discovery cross-check (tools/ghcheck.py).
import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.Function;
import java.io.PrintWriter;

public class FafListFunctions extends GhidraScript {
    @Override
    public void run() throws Exception {
        String out = System.getenv("FAF_OUT");
        try (PrintWriter w = new PrintWriter(out)) {
            for (Function f : currentProgram.getFunctionManager().getFunctions(true)) {
                w.printf("%08x\t%d\t%s%n", f.getEntryPoint().getOffset(),
                         f.getBody().getNumAddresses(), f.getName());
            }
        }
    }
}
