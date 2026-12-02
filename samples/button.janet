# Runs at boot. Everything defined here stays available in the REPL.
# Keep it returning: the REPL starts after it, and touch handlers only run while the REPL waits.

(def scr (lv/screen))
(lv/clean scr)
(lv/set-bg-color scr 0x101820)

(def title (lv/label scr))
(lv/set-text title "Hello from Janet")
(lv/set-text-color title 0xffffff)
(lv/align title :top-mid 0 40)

(var taps 0)
(def btn (lv/button scr))
(lv/set-size btn 140 60)
(lv/align btn :bottom-left)
(def btn-label (lv/label btn))
(lv/set-text btn-label "Tap me")
(lv/center btn-label)
(lv/on btn :clicked
       (fn [_ _]
         (++ taps)
         (lv/set-text btn-label (string "Taps: " taps))))
