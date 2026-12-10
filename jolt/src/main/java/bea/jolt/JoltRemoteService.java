package bea.jolt;

public class JoltRemoteService extends JoltRequest implements Message {
    private final String name;
    private final JoltSession session;
    private final JoltDefinition definition;
    private final JoltMessage inputs;
    private final JoltMessage outputs;
    private int applicationCode;
    private boolean done;
    private boolean replyReceived;

    public JoltRemoteService(String name, Session session) throws ServiceException {
        if (name == null || !(session instanceof JoltSession)) {
            throw new ServiceException(JoltException.TPEINVAL, null, "A service name and Jolt session are required");
        }
        this.name = name;
        this.session = (JoltSession) session;
        this.definition = this.session.getRepository().getDefinition(JoltDefAttrs.SERVICE, name);
        if (this.definition == null) {
            throw new ServiceException(JoltException.TPENOENT, null, "Service is not exported: " + name);
        }
        this.inputs = new JoltMessage(definition);
        this.outputs = new JoltMessage(definition);
    }

    public JoltRemoteService(String name, Session session, int version)
        throws ServiceException {
        this(name, session);
    }

    public synchronized void done() {
        clear();
        done = true;
    }

    public int getRequestType() {
        return Request.SERVICE;
    }

    public String getName() {
        return name;
    }

    public synchronized int getApplicationCode() {
        return applicationCode;
    }

    public JoltDefinition getDefinition() {
        return definition;
    }

    public void call(Transaction transaction)
        throws ServiceException, TransactionException, ApplicationException {
        synchronized (this) {
            if (done) {
                throw new ServiceException(JoltException.TPEPROTO, this, "Service object is done");
            }
        }
        session.call(this, transaction);
    }

    public void call(Transaction transaction, String principal, String realm)
        throws ServiceException, TransactionException, ApplicationException {
        call(transaction);
    }

    synchronized void setApplicationCode(int applicationCode) {
        this.applicationCode = applicationCode;
    }

    synchronized void replaceOutputs(JoltMessage reply) {
        outputs.replace(reply);
        replyReceived = true;
    }

    public JoltMessage getInputs() {
        return inputs;
    }

    public JoltMessage getOutputs() {
        return outputs;
    }

    @Override
    public String toString() {
        return name;
    }

    public void clear() {
        inputs.clear();
        outputs.clear();
        applicationCode = 0;
        replyReceived = false;
        resetAttributes();
    }

    public void addByte(String name, byte value) { inputs.addByte(name, value); }
    public void addShort(String name, short value) { inputs.addShort(name, value); }
    public void addInt(String name, int value) { inputs.addInt(name, value); }
    public void addLong(String name, long value) { inputs.addLong(name, value); }
    public void addFloat(String name, float value) { inputs.addFloat(name, value); }
    public void addDouble(String name, double value) { inputs.addDouble(name, value); }
    public void addBoolean(String name, boolean value) { inputs.addBoolean(name, value); }
    public void addString(String name, String value) { inputs.addString(name, value); }
    public void addBytes(String name, byte[] value, int length) { inputs.addBytes(name, value, length); }
    public void addMBString(String name, String value) { inputs.addMBString(name, value); }
    public void addMessage(String name, JoltView32 value) { inputs.addMessage(name, value); }

    public void setByte(String name, byte value) { inputs.setByte(name, value); }
    public void setShort(String name, short value) { inputs.setShort(name, value); }
    public void setInt(String name, int value) { inputs.setInt(name, value); }
    public void setLong(String name, long value) { inputs.setLong(name, value); }
    public void setFloat(String name, float value) { inputs.setFloat(name, value); }
    public void setDouble(String name, double value) { inputs.setDouble(name, value); }
    public void setBoolean(String name, boolean value) { inputs.setBoolean(name, value); }
    public void setString(String name, String value) { inputs.setString(name, value); }
    public void setBytes(String name, byte[] value, int length) { inputs.setBytes(name, value, length); }
    public void setMBString(String name, String value) { inputs.setMBString(name, value); }
    public void setMessage(String name, JoltView32 value) { inputs.setMessage(name, value); }

    public void setByteItem(String name, int occurrence, byte value) { inputs.setByteItem(name, occurrence, value); }
    public void setShortItem(String name, int occurrence, short value) { inputs.setShortItem(name, occurrence, value); }
    public void setIntItem(String name, int occurrence, int value) { inputs.setIntItem(name, occurrence, value); }
    public void setLongItem(String name, int occurrence, long value) { inputs.setLongItem(name, occurrence, value); }
    public void setFloatItem(String name, int occurrence, float value) { inputs.setFloatItem(name, occurrence, value); }
    public void setDoubleItem(String name, int occurrence, double value) { inputs.setDoubleItem(name, occurrence, value); }
    public void setBooleanItem(String name, int occurrence, boolean value) { inputs.setBooleanItem(name, occurrence, value); }
    public void setStringItem(String name, int occurrence, String value) { inputs.setStringItem(name, occurrence, value); }
    public void setBytesItem(String name, int occurrence, byte[] value, int length) { inputs.setBytesItem(name, occurrence, value, length); }
    public void setMBStringItem(String name, int occurrence, String value) { inputs.setMBStringItem(name, occurrence, value); }
    public void setMessageItem(String name, int occurrence, JoltView32 value) { inputs.setMessageItem(name, occurrence, value); }

    public byte getByteDef(String name, byte defaultValue) { return outputs.getByteDef(name, defaultValue); }
    public short getShortDef(String name, short defaultValue) { return outputs.getShortDef(name, defaultValue); }
    public int getIntDef(String name, int defaultValue) { return outputs.getIntDef(name, defaultValue); }
    public long getLongDef(String name, long defaultValue) { return outputs.getLongDef(name, defaultValue); }
    public float getFloatDef(String name, float defaultValue) { return outputs.getFloatDef(name, defaultValue); }
    public double getDoubleDef(String name, double defaultValue) { return outputs.getDoubleDef(name, defaultValue); }
    public boolean getBooleanDef(String name, boolean defaultValue) { return outputs.getBooleanDef(name, defaultValue); }
    public String getStringDef(String name, String defaultValue) { return outputs.getStringDef(name, defaultValue); }
    public byte[] getBytesDef(String name, byte[] defaultValue) { return outputs.getBytesDef(name, defaultValue); }
    public String getMBStringDef(String name, String defaultValue) { return outputs.getMBStringDef(name, defaultValue); }
    public JoltView32 getMessageDef(String name, JoltView32 defaultValue) {
        JoltMessage value = outputs.getMessageDef(name, null);
        return value instanceof JoltView32 ? (JoltView32) value : defaultValue;
    }

    public byte getByteItemDef(String name, int occurrence, byte defaultValue) { return outputs.getByteItemDef(name, occurrence, defaultValue); }
    public short getShortItemDef(String name, int occurrence, short defaultValue) { return outputs.getShortItemDef(name, occurrence, defaultValue); }
    public int getIntItemDef(String name, int occurrence, int defaultValue) { return outputs.getIntItemDef(name, occurrence, defaultValue); }
    public long getLongItemDef(String name, int occurrence, long defaultValue) { return outputs.getLongItemDef(name, occurrence, defaultValue); }
    public float getFloatItemDef(String name, int occurrence, float defaultValue) { return outputs.getFloatItemDef(name, occurrence, defaultValue); }
    public double getDoubleItemDef(String name, int occurrence, double defaultValue) { return outputs.getDoubleItemDef(name, occurrence, defaultValue); }
    public boolean getBooleanItemDef(String name, int occurrence, boolean defaultValue) { return outputs.getBooleanItemDef(name, occurrence, defaultValue); }
    public String getStringItemDef(String name, int occurrence, String defaultValue) { return outputs.getStringItemDef(name, occurrence, defaultValue); }
    public byte[] getBytesItemDef(String name, int occurrence, byte[] defaultValue) { return outputs.getBytesItemDef(name, occurrence, defaultValue); }
    public String getMBStringItemDef(String name, int occurrence, String defaultValue) { return outputs.getMBStringItemDef(name, occurrence, defaultValue); }
    public JoltView32 getMessageItemDef(String name, int occurrence, JoltView32 defaultValue) {
        JoltMessage value = outputs.getMessageItemDef(name, occurrence, null);
        return value instanceof JoltView32 ? (JoltView32) value : defaultValue;
    }

    public void delete(String name) { inputs.delete(name); }
    public void deleteItem(String name, int occurrence) { inputs.deleteItem(name, occurrence); }
    public synchronized int getOccurrenceCount(String name) {
        return (replyReceived ? outputs : inputs).getOccurrenceCount(name);
    }
}
