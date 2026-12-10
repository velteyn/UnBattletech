// Rename functions from a CSV of file offsets (DiD EfRename pattern).
// Usage (headless): -postScript RenameFromCsv.java <names-ref.csv> -scriptPath ...
// Renames ONLY when a Ghidra function STARTS at the resolved address
// (entry-match enforced: mid-function labels are reported, never renamed).
// Reports: RENAMED / NOFUNCTION / ENTRY-MISMATCH / CONFLICT per row.
// @category FunctionID
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.FunctionManager;
import ghidra.program.model.mem.*;
import ghidra.program.model.symbol.SourceType;
import java.io.*;
import java.util.*;

public class RenameFromCsv extends GhidraScript {
    private Address addrForFileOffset(long fo) {
        Memory mem = currentProgram.getMemory();
        for (MemoryBlock b : mem.getBlocks()) {
            for (MemoryBlockSourceInfo si : b.getSourceInfos()) {
                Address a = si.locateAddressForFileOffset(fo);
                if (a != null) {
                    return a;
                }
            }
        }
        return null;
    }

    @Override
    protected void run() throws Exception {
        String[] args = getScriptArgs();
        if (args.length < 1) {
            printerr("usage: RenameFromCsv <names-ref.csv>");
            return;
        }
        FunctionManager fm = currentProgram.getFunctionManager();
        int renamed = 0, miss = 0;
        try (BufferedReader br = new BufferedReader(new FileReader(args[0]))) {
            String line;
            while ((line = br.readLine()) != null) {
                line = line.trim();
                if (line.isEmpty() || line.startsWith("#")) {
                    continue;
                }
                String[] parts = line.split(",", 3);
                long fo = Long.decode(parts[0].trim());
                String name = parts[1].trim();
                Address addr = addrForFileOffset(fo);
                if (addr == null) {
                    println("NOFILEMAP " + parts[0].trim() + " " + name);
                    miss++;
                    continue;
                }
                Function f = fm.getFunctionContaining(addr);
                if (f == null) {
                    println("NOFUNCTION " + parts[0].trim() + " " + name
                            + " @ " + addr);
                    miss++;
                    continue;
                }
                if (!f.getEntryPoint().equals(addr)) {
                    println("ENTRY-MISMATCH " + parts[0].trim() + " " + name
                            + " @ " + addr + " (function "
                            + f.getName() + " starts at "
                            + f.getEntryPoint() + ")");
                    miss++;
                    continue;
                }
                if (f.getName().equals(name)) {
                    println("ALREADY " + name + " @ " + addr);
                    continue;
                }
                try {
                    f.setName(name, SourceType.USER_DEFINED);
                    println("RENAMED " + name + " @ " + addr);
                    renamed++;
                }
                catch (Exception e) {
                    println("CONFLICT " + parts[0].trim() + " " + name
                            + " @ " + addr + ": " + e.getMessage());
                    miss++;
                }
            }
        }
        println("RENAME-SUMMARY renamed=" + renamed + " miss=" + miss);
    }
}
