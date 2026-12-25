package naiwa.features;

import android.content.Context;
import android.graphics.Typeface;
import android.text.Editable;
import android.text.InputType;
import android.text.TextWatcher;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.view.inputmethod.EditorInfo;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.TextView;

import naiwa.feature.Feature;
import naiwa.feature.FeatureHost;
import naiwa.ui.UiKit;

/** Teleport: read current player position into X/Y/Z fields, or send typed coordinates. */
public class TeleportFeature extends Feature {
    private String tx = "";
    private String ty = "";
    private String tz = "";

    @Override
    public String id() {
        return "tp";
    }

    @Override
    public String title() {
        return "\u5750\u6807\u4f20\u9001";
    }

    @Override
    public String glyph() {
        return "\u79fb";
    }

    @Override
    public String category() {
        return "\u89d2\u8272";
    }

    @Override
    public String keywords() {
        return "teleport tp \u4f20\u9001 \u5750\u6807 \u4f4d\u7f6e xyz \u8df3\u8f6c";
    }

    @Override
    public int accent() {
        return UiKit.ACCENT_VIOLET;
    }

    @Override
    public boolean hasToggle() {
        return false;
    }

    @Override
    public String badge(FeatureHost host) {
        return "\u5c31\u7eea";
    }

    @Override
    public String subtitle(FeatureHost host) {
        return "\u8bfb\u53d6\u5f53\u524d\u4f4d\u7f6e\uff0c\u6216\u586b\u5199 X / Y / Z \u540e\u4f20\u9001";
    }

    private EditText makeInput(final FeatureHost host, final String hint, String initial, final int accent) {
        final Context c = host.context();
        final EditText et = new EditText(c);
        et.setHint(hint);
        et.setText(initial);
        et.setTextSize(13f);
        et.setTextColor(accent);
        et.setHintTextColor(UiKit.withAlpha(accent, 0x80));
        et.setGravity(Gravity.CENTER);
        et.setSingleLine(true);
        final boolean lastField = "Z".equals(hint);
        et.setImeOptions((lastField ? EditorInfo.IME_ACTION_DONE : EditorInfo.IME_ACTION_NEXT)
                | EditorInfo.IME_FLAG_NO_EXTRACT_UI);
        et.setInputType(InputType.TYPE_CLASS_NUMBER | InputType.TYPE_NUMBER_FLAG_DECIMAL | InputType.TYPE_NUMBER_FLAG_SIGNED);
        et.setBackground(UiKit.rrStroke(0x14FFFFFF, 0x33FFFFFF, host.dp(1f), host.dp(10f)));
        et.setPadding(host.dp(6f), host.dp(10f), host.dp(6f), host.dp(10f));
        et.setSelectAllOnFocus(true);
        et.setTag(hint);
        et.setOnFocusChangeListener(new View.OnFocusChangeListener() {
            public void onFocusChange(View v, boolean hasFocus) {
                if (hasFocus) {
                    host.setPanelFocusable(true);
                    host.showKeyboard(v);
                }
            }
        });
        et.setOnClickListener(new View.OnClickListener() {
            public void onClick(View v) {
                host.setPanelFocusable(true);
                v.requestFocus();
                host.showKeyboard(v);
            }
        });
        et.setOnEditorActionListener(new TextView.OnEditorActionListener() {
            public boolean onEditorAction(TextView v, int actionId, KeyEvent event) {
                if (actionId == EditorInfo.IME_ACTION_DONE) {
                    host.hideKeyboard();
                    v.clearFocus();
                    host.setPanelFocusable(false);
                    return true;
                }
                return false;
            }
        });
        et.setOnKeyListener(new View.OnKeyListener() {
            public boolean onKey(View v, int keyCode, KeyEvent event) {
                if (keyCode == KeyEvent.KEYCODE_BACK && event.getAction() == KeyEvent.ACTION_UP) {
                    host.hideKeyboard();
                    v.clearFocus();
                    host.setPanelFocusable(false);
                    return true;
                }
                return false;
            }
        });
        et.addTextChangedListener(new TextWatcher() {
            public void beforeTextChanged(CharSequence s, int start, int count, int after) { }

            public void onTextChanged(CharSequence s, int start, int before, int count) { }

            public void afterTextChanged(Editable s) {
                String tag = String.valueOf(et.getTag());
                if ("X".equals(tag)) tx = s.toString();
                else if ("Y".equals(tag)) ty = s.toString();
                else if ("Z".equals(tag)) tz = s.toString();
            }
        });
        return et;
    }

    @Override
    public void buildBody(final FeatureHost host, final LinearLayout body) {
        final Context c = host.context();
        final int accent = accent();

        TextView label = UiKit.text(c, "\u76ee\u6807\u5750\u6807  ( X / Y / Z )", 11f, UiKit.TEXT_FAINT);
        label.setLetterSpacing(0.05f);
        body.addView(label);

        final EditText ex = makeInput(host, "X", tx, accent);
        final EditText ey = makeInput(host, "Y", ty, accent);
        final EditText ez = makeInput(host, "Z", tz, accent);
        LinearLayout row = new LinearLayout(c);
        row.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams p1 = new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f);
        p1.topMargin = host.dp(6f);
        p1.rightMargin = host.dp(4f);
        LinearLayout.LayoutParams p2 = new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f);
        p2.topMargin = host.dp(6f);
        p2.leftMargin = host.dp(4f);
        p2.rightMargin = host.dp(4f);
        LinearLayout.LayoutParams p3 = new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f);
        p3.topMargin = host.dp(6f);
        p3.leftMargin = host.dp(4f);
        row.addView(ex, p1);
        row.addView(ey, p2);
        row.addView(ez, p3);
        body.addView(row, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));

        LinearLayout actRow = new LinearLayout(c);
        actRow.setOrientation(LinearLayout.HORIZONTAL);

        final TextView[] holder = new TextView[2];
        TextView readBtn = UiKit.button(c, "\u8bfb\u53d6\u5f53\u524d", 0x14FFFFFF, UiKit.TEXT, host.dp(12f), host.dp(42f), 0x33FFFFFF, new View.OnClickListener() {
            public void onClick(View v) {
                String s = host.getPos();
                if (s == null || s.trim().length() == 0) {
                    host.toast("\u5c1a\u672a\u8bfb\u53d6\u5230\u4f4d\u7f6e\uff0c\u8bf7\u8fdb\u5165\u4e16\u754c\u540e\u91cd\u8bd5");
                    return;
                }
                String[] p = s.trim().split("\\s+");
                if (p.length < 3) {
                    host.toast("\u4f4d\u7f6e\u6570\u636e\u4e0d\u5b8c\u6574");
                    return;
                }
                tx = p[0]; ty = p[1]; tz = p[2];
                ex.setText(tx); ey.setText(ty); ez.setText(tz);
                host.hideKeyboard();
                host.setPanelFocusable(false);
            }
        });
        TextView tpBtn = UiKit.button(c, "\u4f20\u9001\u5230\u76ee\u6807", accent, UiKit.TEXT_ON_ACCENT, host.dp(12f), host.dp(42f), 0x55000000, new View.OnClickListener() {
            public void onClick(View v) {
                float x, y, z;
                try {
                    x = Float.parseFloat(ex.getText().toString().trim());
                    y = Float.parseFloat(ey.getText().toString().trim());
                    z = Float.parseFloat(ez.getText().toString().trim());
                    if (Float.isNaN(x) || Float.isNaN(y) || Float.isNaN(z)
                            || Float.isInfinite(x) || Float.isInfinite(y) || Float.isInfinite(z)) {
                        throw new NumberFormatException("non-finite");
                    }
                } catch (Throwable t) {
                    host.toast("\u8bf7\u8f93\u5165\u6709\u6548\u7684 X / Y / Z \u6570\u503c");
                    return;
                }
                host.action3(101, x, y, z);
                host.hideKeyboard();
                host.setPanelFocusable(false);
                host.toast("\u5df2\u53d1\u9001\u4f20\u9001\u8bf7\u6c42");
            }
        });
        LinearLayout.LayoutParams l1 = new LinearLayout.LayoutParams(0, host.dp(42f), 1f);
        l1.topMargin = host.dp(10f);
        l1.rightMargin = host.dp(4f);
        LinearLayout.LayoutParams l2 = new LinearLayout.LayoutParams(0, host.dp(42f), 1.2f);
        l2.topMargin = host.dp(10f);
        l2.leftMargin = host.dp(4f);
        actRow.addView(readBtn, l1);
        actRow.addView(tpBtn, l2);
        body.addView(actRow, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));

        TextView hint = UiKit.text(c,
                "\u5750\u6807\u4e3a\u6e38\u620f\u4e16\u754c\u5750\u6807\uff1b\u670d\u52a1\u7aef\u6821\u9a8c\u5931\u8d25\u65f6\u89d2\u8272\u4f1a\u7559\u5728\u539f\u5730\u3002",
                11f, UiKit.TEXT_FAINT);
        hint.setLineSpacing(host.dp(3f), 1f);
        LinearLayout.LayoutParams hlp = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        hlp.topMargin = host.dp(10f);
        body.addView(hint, hlp);
    }
}
