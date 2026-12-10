package bea.jolt;

public class JoltReply {
    private final Message message;

    JoltReply(Message message) {
        this.message = message;
    }

    public Message getMessage() {
        return message;
    }
}
