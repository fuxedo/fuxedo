package bea.jolt;

import java.lang.reflect.Method;
import java.util.Arrays;

public final class FakeTransportTest {
    private static final class FakeTransport implements Transport {
        private boolean alive = true;
        private boolean inTransaction;
        private int commits;
        private int rollbacks;

        public void logon(JoltSessionAttributes attributes, String userName, String userRole,
                          String userPassword, String appPassword) {
            check(attributes.getStringDef(JoltSessionAttributes.APPADDRESS, null) != null,
                  "missing address");
        }

        public void endSession() { alive = false; }
        public boolean isAlive() { return alive; }

        public JoltDefinition lookup(String type, String name) {
            if (!JoltDefAttrs.SERVICE.equals(type)) return null;
            if (name.equals("TOUPPER") || name.equals("FAIL") || name.equals("TX")) {
                return new JoltDefinition(name, type);
            }
            return null;
        }

        public void call(JoltRemoteService service, Transaction transaction) {
            JoltMessage reply = new JoltMessage(service.getDefinition());
            if (service.getName().equals("TOUPPER")) {
                reply.setString("STRING", service.getInputs().getStringDef("STRING", "").toUpperCase());
                service.replaceOutputs(reply);
            } else if (service.getName().equals("FAIL")) {
                reply.setString("MESSAGE", "rejected");
                service.replaceOutputs(reply);
                service.setApplicationCode(42);
                throw new ApplicationException(service, 42);
            } else if (service.getName().equals("TX")) {
                reply.setString("STATE", transaction == null ? "NONE" : "ACTIVE");
                service.replaceOutputs(reply);
            }
        }

        public void begin(JoltTransaction transaction, int timeout) {
            check(!inTransaction && timeout == 30, "begin state");
            inTransaction = true;
        }

        public void commit(JoltTransaction transaction) {
            check(inTransaction, "commit state");
            inTransaction = false;
            commits++;
        }

        public void rollback(JoltTransaction transaction) {
            check(inTransaction, "rollback state");
            inTransaction = false;
            rollbacks++;
        }
    }

    private static void check(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }

    public static void main(String[] args) throws Exception {
        JoltMessage message = new JoltMessage();
        message.addString("NAME", "one");
        message.addString("NAME", "two");
        check(message.getOccurrenceCount("NAME") == 2, "add occurrences");
        message.setStringItem("NAME", 1, "changed");
        check(message.getStringItemDef("NAME", 1, null).equals("changed"), "indexed set");
        message.delete("NAME");
        check(message.getStringDef("NAME", null).equals("changed"), "delete first");
        message.setString("AMOUNT", "12");
        check(message.getIntDef("AMOUNT", 0) == 12, "type conversion");
        message.setBytes("DATA", new byte[] {1, 2, 3}, 2);
        check(Arrays.equals(message.getBytesDef("DATA", null), new byte[] {1, 2}),
              "binary length");

        JoltSessionAttributes attributes = new JoltSessionAttributes();
        attributes.setString(JoltSessionAttributes.APPADDRESS, "//unused:12345");
        FakeTransport transport = new FakeTransport();
        JoltSession session = new JoltSession(attributes, null, null, null, null, transport);

        JoltRemoteService upper = new JoltRemoteService("TOUPPER", session);
        upper.setString("STRING", "hello");
        upper.call(null);
        check(upper.getStringDef("STRING", null).equals("HELLO"), "call");
        upper.setString("STRING", "again");
        upper.call(null);
        check(upper.getStringDef("STRING", null).equals("AGAIN"), "reuse");
        upper.clear();
        check(upper.getStringDef("STRING", "empty").equals("empty"), "clear");

        boolean missing = false;
        try {
            new JoltRemoteService("MISSING", session);
        } catch (ServiceException error) {
            missing = error.getErrno() == JoltException.TPENOENT;
        }
        check(missing, "unknown service");

        JoltRemoteService reflected = new JoltRemoteService("TOUPPER", session);
        reflected.setString("STRING", "reflection");
        Method call = null;
        for (Method candidate : reflected.getClass().getMethods()) {
            if (candidate.getName().equals("call") && candidate.getParameterCount() == 1) {
                call = candidate;
                break;
            }
        }
        check(call != null, "call descriptor");
        call.invoke(reflected, new Object[] {null});
        check(reflected.getStringDef("STRING", null).equals("REFLECTION"), "reflective call");

        JoltRemoteService failure = new JoltRemoteService("FAIL", session);
        boolean applicationFailure = false;
        try {
            failure.call(null);
        } catch (ApplicationException error) {
            applicationFailure = error.getApplicationCode() == 42
                && error.getObject() == failure
                && failure.getStringDef("MESSAGE", null).equals("rejected");
        }
        check(applicationFailure, "application failure");

        JoltRemoteService transactional = new JoltRemoteService("TX", session);
        JoltTransaction transaction = new JoltTransaction(30, session);
        transactional.call(transaction);
        check(transactional.getStringDef("STATE", null).equals("ACTIVE"), "transaction call");
        boolean nested = false;
        try {
            new JoltTransaction(30, session);
        } catch (TransactionException error) {
            nested = true;
        }
        check(nested, "nested transaction");
        transaction.commit();
        check(transaction.getSession() == null && transport.commits == 1, "commit");
        JoltTransaction aborted = new JoltTransaction(30, session);
        aborted.rollback();
        check(aborted.getSession() == null && transport.rollbacks == 1, "rollback");
        session.endSession();
        check(!session.isAlive(), "close");
        System.out.println("Fake transport tests: PASS");
    }
}
