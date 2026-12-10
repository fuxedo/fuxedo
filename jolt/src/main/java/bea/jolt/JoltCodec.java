package bea.jolt;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.EOFException;
import java.io.IOException;
import java.nio.charset.Charset;
import java.util.List;
import java.util.Map;

final class JoltCodec {
    static final int MAGIC = 0x464a5831;
    static final int LOOKUP = 0;
    static final int CALL = 1;

    private static final int BYTE = 1;
    private static final int SHORT = 2;
    private static final int INT = 3;
    private static final int LONG = 4;
    private static final int FLOAT = 5;
    private static final int DOUBLE = 6;
    private static final int BOOLEAN = 7;
    private static final int STRING = 8;
    private static final int BYTES = 9;
    private static final int MBSTRING = 10;
    private static final int MESSAGE = 11;

    static final class Reply {
        int error;
        int applicationCode;
        int errorDetail;
        JoltMessage fields;
    }

    private JoltCodec() {
    }

    private static void string(DataOutputStream out, String value, Charset charset) throws IOException {
        byte[] bytes = value.getBytes(charset);
        if (bytes.length > 65535) {
            throw new IOException("String is too long");
        }
        out.writeShort(bytes.length);
        out.write(bytes);
    }

    private static String string(DataInputStream in, Charset charset) throws IOException {
        int length = in.readUnsignedShort();
        byte[] bytes = new byte[length];
        in.readFully(bytes);
        return new String(bytes, charset);
    }

    private static int type(Object value) {
        if (value instanceof Byte) return BYTE;
        if (value instanceof Short) return SHORT;
        if (value instanceof Integer) return INT;
        if (value instanceof Long) return LONG;
        if (value instanceof Float) return FLOAT;
        if (value instanceof Double) return DOUBLE;
        if (value instanceof Boolean) return BOOLEAN;
        if (value instanceof String) return STRING;
        if (value instanceof JoltMessage.ByteArray || value instanceof byte[]) return BYTES;
        if (value instanceof JoltMessage) return MESSAGE;
        throw new MessageException("Unsupported value type " + value.getClass().getName());
    }

    private static void value(DataOutputStream out, Object value, Charset charset) throws IOException {
        switch (type(value)) {
        case BYTE:
            out.writeByte(((Byte) value).byteValue());
            break;
        case SHORT:
            out.writeShort(((Short) value).shortValue());
            break;
        case INT:
            out.writeInt(((Integer) value).intValue());
            break;
        case LONG:
            out.writeLong(((Long) value).longValue());
            break;
        case FLOAT:
            out.writeFloat(((Float) value).floatValue());
            break;
        case DOUBLE:
            out.writeDouble(((Double) value).doubleValue());
            break;
        case BOOLEAN:
            out.writeByte(((Boolean) value).booleanValue() ? 1 : 0);
            break;
        case STRING:
            byte[] string = ((String) value).getBytes(charset);
            out.writeInt(string.length);
            out.write(string);
            break;
        case BYTES:
            byte[] bytes = value instanceof JoltMessage.ByteArray
                ? ((JoltMessage.ByteArray) value).bytes() : (byte[]) value;
            out.writeInt(bytes.length);
            out.write(bytes);
            break;
        case MESSAGE:
            writeMessage(out, (JoltMessage) value, charset);
            break;
        default:
            throw new MessageException("Unsupported wire value");
        }
    }

    private static void writeMessage(DataOutputStream out, JoltMessage message,
                                     Charset charset) throws IOException {
        Map<String, List<Object>> values = message.snapshot();
        int count = 0;
        for (List<Object> occurrences : values.values()) {
            if (occurrences.size() > Integer.MAX_VALUE - count) {
                throw new MessageException("Too many fields");
            }
            count += occurrences.size();
        }
        out.writeInt(count);
        for (Map.Entry<String, List<Object>> field : values.entrySet()) {
            int occurrence = 0;
            for (Object value : field.getValue()) {
                string(out, field.getKey(), charset);
                out.writeByte(type(value));
                out.writeInt(occurrence++);
                value(out, value, charset);
            }
        }
    }

    static byte[] request(int operation, String service, Charset charset, JoltMessage message) {
        try {
            ByteArrayOutputStream buffer = new ByteArrayOutputStream();
            DataOutputStream out = new DataOutputStream(buffer);
            out.writeInt(MAGIC);
            out.writeShort(operation);
            string(out, service, charset);
            string(out, charset.name(), Charset.forName("UTF-8"));
            writeMessage(out, message, charset);
            out.flush();
            return buffer.toByteArray();
        } catch (IOException error) {
            throw new MessageException("Cannot encode request", error);
        }
    }

    private static void add(JoltMessage message, int type, String name, DataInputStream in,
                            Charset charset) throws IOException {
        switch (type) {
        case BYTE:
            message.addByte(name, in.readByte());
            break;
        case SHORT:
            message.addShort(name, in.readShort());
            break;
        case INT:
            message.addInt(name, in.readInt());
            break;
        case LONG:
            message.addLong(name, in.readLong());
            break;
        case FLOAT:
            message.addFloat(name, in.readFloat());
            break;
        case DOUBLE:
            message.addDouble(name, in.readDouble());
            break;
        case BOOLEAN:
            message.addBoolean(name, in.readUnsignedByte() != 0);
            break;
        case STRING:
        case MBSTRING:
            int stringLength = in.readInt();
            if (stringLength < 0) throw new EOFException("Negative string length");
            byte[] string = new byte[stringLength];
            in.readFully(string);
            String value = new String(string, charset);
            if (type == STRING) message.addString(name, value);
            else message.addMBString(name, value);
            break;
        case BYTES:
            int bytesLength = in.readInt();
            if (bytesLength < 0) throw new EOFException("Negative byte-array length");
            byte[] bytes = new byte[bytesLength];
            in.readFully(bytes);
            message.addBytes(name, bytes, bytes.length);
            break;
        case MESSAGE:
            JoltMessage nested = new JoltMessage();
            readMessage(in, nested, charset);
            message.addMessage(name, nested);
            break;
        default:
            throw new IOException("Unknown Jolt value type " + type);
        }
    }

    private static void readMessage(DataInputStream in, JoltMessage message,
                                    Charset charset) throws IOException {
        int count = in.readInt();
        if (count < 0 || count > 10000000) {
            throw new IOException("Invalid field count " + count);
        }
        for (int i = 0; i < count; i++) {
            String name = string(in, charset);
            int type = in.readUnsignedByte();
            in.readInt();
            add(message, type, name, in, charset);
        }
    }

    static Reply reply(byte[] bytes, Charset charset) throws ServiceException {
        try {
            DataInputStream in = new DataInputStream(new ByteArrayInputStream(bytes));
            if (in.readInt() != MAGIC) {
                throw new IOException("Bad Jolt response magic");
            }
            Reply reply = new Reply();
            reply.error = in.readInt();
            reply.applicationCode = (int) in.readLong();
            reply.errorDetail = in.readInt();
            reply.fields = new JoltMessage();
            readMessage(in, reply.fields, charset);
            if (in.read() != -1) {
                throw new IOException("Trailing Jolt response data");
            }
            return reply;
        } catch (IOException error) {
            throw new ServiceException(JoltException.TPEPROTO, null,
                                       "Cannot decode Jolt response: " + error.getMessage());
        }
    }
}
