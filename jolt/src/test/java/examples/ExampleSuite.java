package examples;

import bea.jolt.JoltSession;
import bea.jolt.JoltSessionAttributes;

public final class ExampleSuite {
    public static void main(String[] args) {
        String address = System.getenv("WSNADDR");
        if (address == null) {
            throw new IllegalArgumentException("WSNADDR is required");
        }
        JoltSessionAttributes attributes = new JoltSessionAttributes();
        attributes.setString(JoltSessionAttributes.APPADDRESS, address);
        attributes.setInt(JoltSessionAttributes.RECVTIMEOUT, 30);
        JoltSession session = new JoltSession(attributes, null, null, null, null);
        try {
            ToUpperClient.run(session);
            BankAppClient.run(session);
        } finally {
            session.endSession();
        }
        System.out.println("Java example suite: PASS");
    }
}
