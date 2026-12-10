// Attach every .fidb in a directory to the FunctionID manager (headless-safe).
// Usage (as analyzeHeadless -preScript, before auto-analysis runs):
//   -preScript AttachFidbs.java <fidb-dir> -scriptPath <this-dir>
// @category FunctionID
import ghidra.app.script.GhidraScript;
import ghidra.feature.fid.db.FidFileManager;
import java.io.File;

public class AttachFidbs extends GhidraScript {
    @Override
    protected void run() throws Exception {
        String[] args = getScriptArgs();
        if (args.length < 1) {
            printerr("usage: AttachFidbs <fidb-dir>");
            return;
        }
        File dir = new File(args[0]);
        File[] dbs = dir.listFiles((d, n) -> n.endsWith(".fidb"));
        if (dbs == null || dbs.length == 0) {
            printerr("no .fidb files in " + dir);
            return;
        }
        java.util.Arrays.sort(dbs);
        for (File db : dbs) {
            FidFileManager.getInstance().addUserFidFile(db);
            println("attached FidDb " + db.getName());
        }
    }
}
