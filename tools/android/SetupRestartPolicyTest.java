import org.wwhdrecomp.wwhd.SetupRestartPolicy;
import org.wwhdrecomp.wwhd.SetupRestartPolicy.Record;

/** Issue #999: setup runs Android ended are counted per stage; a compile end lowers the compiler processes; after
 *  three ends in a row setup stops restarting by itself with a message naming the stage. */
public final class SetupRestartPolicyTest {
    static void check(boolean ok, String what) { if (!ok) throw new AssertionError(what); }

    public static void main(String[] args) {
        Record first = SetupRestartPolicy.afterKill(null, "compile");
        check(first.kills == 1 && first.stage.equals("compile"), "first end");
        Record second = SetupRestartPolicy.afterKill(first, "compile");
        check(second.kills == 2, "same stage counts on");
        Record moved = SetupRestartPolicy.afterKill(second, "link");
        check(moved.kills == 1 && moved.stage.equals("link"), "another stage starts again at one");
        check(SetupRestartPolicy.afterKill(null, null).stage.isEmpty(), "unknown stage");
        Record third = SetupRestartPolicy.afterKill(second, "compile");
        check(!SetupRestartPolicy.stops(second) && SetupRestartPolicy.stops(third) && !SetupRestartPolicy.stops(null), "stops after three");
        check(SetupRestartPolicy.compileJobs(3, null) == 3 && SetupRestartPolicy.compileJobs(3, first) == 1, "one compiler after a compile end");
        check(SetupRestartPolicy.compileJobs(4, new Record("decomp", 1)) == 1, "the decomp build's compile too");
        check(SetupRestartPolicy.compileJobs(3, new Record("translate", 2)) == 3, "other stages keep their jobs");
        check(SetupRestartPolicy.exitReason(3).contains("memory") && SetupRestartPolicy.exitReason(99).contains("not known"), "reasons");
        String text = SetupRestartPolicy.message(third, "Compiling", SetupRestartPolicy.exitReason(3));
        check(text.contains("3 times") && text.contains("Compiling") && text.contains("low memory") && text.contains("Continue")
            && text.contains("No restrictions"), "message");
        check(SetupRestartPolicy.stageLine("compile", "complete", new long[] {161L << 20, 215L << 20})
            .equals("stage compile complete (peak memory so far: setup worker 161 MB, largest finished child 215 MB)"), "stage line");
        check(SetupRestartPolicy.stageLine("link", "running", null).equals("stage link running"), "stage line without memory");
        System.out.println("Setup restart policy: ends counted per stage, one compiler after a compile end, stop after three PASS");
    }
}
