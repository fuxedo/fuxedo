package bea.jolt;

interface Request {
    int SERVICE = 7;
    int QUEUE = 8;

    String getName();
    int getRequestType();
    void setRequestPriority(int priority);
}
