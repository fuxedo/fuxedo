package bea.jolt;

import java.util.Enumeration;
import java.util.LinkedHashMap;
import java.util.Map;

public class JoltRepository {
    private final JoltSession session;
    private final LinkedHashMap<String, JoltDefinition> cache = new LinkedHashMap<String, JoltDefinition>();

    JoltRepository(JoltSession session) {
        this.session = session;
    }

    private static String key(String type, String name) {
        return type + "\u0000" + name;
    }

    public synchronized void setCache(Enumeration<?> definitions) {
        while (definitions.hasMoreElements()) {
            Object value = definitions.nextElement();
            JoltDefinition definition = value instanceof JoltDefinition
                ? (JoltDefinition) value : new JoltDefinition(value.toString());
            cache.put(key(definition.getTypeName(), definition.getName()), definition);
        }
    }

    public synchronized void shareCache(JoltRepository repository) {
        if (repository == null || repository == this) {
            return;
        }
        cache.putAll(repository.snapshot());
    }

    private synchronized Map<String, JoltDefinition> snapshot() {
        return new LinkedHashMap<String, JoltDefinition>(cache);
    }

    public JoltDefinition getDefinition(String type, String name) throws DefinitionException {
        String key = key(type, name);
        synchronized (this) {
            JoltDefinition cached = cache.get(key);
            if (cached != null) {
                return cached;
            }
        }
        JoltDefinition definition = session.lookup(type, name);
        if (definition != null) {
            synchronized (this) {
                cache.put(key, definition);
            }
        }
        return definition;
    }

    public synchronized boolean flushDefinition(String type, String name) {
        return cache.remove(key(type, name)) != null;
    }
}
