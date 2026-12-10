package bea.jolt;

interface Transport {
    void logon(JoltSessionAttributes attributes, String userName, String userRole,
               String userPassword, String appPassword) throws SessionException;
    void endSession() throws SessionException;
    boolean isAlive();
    JoltDefinition lookup(String type, String name) throws DefinitionException, ServiceException;
    void call(JoltRemoteService service, Transaction transaction)
        throws ServiceException, TransactionException, ApplicationException;
    void begin(JoltTransaction transaction, int timeout) throws TransactionException;
    void commit(JoltTransaction transaction) throws TransactionException;
    void rollback(JoltTransaction transaction) throws TransactionException;
}
