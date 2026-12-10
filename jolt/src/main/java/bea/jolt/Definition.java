package bea.jolt;

import java.util.Enumeration;

interface Definition {
    int getType();
    String getName();
    int getVersion();
    Enumeration<JoltParam> getParams();
    String getProperty(String name);
}
