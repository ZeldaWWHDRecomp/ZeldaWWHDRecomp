package org.wwhdrecomp.gamepad;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

import java.io.IOException;
import java.net.NoRouteToHostException;
import java.net.PortUnreachableException;
import java.net.SocketException;
import java.net.UnknownHostException;
import org.junit.Test;

public final class MessagesTest {
    @Test public void failuresByCause() {
        assertEquals(Messages.Problem.NOT_FOUND, Messages.problem(new UnknownHostException("pc.local")));
        assertEquals(Messages.Problem.BLOCKED, Messages.problem(new PortUnreachableException()));
        assertEquals(Messages.Problem.NO_ANSWER, Messages.problem(new NoRouteToHostException()));
        // as Android's libcore words them
        assertEquals(Messages.Problem.NO_ANSWER, Messages.problem(new IOException("No route to host")));
        assertEquals(Messages.Problem.NO_ANSWER, Messages.problem(new SocketException("sendto failed: EHOSTUNREACH (No route to host)")));
        assertEquals(Messages.Problem.NO_NETWORK, Messages.problem(new SocketException("connect failed: ENETUNREACH (Network is unreachable)")));
        assertEquals(Messages.Problem.OTHER, Messages.problem(new IOException()));
    }

    @Test public void eachSaysWhatToCheck() {
        String none = Messages.failed(Messages.Problem.NO_ANSWER, "pc", 26770, "");
        assertTrue(none, none.startsWith("pc is not answering") && none.contains("awake") && none.contains("same Wi-Fi")
                && none.contains("game running"));
        String blocked = Messages.failed(Messages.Problem.BLOCKED, "pc", 26771, "");
        assertTrue(blocked, blocked.contains("firewall allow UDP port 26771") && blocked.contains("game running"));
        assertTrue(Messages.failed(Messages.Problem.NOT_FOUND, "pc.local", 26770, "").contains("Cannot find pc.local"));
        assertTrue(Messages.failed(Messages.Problem.NO_NETWORK, "pc", 26770, "").contains("Wi-Fi"));
        assertEquals("pc: odd", Messages.failed(Messages.Problem.OTHER, "pc", 26770, "odd"));
        assertEquals("The game uses a newer GamePad protocol (version 2). Update this app.",
                Messages.failed(Messages.Problem.NEWER_GAME, "pc", 26770, "2"));
        assertEquals("The game uses an older GamePad protocol (version 0). Update the game.",
                Messages.failed(Messages.Problem.OLDER_GAME, "pc", 26770, "0"));
    }

    @Test public void aControllerHidingThePadIsSaid() {
        assertEquals(" - on-screen pad hidden while a controller is attached", Messages.padNote(true, true));
        assertEquals("", Messages.padNote(false, true));   // shown again by a touch off the picture
        assertEquals("", Messages.padNote(true, false));   // hidden in Settings, no controller: the player knows
        assertEquals("", Messages.padNote(false, false));
    }

    @Test public void pairing() {
        assertEquals("Type the 6-digit code pc shows.", Messages.pairing(GamePadLink.State.ENTER_CODE, "pc", 3));
        assertEquals("Wrong code: 1 try left. Type the code pc shows.", Messages.pairing(GamePadLink.State.WRONG_CODE, "pc", 1));
        assertTrue(Messages.pairing(GamePadLink.State.WRONG_CODE, "pc", 2).startsWith("Wrong code: 2 tries left"));
        String expired = Messages.pairing(GamePadLink.State.NO_CODE, "pc", 0);
        assertTrue(expired, expired.contains("expired") && expired.contains("New code"));
        assertEquals("No answer to the code yet. Tap Done to send it again.",
                Messages.pairing(GamePadLink.State.UNANSWERED, "pc", 0));
    }
}
