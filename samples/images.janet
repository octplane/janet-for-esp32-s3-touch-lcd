# Images: run with `tools/repl.py samples/images.janet`.
# Needs janet/sample.png on the board (it is flashed with the firmware).
# A timer makes the middle image pulse; stop it with (lv/timer-del pulse).

(def scr (lv/screen))
(lv/clean scr)
(lv/set-bg-color scr 0x000000)

(def title (lv/label scr))
(lv/set-text title "PNG from /spiffs")
(lv/set-text-color title 0xffffff)
(lv/align title :top-mid 0 30)

# The same file three times: decoded once, then served from the image cache
(def small-left (lv/image scr))
(lv/set-src small-left "sample.png")
(lv/set-scale small-left 0.5)
(lv/align small-left :bottom-left 0 -20)

(def small-right (lv/image scr))
(lv/set-src small-right "sample.png")
(lv/set-scale small-right 0.5)
(lv/align small-right :bottom-right 0 -20)

(def big (lv/image scr))
(lv/set-src big "sample.png")
(lv/center big)

# Scale between 0.6x and 1.4x
(var phase 0)
(def pulse
  (lv/timer 40
    (fn []
      (+= phase 0.15)
      (lv/set-scale big (+ 1 (* 0.4 (math/sin phase)))))))
