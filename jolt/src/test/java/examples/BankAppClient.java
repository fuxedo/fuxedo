package examples;

import bea.jolt.ApplicationException;
import bea.jolt.JoltException;
import bea.jolt.JoltMessage;
import bea.jolt.JoltRemoteService;
import bea.jolt.JoltSession;
import bea.jolt.JoltTransaction;
import bea.jolt.ServiceException;
import java.util.Arrays;

public final class BankAppClient {
    private BankAppClient() {
    }

    private static void check(boolean condition, String message) {
        if (!condition) {
            throw new AssertionError(message);
        }
    }

    public static void run(JoltSession session) {
        JoltRemoteService inquiry = new JoltRemoteService("INQUIRY", session);
        inquiry.setInt("ACCOUNT_ID", 10001);
        inquiry.setString("BANK_NAME", "Example Bank");
        inquiry.setDouble("AMOUNT", 12.5);
        inquiry.setBoolean("ACTIVE", true);
        byte[] input = new byte[] {0, 1, 2, (byte) 255};
        inquiry.setBytes("DATA", input, input.length);
        JoltMessage nested = new JoltMessage();
        nested.setString("RESP_MSG", "nested");
        nested.setLong("TXLEVEL", 99);
        JoltMessage deep = new JoltMessage();
        deep.setString("RESP_CODE", "deep");
        nested.addMessage("AUDIT", deep);
        inquiry.getInputs().addMessage("AUDIT", nested);
        inquiry.call(null);
        check(inquiry.getIntDef("ACCOUNT_ID", 0) == 10001, "account id");
        check("Example Bank".equals(inquiry.getStringDef("BANK_NAME", null)), "bank name");
        check(inquiry.getDoubleDef("AMOUNT", 0) == 12.5, "amount");
        check(inquiry.getBooleanDef("ACTIVE", false), "boolean");
        check(Arrays.equals(input, inquiry.getBytesDef("DATA", null)), "binary data");
        check("100.00".equals(inquiry.getStringItemDef("SBALANCE", 0, null)), "first balance");
        check("200.00".equals(inquiry.getStringItemDef("SBALANCE", 1, null)), "second balance");
        check(inquiry.getOccurrenceCount("SBALANCE") == 2, "balance count");
        JoltMessage audit = inquiry.getOutputs().getMessageDef("AUDIT", null);
        check(audit != null && "nested".equals(audit.getStringDef("RESP_MSG", null)),
              "nested FML32 string");
        check(audit.getLongDef("TXLEVEL", 0) == 99, "nested FML32 integer");
        JoltMessage nestedAudit = audit.getMessageDef("AUDIT", null);
        check(nestedAudit != null && "deep".equals(nestedAudit.getStringDef("RESP_CODE", null)),
              "second-level FML32");
        System.out.println("FML32 INQUIRY with nested fields: PASS");

        JoltRemoteService failure = new JoltRemoteService("FAIL", session);
        boolean failed = false;
        try {
            failure.call(null);
        } catch (ApplicationException error) {
            failed = error.getApplicationCode() == 42 && error.getObject() == failure
                && "2003".equals(failure.getStringDef("RESP_CODE", null))
                && "rejected".equals(failure.getStringDef("RESP_MSG", null));
        }
        check(failed, "application failure and output");
        System.out.println("Application failure reply: PASS");

        boolean missing = false;
        try {
            new JoltRemoteService("NOT_EXPORTED", session);
        } catch (ServiceException error) {
            missing = error.getErrno() == JoltException.TPENOENT;
        }
        check(missing, "repository whitelist");
        System.out.println("Repository whitelist: PASS");

        JoltRemoteService txcheck = new JoltRemoteService("TXCHECK", session);
        txcheck.call(null);
        check(txcheck.getApplicationCode() == 7, "nontransactional call");
        JoltTransaction transaction = new JoltTransaction(30, session);
        txcheck.call(transaction);
        check(txcheck.getApplicationCode() == 8, "transactional call");
        check(txcheck.getLongDef("TXLEVEL", 0) == 1, "transaction level");
        transaction.commit();
        check(transaction.getSession() == null, "commit completion");

        JoltTransaction aborted = new JoltTransaction(30, session);
        txcheck.call(aborted);
        aborted.rollback();
        check(aborted.getSession() == null, "rollback completion");
        txcheck.call(null);
        check(txcheck.getApplicationCode() == 7, "call after transactions");
        System.out.println("Transactions: PASS");
    }
}
