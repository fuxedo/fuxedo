package bea.jolt;

import java.nio.charset.Charset;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Enumeration;
import java.util.Hashtable;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

public class JoltMessage implements Message {
    private enum Kind {
        BYTE, SHORT, INT, LONG, FLOAT, DOUBLE, BOOLEAN, STRING, BYTES, MBSTRING, MESSAGE
    }

    static final class ByteArray {
        final byte[] data;
        final int length;

        ByteArray(byte[] data, int length) {
            if (data == null) {
                throw new NullPointerException("value");
            }
            if (length < 0 || length > data.length) {
                throw new IndexOutOfBoundsException("length " + length + " for " + data.length + " bytes");
            }
            this.data = data;
            this.length = length;
        }

        byte[] bytes() {
            byte[] result = new byte[length];
            System.arraycopy(data, 0, result, 0, length);
            return result;
        }

        @Override
        public String toString() {
            return "byte[" + length + "]";
        }
    }

    private final LinkedHashMap<String, List<Object>> values = new LinkedHashMap<String, List<Object>>();
    private final JoltDefinition definition;
    private boolean accessCheck = true;

    public JoltMessage() {
        this(null);
    }

    JoltMessage(JoltDefinition definition) {
        this.definition = definition;
    }

    private static String name(String name) {
        if (name == null) {
            throw new NullPointerException("name");
        }
        return name;
    }

    private List<Object> occurrences(String name, boolean create) {
        List<Object> result = values.get(name(name));
        if (result == null && create) {
            result = new ArrayList<Object>();
            values.put(name, result);
        }
        return result;
    }

    private synchronized void add(String name, Object value) {
        occurrences(name, true).add(value);
    }

    private synchronized void set(String name, int occurrence, Object value) {
        if (occurrence < 0) {
            throw new IndexOutOfBoundsException("negative occurrence " + occurrence);
        }
        List<Object> items = occurrences(name, true);
        if (occurrence == items.size()) {
            items.add(value);
        } else if (occurrence == 0 && items.isEmpty()) {
            items.add(value);
        } else if (occurrence < items.size()) {
            items.set(occurrence, value);
        } else {
            throw new IndexOutOfBoundsException("occurrence " + occurrence + " of " + items.size());
        }
    }

    private synchronized Object get(String name, int occurrence, Object defaultValue, Kind kind) {
        if (occurrence < 0) {
            return defaultValue;
        }
        List<Object> items = occurrences(name, false);
        if (items == null || occurrence >= items.size()) {
            return defaultValue;
        }
        try {
            return convert(items.get(occurrence), kind);
        } catch (RuntimeException error) {
            if (error instanceof MessageException) {
                throw error;
            }
            throw new MessageException("Cannot read " + name + " as " + kind, error);
        }
    }

    private static Number number(Object value, Kind kind) {
        if (value instanceof Number) {
            return (Number) value;
        }
        if (value instanceof Boolean) {
            return Integer.valueOf(((Boolean) value).booleanValue() ? 1 : 0);
        }
        if (value instanceof String) {
            String text = (String) value;
            if (kind == Kind.FLOAT || kind == Kind.DOUBLE) {
                return Double.valueOf(text);
            }
            return Long.valueOf(text);
        }
        throw new MessageException("Value is not numeric: " + value);
    }

    private static Charset encoding() {
        return Charset.forName(System.getProperty("bea.jolt.encoding", "UTF-8"));
    }

    private static Object convert(Object value, Kind kind) {
        if (value == null) {
            return null;
        }
        switch (kind) {
        case BYTE:
            return Byte.valueOf(number(value, kind).byteValue());
        case SHORT:
            return Short.valueOf(number(value, kind).shortValue());
        case INT:
            return Integer.valueOf(number(value, kind).intValue());
        case LONG:
            return Long.valueOf(number(value, kind).longValue());
        case FLOAT:
            return Float.valueOf(number(value, kind).floatValue());
        case DOUBLE:
            return Double.valueOf(number(value, kind).doubleValue());
        case BOOLEAN:
            if (value instanceof Boolean) {
                return value;
            }
            if (value instanceof Number) {
                return Boolean.valueOf(((Number) value).doubleValue() != 0.0);
            }
            String bool = value.toString();
            return Boolean.valueOf("true".equalsIgnoreCase(bool) || "1".equals(bool) || "y".equalsIgnoreCase(bool));
        case STRING:
        case MBSTRING:
            if (value instanceof ByteArray) {
                return new String(((ByteArray) value).bytes(), encoding());
            }
            if (value instanceof byte[]) {
                return new String((byte[]) value, encoding());
            }
            return value.toString();
        case BYTES:
            if (value instanceof ByteArray) {
                return ((ByteArray) value).bytes();
            }
            if (value instanceof byte[]) {
                return value;
            }
            if (value instanceof String) {
                return ((String) value).getBytes(encoding());
            }
            throw new MessageException("Value is not a byte array: " + value);
        case MESSAGE:
            if (value instanceof JoltMessage) {
                return value;
            }
            throw new MessageException("Value is not a message: " + value);
        default:
            throw new MessageException("Unknown value kind " + kind);
        }
    }

    public synchronized void clear() {
        values.clear();
    }

    public synchronized void enableAccessCheck(boolean enable) {
        accessCheck = enable;
    }

    public synchronized boolean isAccessCheckEnabled() {
        return accessCheck;
    }

    public JoltDefinition getDefinition() {
        return definition;
    }

    public void addByte(String name, byte value) { add(name, Byte.valueOf(value)); }
    public void addShort(String name, short value) { add(name, Short.valueOf(value)); }
    public void addInt(String name, int value) { add(name, Integer.valueOf(value)); }
    public void addLong(String name, long value) { add(name, Long.valueOf(value)); }
    public void addFloat(String name, float value) { add(name, Float.valueOf(value)); }
    public void addDouble(String name, double value) { add(name, Double.valueOf(value)); }
    public void addBoolean(String name, boolean value) { add(name, Boolean.valueOf(value)); }
    public void addString(String name, String value) { add(name, value); }
    public void addBytes(String name, byte[] value, int length) { add(name, new ByteArray(value, length)); }
    public void addMBString(String name, String value) { add(name, value); }
    public void addMessage(String name, JoltMessage value) { add(name, value); }

    public void setByte(String name, byte value) { set(name, 0, Byte.valueOf(value)); }
    public void setShort(String name, short value) { set(name, 0, Short.valueOf(value)); }
    public void setInt(String name, int value) { set(name, 0, Integer.valueOf(value)); }
    public void setLong(String name, long value) { set(name, 0, Long.valueOf(value)); }
    public void setFloat(String name, float value) { set(name, 0, Float.valueOf(value)); }
    public void setDouble(String name, double value) { set(name, 0, Double.valueOf(value)); }
    public void setBoolean(String name, boolean value) { set(name, 0, Boolean.valueOf(value)); }
    public void setString(String name, String value) { set(name, 0, value); }
    public void setBytes(String name, byte[] value, int length) { set(name, 0, new ByteArray(value, length)); }
    public void setMBString(String name, String value) { set(name, 0, value); }
    public void setMessage(String name, JoltMessage value) { set(name, 0, value); }

    public void setByteItem(String name, int occurrence, byte value) { set(name, occurrence, Byte.valueOf(value)); }
    public void setShortItem(String name, int occurrence, short value) { set(name, occurrence, Short.valueOf(value)); }
    public void setIntItem(String name, int occurrence, int value) { set(name, occurrence, Integer.valueOf(value)); }
    public void setLongItem(String name, int occurrence, long value) { set(name, occurrence, Long.valueOf(value)); }
    public void setFloatItem(String name, int occurrence, float value) { set(name, occurrence, Float.valueOf(value)); }
    public void setDoubleItem(String name, int occurrence, double value) { set(name, occurrence, Double.valueOf(value)); }
    public void setBooleanItem(String name, int occurrence, boolean value) { set(name, occurrence, Boolean.valueOf(value)); }
    public void setStringItem(String name, int occurrence, String value) { set(name, occurrence, value); }
    public void setBytesItem(String name, int occurrence, byte[] value, int length) { set(name, occurrence, new ByteArray(value, length)); }
    public void setMBStringItem(String name, int occurrence, String value) { set(name, occurrence, value); }
    public void setMessageItem(String name, int occurrence, JoltMessage value) { set(name, occurrence, value); }

    public byte getByteDef(String name, byte defaultValue) { return ((Byte) get(name, 0, Byte.valueOf(defaultValue), Kind.BYTE)).byteValue(); }
    public short getShortDef(String name, short defaultValue) { return ((Short) get(name, 0, Short.valueOf(defaultValue), Kind.SHORT)).shortValue(); }
    public int getIntDef(String name, int defaultValue) { return ((Integer) get(name, 0, Integer.valueOf(defaultValue), Kind.INT)).intValue(); }
    public long getLongDef(String name, long defaultValue) { return ((Long) get(name, 0, Long.valueOf(defaultValue), Kind.LONG)).longValue(); }
    public float getFloatDef(String name, float defaultValue) { return ((Float) get(name, 0, Float.valueOf(defaultValue), Kind.FLOAT)).floatValue(); }
    public double getDoubleDef(String name, double defaultValue) { return ((Double) get(name, 0, Double.valueOf(defaultValue), Kind.DOUBLE)).doubleValue(); }
    public boolean getBooleanDef(String name, boolean defaultValue) { return ((Boolean) get(name, 0, Boolean.valueOf(defaultValue), Kind.BOOLEAN)).booleanValue(); }
    public String getStringDef(String name, String defaultValue) { return (String) get(name, 0, defaultValue, Kind.STRING); }
    public byte[] getBytesDef(String name, byte[] defaultValue) { return (byte[]) get(name, 0, defaultValue, Kind.BYTES); }
    public String getMBStringDef(String name, String defaultValue) { return (String) get(name, 0, defaultValue, Kind.MBSTRING); }
    public JoltMessage getMessageDef(String name, JoltMessage defaultValue) { return (JoltMessage) get(name, 0, defaultValue, Kind.MESSAGE); }

    public byte getByteItemDef(String name, int occurrence, byte defaultValue) { return ((Byte) get(name, occurrence, Byte.valueOf(defaultValue), Kind.BYTE)).byteValue(); }
    public short getShortItemDef(String name, int occurrence, short defaultValue) { return ((Short) get(name, occurrence, Short.valueOf(defaultValue), Kind.SHORT)).shortValue(); }
    public int getIntItemDef(String name, int occurrence, int defaultValue) { return ((Integer) get(name, occurrence, Integer.valueOf(defaultValue), Kind.INT)).intValue(); }
    public long getLongItemDef(String name, int occurrence, long defaultValue) { return ((Long) get(name, occurrence, Long.valueOf(defaultValue), Kind.LONG)).longValue(); }
    public float getFloatItemDef(String name, int occurrence, float defaultValue) { return ((Float) get(name, occurrence, Float.valueOf(defaultValue), Kind.FLOAT)).floatValue(); }
    public double getDoubleItemDef(String name, int occurrence, double defaultValue) { return ((Double) get(name, occurrence, Double.valueOf(defaultValue), Kind.DOUBLE)).doubleValue(); }
    public boolean getBooleanItemDef(String name, int occurrence, boolean defaultValue) { return ((Boolean) get(name, occurrence, Boolean.valueOf(defaultValue), Kind.BOOLEAN)).booleanValue(); }
    public String getStringItemDef(String name, int occurrence, String defaultValue) { return (String) get(name, occurrence, defaultValue, Kind.STRING); }
    public byte[] getBytesItemDef(String name, int occurrence, byte[] defaultValue) { return (byte[]) get(name, occurrence, defaultValue, Kind.BYTES); }
    public String getMBStringItemDef(String name, int occurrence, String defaultValue) { return (String) get(name, occurrence, defaultValue, Kind.MBSTRING); }
    public JoltMessage getMessageItemDef(String name, int occurrence, JoltMessage defaultValue) { return (JoltMessage) get(name, occurrence, defaultValue, Kind.MESSAGE); }

    public synchronized void delete(String name) {
        deleteItem(name, 0);
    }

    public synchronized void deleteItem(String name, int occurrence) {
        List<Object> items = occurrences(name, false);
        if (items == null) {
            return;
        }
        if (occurrence < 0 || occurrence >= items.size()) {
            throw new IndexOutOfBoundsException("occurrence " + occurrence + " of " + items.size());
        }
        items.remove(occurrence);
        if (items.isEmpty()) {
            values.remove(name);
        }
    }

    public synchronized int getOccurrenceCount(String name) {
        List<Object> items = occurrences(name, false);
        return items == null ? 0 : items.size();
    }

    public synchronized Enumeration<String> getNames() {
        return Collections.enumeration(new ArrayList<String>(values.keySet()));
    }

    @SuppressWarnings({"rawtypes", "unchecked"})
    public synchronized Hashtable getHashTable() {
        Hashtable result = new Hashtable();
        for (Map.Entry<String, List<Object>> entry : values.entrySet()) {
            result.put(entry.getKey(), new ArrayList<Object>(entry.getValue()));
        }
        return result;
    }

    synchronized Map<String, List<Object>> snapshot() {
        LinkedHashMap<String, List<Object>> result = new LinkedHashMap<String, List<Object>>();
        for (Map.Entry<String, List<Object>> entry : values.entrySet()) {
            result.put(entry.getKey(), new ArrayList<Object>(entry.getValue()));
        }
        return result;
    }

    synchronized void replace(JoltMessage other) {
        values.clear();
        for (Map.Entry<String, List<Object>> entry : other.snapshot().entrySet()) {
            values.put(entry.getKey(), entry.getValue());
        }
    }

    @Override
    public synchronized String toString() {
        return values.toString();
    }
}
