package bea.jolt;

abstract class Transaction {
    public abstract void commit() throws TransactionException;
    public abstract void rollback() throws TransactionException;
}
