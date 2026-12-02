// SPDX-License-Identifier: MPL-2.0
// Settings > Randomizer's list on the phone (RandomizedGames): the game a build record plays, and what has to change
// before one is removed, so that no record names a game that is gone.
import org.wwhdrecomp.wwhd.RandomizedGames;

public final class RandomizedGamesTest {
    static void check(boolean ok, String what) { if (!ok) throw new AssertionError(what); }
    static final String A = "0123456789abcdef", B = "fedcba9876543210";

    static RandomizedGames.Records records(String active, String previous, String jobSeed) {
        RandomizedGames.Records r = new RandomizedGames.Records();
        r.active = active;
        r.previous = previous;
        r.jobSeed = jobSeed;
        r.normalReady = true;
        r.otherJob = "job";
        return r;
    }
    static void plan(RandomizedGames.Plan p, boolean playNormal, boolean forgetPrevious, boolean selectOtherJob, String what) {
        check(p.refusal == null && p.playNormal == playNormal && p.forgetPrevious == forgetPrevious &&
              p.selectOtherJob == selectOtherJob, what);
    }

    static RandomizedGames.Jobs jobs(String current, String state, boolean updating, String chosen) {
        RandomizedGames.Jobs j = new RandomizedGames.Jobs();
        j.current = current;
        j.state = state;
        j.updating = updating;
        j.idle = true;
        j.chosen = chosen;
        j.normal = "normal";
        return j;
    }

    /** the job setup works on for an update (RandomizedGames.follow) */
    static void follow() {
        String job = "0123456789abcdef0123456789abcde" + "f";
        check(job.equals(RandomizedGames.jobOf("jobs/" + job + "/checkpoints/link/libmain.so")), "a record's job");
        for (String other : new String[] {null, "", "jobs/" + job, "jobs/../" + job + "/x", "/jobs/" + job + "/x"})
            check(RandomizedGames.jobOf(other) == null, "no job: " + other);

        check(RandomizedGames.follow(jobs("seed", "complete", false, "seed")) == null, "the chosen game's own job stays");
        check("normal".equals(RandomizedGames.follow(jobs("seed", "complete", false, "normal"))), "the game as it is was chosen");
        check("seed".equals(RandomizedGames.follow(jobs("other", "complete", true, "seed"))), "another randomized game was chosen");
        for (String state : new String[] {"running", "paused", "failed", "preparing"}) {
            check("normal".equals(RandomizedGames.follow(jobs("seed", state, true, "normal"))), "its update, " + state);
            check(RandomizedGames.follow(jobs("new", state, false, "normal")) == null, "a game the player asked for, " + state);
        }
        check(RandomizedGames.follow(jobs("new", "selected", false, "normal")) == null, "a game dump just chosen");
        RandomizedGames.Jobs busy = jobs("seed", "complete", false, "normal");
        busy.idle = false;
        check(RandomizedGames.follow(busy) == null, "setup works on it");
        check(RandomizedGames.follow(jobs("seed", "complete", false, null)) == null, "the chosen game has no job that can run");
        check(RandomizedGames.follow(jobs(null, "", false, "normal")) == null, "no setup on the phone");

        // the decomp version is chosen: no randomized game is built
        RandomizedGames.Jobs decomp = jobs("seed", "complete", false, "seed");
        decomp.chosenRandomized = decomp.currentRandomized = decomp.randomizerRefused = true;
        check("normal".equals(RandomizedGames.follow(decomp)), "the game as it is instead of the chosen one");
        decomp.state = "failed";
        check("normal".equals(RandomizedGames.follow(decomp)), "... also when its job did not finish");
        decomp.current = "normal";
        check(RandomizedGames.follow(decomp) == null, "... and its update is not taken for a changed choice");
        decomp.current = "seed";
        decomp.normal = null;
        check(RandomizedGames.follow(decomp) == null, "... nothing else there");
    }

    public static void main(String[] args) {
        follow();
        check(A.equals(RandomizedGames.seedOf("randomizer/seeds/" + A + "/out")), "a record's game");
        for (String other : new String[] {null, "", "randomizer/seeds/" + A, "randomizer/seeds/../" + A + "/out",
                "randomizer/seeds/" + A + "/out/..", "/randomizer/seeds/" + A + "/out", "randomizer/seeds/0123456789ABCDEF/out"})
            check(RandomizedGames.seedOf(other) == null, "not a game's files: " + other);

        plan(RandomizedGames.remove(A, records(null, null, null)), false, false, false, "nothing names it");
        plan(RandomizedGames.remove(A, records(B, null, B)), false, false, false, "another one is chosen and made last");
        plan(RandomizedGames.remove(A, records(A, null, A)), true, false, true, "chosen for the next start and made last");
        plan(RandomizedGames.remove(A, records(null, A, A)), false, true, true, "the one before the game as it is");
        plan(RandomizedGames.remove(A, records(B, A, B)), false, true, false, "the one before another game");

        RandomizedGames.Records r = records(A, null, A);
        r.setupBusy = true;
        check(RandomizedGames.remove(A, r).refusal != null, "setup is running");
        r = records(A, null, null);
        r.normalReady = false;
        check(RandomizedGames.remove(A, r).refusal != null, "chosen, and nothing to play instead");
        check(RandomizedGames.remove(B, r).refusal == null, "another one can still go");
        r = records(null, null, A);
        r.otherJob = null;
        check(RandomizedGames.remove(A, r).refusal != null, "setup would make it again");
        for (String id : new String[] {null, "", "vanilla", "../../save", A + "0", A.toUpperCase()})
            check(RandomizedGames.remove(id, records(null, null, null)).refusal != null, "no id: " + id);
        System.out.println("Randomized games: PASS");
    }
}
