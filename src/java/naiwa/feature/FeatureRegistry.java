package naiwa.feature;

import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.LinkedHashSet;
import java.util.List;

/** Ordered, duplicate-safe registry of feature modules. Insertion order = list order. */
public final class FeatureRegistry {
    private FeatureRegistry() { }

    private static final LinkedHashMap<String, Feature> FEATURES = new LinkedHashMap<String, Feature>();

    /** @return true if registered; false if null or id already taken. */
    public static synchronized boolean register(Feature f) {
        if (f == null || f.id() == null || f.id().length() == 0) return false;
        if (FEATURES.containsKey(f.id())) return false;
        FEATURES.put(f.id(), f);
        return true;
    }

    public static synchronized Feature unregister(String id) {
        if (id == null) return null;
        return FEATURES.remove(id);
    }

    public static synchronized Feature find(String id) {
        return id == null ? null : FEATURES.get(id);
    }

    public static synchronized Feature[] all() {
        return FEATURES.values().toArray(new Feature[0]);
    }

    public static synchronized int size() {
        return FEATURES.size();
    }

    /** Distinct categories in registration order. */
    public static synchronized String[] orderedCategories() {
        LinkedHashSet<String> set = new LinkedHashSet<String>();
        for (Feature f : FEATURES.values()) set.add(f.category());
        return set.toArray(new String[0]);
    }

    public static synchronized void attachAll(FeatureHost host) {
        for (Feature f : new ArrayList<Feature>(FEATURES.values())) {
            try {
                f.onAttach(host);
            } catch (Throwable ignored) {
            }
        }
    }

    public static synchronized List<Feature> snapshot() {
        return new ArrayList<Feature>(FEATURES.values());
    }
}
