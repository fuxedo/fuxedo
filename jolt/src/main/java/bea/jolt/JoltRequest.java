package bea.jolt;

public abstract class JoltRequest implements Request {
    private int priority = 50;
    private boolean noTimeout;

    public synchronized void setRequestPriority(int priority) {
        if (priority < 1 || priority > 100) {
            throw new IllegalArgumentException("Priority must be between 1 and 100");
        }
        this.priority = priority;
    }

    public synchronized void setNoTimeOut(boolean noTimeout) {
        this.noTimeout = noTimeout;
    }

    synchronized int getRequestPriority() {
        return priority;
    }

    synchronized boolean isNoTimeout() {
        return noTimeout;
    }

    synchronized void resetAttributes() {
        priority = 50;
        noTimeout = false;
    }
}
