package bea.jolt;

public class SessionException extends JoltException {
    private static final long serialVersionUID = 1L;

    public SessionException(String message) {
        super(message);
    }

    SessionException(int errno, Object object, String message) {
        super(errno, object, message);
    }

    SessionException(int errno, Object object, String message, Exception cause) {
        super(errno, object, message, cause);
    }

    public int getApplicationCode() {
        return 0;
    }
}
