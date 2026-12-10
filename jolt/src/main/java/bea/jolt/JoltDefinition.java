package bea.jolt;

import java.util.ArrayList;
import java.util.Collections;
import java.util.Enumeration;
import java.util.LinkedHashMap;
import java.util.List;

public class JoltDefinition extends JoltDefAttrs implements Definition {
    private final String name;
    private final String typeName;
    private final LinkedHashMap<String, String> properties = new LinkedHashMap<String, String>();
    private final LinkedHashMap<String, JoltParam> parameters = new LinkedHashMap<String, JoltParam>();
    private final List<JoltParam> parameterList = new ArrayList<JoltParam>();

    public JoltDefinition(String name, String typeName) {
        if (name == null || typeName == null) {
            throw new NullPointerException();
        }
        this.name = name;
        this.typeName = typeName;
    }

    public JoltDefinition(String definition) throws DefinitionException {
        this(parseName(definition), SERVICE);
        properties.put("definition", definition);
    }

    private static String parseName(String definition) throws DefinitionException {
        if (definition == null) {
            throw new DefinitionException("Definition is null");
        }
        String[] lines = definition.split("\\r?\\n");
        for (String line : lines) {
            String trimmed = line.trim();
            if (trimmed.startsWith("service=")) {
                String name = trimmed.substring("service=".length()).trim();
                if (!name.isEmpty()) {
                    return name;
                }
            }
        }
        throw new DefinitionException("Definition has no service name");
    }

    public String getName() {
        return name;
    }

    public int getVersion() {
        String version = getProperty(VERSION);
        String bulkVersion = getProperty("version");
        try {
            return version != null ? Integer.parseInt(version) : bulkVersion != null ? Integer.parseInt(bulkVersion) : 1;
        } catch (NumberFormatException error) {
            return 1;
        }
    }

    public String getTypeName() {
        return typeName;
    }

    public int getType() {
        if (SERVICE.equals(typeName)) return Request.SERVICE;
        if (QUEUE.equals(typeName)) return Request.QUEUE;
        return 0;
    }

    public int numParams() {
        return parameters.size();
    }

    public int numParamsInList() {
        return parameterList.size();
    }

    public Enumeration<JoltParam> getParams() {
        return Collections.enumeration(parameterList);
    }

    public JoltParam getParam(String name) throws NoSuchFieldError {
        JoltParam result = parameters.get(name);
        if (result == null) {
            throw new NoSuchFieldError(name);
        }
        return result;
    }

    public String getProperty(String name) {
        return properties.get(name);
    }

    public void putProperty(String name, String value) {
        properties.put(name, value);
    }

    public Enumeration<String> getKeys() {
        return Collections.enumeration(properties.keySet());
    }

    public JoltParam addParam(String name, JoltParam parameter, JoltParam previous) {
        if (previous != null && (parameterList.isEmpty() || parameterList.get(parameterList.size() - 1) != previous)) {
            throw new IllegalArgumentException("previous parameter is not the list tail");
        }
        parameter.addProperty(PARMNAME, name);
        parameters.put(name, parameter);
        parameterList.add(parameter);
        return parameter;
    }

    @Override
    public String toString() {
        String definition = properties.get("definition");
        return definition != null ? definition : typeName + ":" + name;
    }
}
