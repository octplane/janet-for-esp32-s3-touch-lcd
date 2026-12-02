# Motion sensor: run with `tools/repl.py samples/gyro.janet`.
# Tilt the board: the square moves like the bubble of a spirit level, toward the raised side.
# The labels show acceleration (g), rotation (degrees per second) and temperature.
# Stop it with (lv/timer-del motion).

(def scr (lv/screen))
(lv/clean scr)
(lv/set-bg-color scr 0x101820)

(def accel-label (lv/label scr))
(lv/set-text-color accel-label 0x80ff80)
(lv/align accel-label :top-mid 0 30)

(def gyro-label (lv/label scr))
(lv/set-text-color gyro-label 0x80c0ff)
(lv/align gyro-label :top-mid 0 50)

(def temp-label (lv/label scr))
(lv/set-text-color temp-label 0xffc080)
(lv/align temp-label :bottom-mid 0 -20)

(def ball-size 30)
(def ball (lv/obj scr))
(lv/set-size ball ball-size ball-size)
(lv/set-bg-color ball 0xff4060)

(def gain 100) # pixels per g of tilt
(defn clamp [v lo hi] (max lo (min hi v)))
(defn ball-x [x] (clamp (+ (- 120 (/ ball-size 2)) (* gain x)) 0 (- 240 ball-size)))
(defn ball-y [y] (clamp (+ (- 140 (/ ball-size 2)) (* gain y)) 0 (- 280 ball-size)))

(defn fmt3 [[x y z]] (string/format "%6.2f %6.2f %6.2f" x y z))

(def motion
  (lv/timer 50
    (fn []
      (def {:accel accel :gyro gyro :temp temp} (imu/read))
      (def [x y] accel) # screen axes: x toward the right edge, y toward the bottom edge
      (lv/set-pos ball (math/round (ball-x x)) (math/round (ball-y y)))
      (lv/set-text accel-label (string "accel " (fmt3 accel)))
      (lv/set-text gyro-label (string "gyro  " (fmt3 gyro)))
      (lv/set-text temp-label (string/format "%.1f °C" temp)))))
