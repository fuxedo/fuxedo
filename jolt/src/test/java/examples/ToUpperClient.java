package examples;

import bea.jolt.JoltRemoteService;
import bea.jolt.JoltSession;

public final class ToUpperClient {
    private ToUpperClient() {
    }

    public static void run(JoltSession session) {
        JoltRemoteService toupper = new JoltRemoteService("TOUPPER", session);
        toupper.setString("STRING", "hello world");
        toupper.call(null);
        String result = toupper.getStringDef("STRING", null);
        if (!"HELLO WORLD".equals(result)) {
            throw new AssertionError("TOUPPER returned " + result);
        }
        toupper.setString("STRING", "second call");
        toupper.call(null);
        if (!"SECOND CALL".equals(toupper.getStringDef("STRING", null))) {
            throw new AssertionError("TOUPPER reuse failed");
        }
        System.out.println("TOUPPER: PASS");
    }
}
