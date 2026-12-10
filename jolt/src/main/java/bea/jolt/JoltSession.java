package bea.jolt;

public class JoltSession extends Session implements SessionState {
    private final Transport transport;
    private JoltRepository repository;
    private boolean alive = true;
    private JoltTransaction activeTransaction;

    public JoltSession(JoltSessionAttributes attributes, String userName, String userRole,
                       String userPassword, String appPassword) throws SessionException {
        this(attributes, userName, userRole, userPassword, appPassword,
             new WslTransport());
    }

    JoltSession(JoltSessionAttributes attributes, String userName, String userRole,
                String userPassword, String appPassword, Transport transport) throws SessionException {
        if (attributes == null || transport == null) {
            throw new SessionException("Session attributes and transport are required");
        }
        attributes.checkAuthenticationLevel();
        this.transport = transport;
        transport.logon(attributes, userName, userRole, userPassword, appPassword);
    }

    public synchronized void endSession() throws SessionException {
        if (!alive) {
            return;
        }
        try {
            transport.endSession();
        } finally {
            alive = false;
            if (activeTransaction != null) {
                activeTransaction.finished();
            }
            activeTransaction = null;
        }
    }

    public synchronized boolean isAlive() {
        return alive && transport.isAlive();
    }

    public void onReply(JoltReply reply) {
    }

    public synchronized void onDisconnect() {
        alive = false;
        activeTransaction = null;
    }

    public synchronized JoltRepository getRepository() {
        if (repository == null) {
            repository = new JoltRepository(this);
        }
        return repository;
    }

    JoltDefinition lookup(String type, String name) throws ServiceException {
        ensureAlive();
        return transport.lookup(type, name);
    }

    void call(JoltRemoteService service, Transaction transaction)
        throws ServiceException, TransactionException, ApplicationException {
        JoltTransaction joltTransaction = null;
        synchronized (this) {
            ensureAlive();
            if (transaction != null) {
                if (!(transaction instanceof JoltTransaction)) {
                    throw new TransactionException("Unknown transaction implementation");
                }
                joltTransaction = (JoltTransaction) transaction;
                if (joltTransaction.getSession() != this || activeTransaction != joltTransaction) {
                    throw new TransactionException("Transaction does not belong to this session");
                }
            }
        }
        transport.call(service, joltTransaction);
    }

    synchronized void begin(JoltTransaction transaction, int timeout) throws TransactionException {
        ensureAlive();
        if (activeTransaction != null) {
            throw new TransactionException("A transaction is already active in this session");
        }
        transport.begin(transaction, timeout);
        activeTransaction = transaction;
    }

    void complete(JoltTransaction transaction, boolean commit) throws TransactionException {
        synchronized (this) {
            if (activeTransaction != transaction) {
                throw new TransactionException("Transaction is not active in this session");
            }
            try {
                if (commit) {
                    transport.commit(transaction);
                } else {
                    transport.rollback(transaction);
                }
            } finally {
                activeTransaction = null;
                transaction.finished();
            }
        }
    }

    private void ensureAlive() throws SessionException {
        if (!isAlive()) {
            throw new SessionException(JoltException.TPESYSTEM, this, "Session is not active");
        }
    }
}
