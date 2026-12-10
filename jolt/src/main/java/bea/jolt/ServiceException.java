package bea.jolt;

public class ServiceException extends JoltException {
    private static final long serialVersionUID = 1L;

    private final int errorDetail;

    public ServiceException(String message) {
        this(0, null, message, 0);
    }

    ServiceException(int errno, Object object, String message) {
        this(errno, object, message, 0);
    }

    ServiceException(int errno, Object object, String message, int errorDetail) {
        super(errno, object, message);
        this.errorDetail = errorDetail;
    }

    public int getErrorDetail() {
        return errorDetail;
    }

    public String getStringErrorDetail() {
        return errorDetail == 0 ? "" : Integer.toString(errorDetail);
    }
}
