package bea.jolt;

public class JoltException extends RuntimeException {
    private static final long serialVersionUID = 1L;

    public static final int TPEABORT = 1;
    public static final int TPEBADDESC = 2;
    public static final int TPEBLOCK = 3;
    public static final int TPEINVAL = 4;
    public static final int TPELIMIT = 5;
    public static final int TPENOENT = 6;
    public static final int TPEOS = 7;
    public static final int TPEPERM = 8;
    public static final int TPEPROTO = 9;
    public static final int TPESVCERR = 10;
    public static final int TPESVCFAIL = 11;
    public static final int TPESYSTEM = 12;
    public static final int TPETIME = 13;
    public static final int TPETRAN = 14;
    public static final int TPGOTSIG = 15;
    public static final int TPERMERR = 16;
    public static final int TPEITYPE = 17;
    public static final int TPEOTYPE = 18;
    public static final int TPERELEASE = 19;
    public static final int TPEHAZARD = 20;
    public static final int TPEHEURISTIC = 21;
    public static final int TPEEVENT = 22;
    public static final int TPEMATCH = 23;
    public static final int TPEDIAGNOSTIC = 24;
    public static final int TPEMIB = 25;
    public static final int TPEJOLT = 100;
    public static final int TPEIO = 101;

    private final int errno;
    private final transient Object object;

    public JoltException(String message) {
        this(0, null, message, null);
    }

    public JoltException(String message, Exception cause) {
        this(0, null, message, cause);
    }

    public JoltException(int errno, Object object, Exception cause) {
        this(errno, object, cause == null ? null : cause.getMessage(), cause);
    }

    public JoltException(int errno, Object object, String message) {
        this(errno, object, message, null);
    }

    public JoltException(int errno, Object object, String message, Exception cause) {
        super(message, cause);
        this.errno = errno;
        this.object = object;
    }

    public int getErrno() {
        return errno;
    }

    public Object getObject() {
        return object;
    }

    @Override
    public String toString() {
        String text = getClass().getSimpleName();
        if (getMessage() != null) {
            text += ": " + getMessage();
        }
        if (errno != 0) {
            text += " (errno " + errno + ")";
        }
        return text;
    }
}
