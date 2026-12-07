# Sliders, switches and flex layout. Send it with: tools/repl.py samples/widgets.janet

(def scr (lv/screen))
(lv/clean scr)
(lv/set-bg-color scr 0x101820)

# The screen is 240x280 with rounded corners: keep a margin.
(def col (lv/obj scr))
(lv/set-size col 220 260)
(lv/center col)
(lv/flex col :column)
(lv/set-pad col 16)
(lv/set-gap col 10)
(lv/set-radius col 12)
(lv/set-border col 0 0)

(def lbl (lv/label col))
(lv/set-text lbl "Volume: 50")

# Bars and sliders default to 260 px wide, more than the screen.
(def bar (lv/bar col))
(lv/set-size bar 170 10)
(lv/set-value bar 50)

(def s (lv/slider col))
(lv/set-size s 170 10)
(lv/set-value s 50)
(lv/on s :value-changed
       (fn [o _]
         (lv/set-value bar (lv/value o))
         (lv/set-text lbl (string "Volume: " (lv/value o)))))

(def spin (lv/spinner col))
(lv/set-size spin 40 40)
(lv/hide spin)

(def busy (lv/checkbox col))
(lv/set-text busy "Busy")
(lv/on busy :value-changed
       (fn [o _] (if (lv/checked? o) (lv/show spin) (lv/hide spin))))

(def dim (lv/switch col))
(lv/on dim :value-changed
       (fn [o _] (lv/set-opa col (if (lv/checked? o) 128 255))))
