package com.oplus.inner.view;

import android.util.Log;
import android.view.View;

import java.lang.reflect.Field;

public class ViewWrapper {
    private static final String TAG = "ViewWrapper";

    // COUI views call these from their own scrollTo() and then dispatch
    // onScrollChanged() and invalidate themselves, so only the field is set,
    // as on ColorOS. View.setScrollX/Y() would call back into the overriding
    // scrollTo() and recurse until the stack overflows.
    private static final class ScrollFields {
        static final Field X = field("mScrollX");
        static final Field Y = field("mScrollY");

        private static Field field(String name) {
            try {
                Field f = View.class.getDeclaredField(name);
                f.setAccessible(true);
                return f;
            } catch (ReflectiveOperationException e) {
                throw new IllegalStateException(e);
            }
        }
    }

    public static void setScrollXForColor(View view, int x) {
        if (view == null) {
            return;
        }

        try {
            ScrollFields.X.setInt(view, x);
        } catch (Throwable e) {
            Log.e(TAG, e.toString());
        }
    }

    public static void setScrollYForColor(View view, int y) {
        if (view == null) {
            return;
        }

        try {
            ScrollFields.Y.setInt(view, y);
        } catch (Throwable e) {
            Log.e(TAG, e.toString());
        }
    }

    public static boolean requestAccessibilityFocus(View view) {
        if (view == null) {
            return false;
        }

        try {
            return view.requestAccessibilityFocus();
        } catch (Throwable e) {
            Log.e(TAG, e.toString());
            return false;
        }
    }
}
