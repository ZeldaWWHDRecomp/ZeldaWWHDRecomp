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
        r.normalJob = "job";
        return r;
    }
    static void plan(RandomizedGames.Plan p, boolean playNormal, boolean forgetPrevious, boolean selectNormalJob, String what) {
        check(p.refusal == null && p.playNormal == playNormal && p.forgetPrevious == forgetPrevious &&
              p.selectNormalJob == selectNormalJob, what);
    }

    public static void main(String[] args) {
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
        r.normalJob = null;
        check(RandomizedGames.remove(A, r).refusal != null, "setup would make it again");
        for (String id : new String[] {null, "", "vanilla", "../../save", A + "0", A.toUpperCase()})
            check(RandomizedGames.remove(id, records(null, null, null)).refusal != null, "no id: " + id);
        System.out.println("Randomized games: PASS");
    }
}
