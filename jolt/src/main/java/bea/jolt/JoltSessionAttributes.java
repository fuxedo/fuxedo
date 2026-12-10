package bea.jolt;

import java.util.Enumeration;

public class JoltSessionAttributes {
    public static final int NOAUTH = 0;
    public static final int APPASSWORD = 1;
    public static final int USRPASSWORD = 2;

    public static final String APPADDRESS = "APPADDRESS";
    public static final String IDLETIMEOUT = "IDLETIMEOUT";
    public static final String SENDTIMEOUT = "SENDTIMEOUT";
    public static final String RECVTIMEOUT = "RECVTIMEOUT";
    public static final String KEYSTORE = "KEYSTORE";
    public static final String TRUSTSTORE = "TRUSTSTORE";
    public static final String KEYPASSPHRASE = "KEYPASSPHRASE";
    public static final String KSPASSPHRASE = "KSPASSPHRASE";
    public static final String TSPASSPHRASE = "TSPASSPHRASE";
    public static final String JOLTVERSION = "JOLTVERSION";
    @Deprecated
    public static final String TUXVERSION = "TUXVERSION";
    public static final String AUTHLEVEL = "AUTHLEVEL";
    public static final String SESSIONTIMEOUT = "SESSIONTIMEOUT";
    public static final String CONNECTIONMODE = "CONNECTIONMODE";

    public static final int ANY = 4;
    public static final int RETAINED = 2;
    public static final int RECONNECT = 1;
    public static final int CLIENT_VERSION = 1200;
    public static final String VERSION = "Fuxedo Jolt 0.1.0";

    private final JoltMessage values = new JoltMessage();

    public void clear() {
        values.clear();
    }

    public byte getByteDef(String name, byte defaultValue) { return values.getByteDef(name, defaultValue); }
    public short getShortDef(String name, short defaultValue) { return values.getShortDef(name, defaultValue); }
    public int getIntDef(String name, int defaultValue) { return values.getIntDef(name, defaultValue); }
    public float getFloatDef(String name, float defaultValue) { return values.getFloatDef(name, defaultValue); }
    public double getDoubleDef(String name, double defaultValue) { return values.getDoubleDef(name, defaultValue); }
    public String getStringDef(String name, String defaultValue) { return values.getStringDef(name, defaultValue); }
    public byte[] getBytesDef(String name, byte[] defaultValue) { return values.getBytesDef(name, defaultValue); }

    public void setByte(String name, byte value) { values.setByte(name, value); }
    public void setShort(String name, short value) { values.setShort(name, value); }
    public void setInt(String name, int value) { values.setInt(name, value); }
    public void setFloat(String name, float value) { values.setFloat(name, value); }
    public void setDouble(String name, double value) { values.setDouble(name, value); }
    public void setString(String name, String value) { values.setString(name, value); }
    public void setBytes(String name, byte[] value, int length) { values.setBytes(name, value, length); }

    public Enumeration<String> getKeys() {
        return values.getNames();
    }

    public int checkAuthenticationLevel() throws SessionException {
        int level = getIntDef(AUTHLEVEL, NOAUTH);
        if (level != NOAUTH && level != APPASSWORD && level != USRPASSWORD) {
            throw new SessionException("Unknown authentication level " + level);
        }
        return level;
    }

    public String JoltClientVersion() {
        return VERSION;
    }
}
