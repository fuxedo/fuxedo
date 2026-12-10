package bea.jolt;

public class JoltTransaction extends Transaction {
    private JoltSession session;
    private final int timeout;

    @SuppressWarnings("this-escape")
    public JoltTransaction(int timeout, Session session) throws TransactionException {
        if (!(session instanceof JoltSession)) {
            throw new TransactionException("A Jolt session is required");
        }
        if (timeout < 0) {
            throw new TransactionException("Transaction timeout cannot be negative");
        }
        this.session = (JoltSession) session;
        this.timeout = timeout;
        this.session.begin(this, timeout);
    }

    public JoltTransaction(int timeout, Session session, String principal, String realm)
        throws TransactionException {
        this(timeout, session);
    }

    public synchronized Session getSession() {
        return session;
    }

    int getTimeout() {
        return timeout;
    }

    public void commit() throws TransactionException {
        JoltSession current;
        synchronized (this) {
            current = session;
        }
        if (current == null) {
            throw new TransactionException("Transaction is already complete");
        }
        current.complete(this, true);
    }

    public void rollback() throws TransactionException {
        JoltSession current;
        synchronized (this) {
            current = session;
        }
        if (current == null) {
            throw new TransactionException("Transaction is already complete");
        }
        current.complete(this, false);
    }

    synchronized void finished() {
        session = null;
    }
}
