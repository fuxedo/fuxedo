package bea.jolt;

import java.util.Collections;
import java.util.Enumeration;
import java.util.LinkedHashMap;
import java.util.Map;

public class JoltParam extends JoltDefAttrs {
    public static final int NOACCESS = 0;
    public static final int READONLY = 1;
    public static final int WRITEONLY = 2;
    public static final int READWRITE = 3;

    private final LinkedHashMap<String, String> properties = new LinkedHashMap<String, String>();
    private JoltDefinition definition;

    public String getName() {
        return getProperty(PARMNAME);
    }

    public String getViewName() {
        return getProperty(IVIEWNAME);
    }

    public JoltDefinition getDefinition() {
        return definition;
    }

    void setDefinition(JoltDefinition definition) {
        this.definition = definition;
    }

    public int getID() {
        return integer(PARMFID, 0);
    }

    public int accessType() {
        String access = getProperty(PARMACC);
        if (READONLY_NAME(access)) return READONLY;
        if (WRITEONLY_NAME(access)) return WRITEONLY;
        if (READWRITE_NAME(access)) return READWRITE;
        return NOACCESS;
    }

    private static boolean READONLY_NAME(String value) {
        return RDONLY.equals(value) || "in".equals(value);
    }

    private static boolean WRITEONLY_NAME(String value) {
        return WRONLY.equals(value) || "out".equals(value);
    }

    private static boolean READWRITE_NAME(String value) {
        return RDWR.equals(value) || "inout".equals(value);
    }

    public int getType() {
        String type = getProperty(PARMTYPE);
        if (BYTE.equals(type)) return 2;
        if (SHORT.equals(type)) return 0;
        if (INTEGER.equals(type)) return 1;
        if (FLOAT.equals(type)) return 3;
        if (DOUBLE.equals(type)) return 4;
        if (STRING.equals(type)) return 5;
        if (BINARY.equals(type)) return 6;
        if ("view32".equals(type)) return 7;
        if ("mbstring".equals(type)) return 8;
        return 0;
    }

    public boolean isMandatory() {
        return MANDATORY.equals(getProperty(PARMSTATUS)) || "true".equalsIgnoreCase(getProperty("mandatory"));
    }

    public int getMaxOccurrence() {
        return integer(PARMOCC, integer("count", 1));
    }

    public int getMaxLength() {
        return integer(PARMLEN, 0);
    }

    private int integer(String name, int defaultValue) {
        String value = getProperty(name);
        return value == null ? defaultValue : Integer.parseInt(value);
    }

    public String getProperty(String name) {
        return properties.get(name);
    }

    public Enumeration<String> getKeys() {
        return Collections.enumeration(properties.keySet());
    }

    public void addProperty(String name, String value) throws NumberFormatException, DefinitionException {
        if (PARMFID.equals(name) || PARMLEN.equals(name) || PARMOCC.equals(name) || PARMFINDEX.equals(name)) {
            Integer.parseInt(value);
        }
        properties.put(name, value);
    }

    @Override
    public String toString() {
        StringBuilder result = new StringBuilder(BOP).append(':');
        for (Map.Entry<String, String> entry : properties.entrySet()) {
            result.append(entry.getKey()).append('=').append(entry.getValue()).append(';');
        }
        return result.append(EOP).append(':').toString();
    }
}
