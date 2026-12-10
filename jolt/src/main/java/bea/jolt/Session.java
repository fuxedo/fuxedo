package bea.jolt;

public abstract class Session {
    public abstract void endSession() throws SessionException;
    public abstract void onReply(JoltReply reply);
}
