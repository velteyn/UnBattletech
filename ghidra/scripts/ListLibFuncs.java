// List every function: name, entry, namespace, symbol source. Spot library hits.
// @category FunctionID
import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.FunctionIterator;

public class ListLibFuncs extends GhidraScript {
    @Override
    protected void run() throws Exception {
        FunctionIterator it = currentProgram.getFunctionManager().getFunctions(true);
        int n = 0;
        while (it.hasNext()) {
            Function f = it.next();
            String ns = f.getParentNamespace() == null ? ""
                    : f.getParentNamespace().getName();
            println(f.getName() + " @ " + f.getEntryPoint() + " ns=[" + ns
                    + "] src=" + f.getSymbol().getSource());
            n++;
        }
        println("TOTAL-FUNCTIONS " + n);
    }
}
