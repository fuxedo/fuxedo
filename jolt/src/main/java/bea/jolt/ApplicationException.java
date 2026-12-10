package bea.jolt;

public class ApplicationException extends RuntimeException {
    private static final long serialVersionUID = 1L;

    private final int applicationCode;
    private final transient Object object;

    ApplicationException(JoltRemoteService service, int applicationCode) {
        super("Service " + service.getName() + " returned an application failure");
        this.object = service;
        this.applicationCode = applicationCode;
    }

    public int getApplicationCode() {
        return applicationCode;
    }

    public Object getObject() {
        return object;
    }
}
