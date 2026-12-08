// SPDX-License-Identifier: MPL-2.0
package org.wwhdrecomp.wwhd;

import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * The rules of the game's Settings > Randomizer list on the phone: which randomized game a build record plays, and what
 * has to change before one is removed (AndroidGame.releaseRandomized), and the setup job that belongs to the chosen game
 * (AndroidGame.followChoice). No Android classes, so the rules are tested on the
 * desktop (tools/android/RandomizedGamesTest.java).
 *
 * The phone keeps the games like the desktop's setup (<storage>/randomizer/seeds.json and seeds/<id>), but its choice and
 * its builds are its own: active.json is the game the next start plays, previous.json the one before it, normal.json the
 * newest build of the game as it is; setup.json names the setup job that the next update or rebuild runs again: the
 * chosen game's own one, so that an update keeps the choice. A build stays only while one of these names its job (SetupJobCleanup).
 */
public final class RandomizedGames {
    private RandomizedGames() {}

    public static final String NORMAL = "vanilla";
    private static final Pattern ID = Pattern.compile("[0-9a-f]{16}");
    private static final Pattern LIBRARY = Pattern.compile("jobs/([0-9a-f]{32})/.+");
    private static final Pattern FILES = Pattern.compile("randomizer/seeds/([0-9a-f]{16})/out");

    public static boolean id(String text) { return text != null && ID.matcher(text).matches(); }

    /** The game a record's "randomizer_files" names; null: the game as it is (or no record). */
    public static String seedOf(String randomizerFiles) {
        if (randomizerFiles == null) return null;
        Matcher m = FILES.matcher(randomizerFiles);
        return m.matches() ? m.group(1) : null;
    }

    /** The setup job that made a record's "library"; null: none. */
    public static String jobOf(String library) {
        if (library == null) return null;
        Matcher m = LIBRARY.matcher(library);
        return m.matches() ? m.group(1) : null;
    }

    /** Setup's selected job and the jobs it could work on instead (null: none that can run). */
    public static final class Jobs {
        public String current;             // setup.json
        public String state = "";          // its host.json
        public boolean updating;           // its run is an update or a rebuild of a finished setup, not a game asked for
        public boolean idle;               // setup does not work on it
        public boolean currentRandomized;  // it makes or imports a randomized game
        public String chosen;              // the job of the game the next start plays
        public boolean chosenRandomized;
        public String normal;              // the job of the game as it is
        public boolean randomizerRefused;  // the chosen game version plays no randomized game (GameVersion)
    }

    /** The job setup has to select before it updates or builds again, or null (it stays): the chosen game's own one, the
     *  game as it is where no randomized game is played. A job the player asked for that is not finished (a new game, a
     *  new randomized game: chosen, running, paused, failed) stays. */
    public static String follow(Jobs j) {
        if (j.current == null || !j.idle) return null;
        String target = j.chosenRandomized && j.randomizerRefused ? j.normal : j.chosen;
        if (target == null || target.equals(j.current)) return null;
        boolean finished = "complete".equals(j.state) || j.updating;
        return finished || (j.randomizerRefused && j.currentRandomized) ? target : null;
    }

    /** What the records say; games by their id, null for none or the game as it is. */
    public static final class Records {
        public String active, previous;
        public boolean normalReady;  // normal.json is a build of the game as it is that can start
        public boolean setupBusy;    // setup works on its current job
        public String jobSeed;       // the game the current setup job made
        public String otherJob;      // the job of the game chosen after the removal (the game as it is, or the chosen one)
    }

    /** What has to change first; refusal: why the game stays instead. */
    public static final class Plan {
        public String refusal;
        public boolean playNormal, forgetPrevious, selectOtherJob;
    }

    public static Plan remove(String id, Records r) {
        Plan plan = new Plan();
        if (!id(id)) plan.refusal = "That is not a randomized game's id.";
        else if (r.setupBusy) plan.refusal = "Setup is running: wait for it, or pause it in the setup screen.";
        else if (id.equals(r.active) && !r.normalReady)
            plan.refusal = "It is the game the next start plays, and the game as it is has no build to play instead: start the setup with your game.";
        else if (id.equals(r.jobSeed) && r.otherJob == null)
            plan.refusal = "The phone's setup would make it again with its next update, and has no other setup to go back to: start the setup with your game.";
        if (plan.refusal != null) return plan;
        plan.playNormal = id.equals(r.active);
        plan.forgetPrevious = id.equals(r.previous);
        plan.selectOtherJob = id.equals(r.jobSeed);
        return plan;
    }
}
