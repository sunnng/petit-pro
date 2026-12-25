package naiwa.feature;

import android.content.Context;
import android.content.SharedPreferences;
import android.view.View;

/**
 * Bridge between a feature module and the overlay shell.
 * Implemented by naiwa.Overlay; features never touch WindowManager directly.
 */
public interface FeatureHost {
    Context context();

    SharedPreferences prefs();

    int dp(float dp);

    // ---- native bridge (same semantics as naiwa.Overlay static natives) ----
    void action(int action, float value);

    void action3(int action, float a, float b, float c);

    String getPos();

    void setEspMask(int mask);

    void setEspDist(float dist);

    void setAuto(int on, float dist, int delay);

    /** Independent auto-drop switch; intervalMs is clamped to 500..60000. */
    void setAutoDrop(int on, int intervalMs);

    /** kind: 0 auto reel, 1 insect net, 2 sea-hunting (pliers). */
    void setHuntKind(int kind, int on, float dist);

    /** Auto operations: mask bit0=tree, bit1=flower, bit2=crop. */
    void setAutoOp(int on, int mask, float dist, int autoTool);

    String getAutoOpStatus();

    // ---- UI services ----
    void setPanelFocusable(boolean focusable);

    void hideKeyboard();

    void showKeyboard(View v);

    void notifyFeatureChanged(Feature f);

    void toast(String msg);
}
