package bea.jolt;

public class TransactionException extends JoltException {
    private static final long serialVersionUID = 1L;

    public TransactionException(String message) {
        super(message);
    }

    TransactionException(int errno, Object object, String message) {
        super(errno, object, message);
    }
}
