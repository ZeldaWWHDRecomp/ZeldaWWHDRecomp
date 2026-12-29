package org.wwhdrecomp.gamepad;

import java.net.NoRouteToHostException;
import java.net.PortUnreachableException;
import java.net.UnknownHostException;

/** What the player reads when a connection fails or pairing goes wrong: what to check, not the error's text. */
final class Messages {
    private Messages() {}

    enum Problem { NOT_FOUND, NO_NETWORK, NO_ANSWER, BLOCKED, NEWER_GAME, OLDER_GAME, OTHER }

    static Problem problem(Throwable e) {
        if (e instanceof UnknownHostException) return Problem.NOT_FOUND;
        if (e instanceof PortUnreachableException) return Problem.BLOCKED;
        if (e instanceof NoRouteToHostException) return Problem.NO_ANSWER;
        String m = String.valueOf(e.getMessage());
        if (m.contains("ENETUNREACH") || m.contains("Network is unreachable")) return Problem.NO_NETWORK;
        if (m.contains("EHOSTUNREACH") || m.contains("No route to host")) return Problem.NO_ANSWER;
        return Problem.OTHER;
    }

    /** detail: the error's own text, shown only when the problem is not one of the known ones; the game's protocol
     *  version for NEWER_GAME and OLDER_GAME */
    static String failed(Problem p, String host, int port, String detail) {
        return switch (p) {
            case NOT_FOUND -> "Cannot find " + host + ". Check the address; the computer's IP address (as 192.168.1.20) works too.";
            case NO_NETWORK -> "This phone is not on a network. Join the computer's Wi-Fi.";
            case NO_ANSWER -> host + " is not answering. Is the computer awake and on the same Wi-Fi as this phone? "
                    + "Is the game running, with the phone GamePad on (Settings > Controls)?";
            case BLOCKED -> host + " is there, but the game does not answer on UDP port " + port + ". Is the game running, "
                    + "with the phone GamePad on (Settings > Controls)? Does the computer's firewall allow UDP port " + port + "?";
            case NEWER_GAME -> "The game uses a newer GamePad protocol (version " + detail + "). Update this app.";
            case OLDER_GAME -> "The game uses an older GamePad protocol (version " + detail + "). Update the game.";
            case OTHER -> host + ": " + detail;
        };
    }

    /** after the link's status: the pad was not lost, a controller took its place */
    static String padNote(boolean padHidden, boolean controller) {
        return padHidden && controller ? " - on-screen pad hidden while a controller is attached" : "";
    }

    /** the pairing states (GamePadLink.State) */
    static String pairing(GamePadLink.State s, String host, int attempts) {
        return switch (s) {
            case WRONG_CODE -> "Wrong code: " + attempts + (attempts == 1 ? " try" : " tries") + " left. Type the code "
                    + host + " shows.";
            case NO_CODE -> "That code expired or was used up (or another phone is pairing). Tap New code for a new one; "
                    + "it can take up to 30 seconds.";
            case CHECKING -> "Checking the code";
            case UNANSWERED -> "No answer to the code yet. Tap Done to send it again.";
            default -> "Type the 6-digit code " + host + " shows.";
        };
    }
}
