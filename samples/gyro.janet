# Motion sensor: run with `tools/repl.py samples/gyro.janet`.
# Tilt the board to move the square. The labels show acceleration (g),
# rotation (degrees per second) and temperature.
# Stop it with (lv/timer-del motion).
# The sensor is mounted rotated 90 degrees from the screen: the screen's x comes from the
# sensor's y, and the screen's y from the sensor's x (see `tilt`).

(def scr (lv/screen))
(lv/clean scr)
(lv/bg-color scr 0x101820)

(def accel-label (lv/label scr))
(lv/text-color accel-label 0x80ff80)
(lv/align accel-label :top-mid 0 30)

(def gyro-label (lv/label scr))
(lv/text-color gyro-label 0x80c0ff)
(lv/align gyro-label :top-mid 0 50)

(def temp-label (lv/label scr))
(lv/text-color temp-label 0xffc080)
(lv/align temp-label :bottom-mid 0 -20)

(def ball-size 30)
(def ball (lv/obj scr))
(lv/size ball ball-size ball-size)
(lv/bg-color ball 0xff4060)

(def gain 100) # pixels per g of tilt
(defn clamp [v lo hi] (max lo (min hi v)))
# Square position from tilt, checked on the board: tilting right moves it left,
# tilting the bottom edge down (toward you) moves it down
(defn tilt [[ax ay]] [ay (- ax)])
(defn ball-x [tx] (clamp (+ (- 120 (/ ball-size 2)) (* gain tx)) 0 (- 240 ball-size)))
(defn ball-y [ty] (clamp (+ (- 140 (/ ball-size 2)) (* gain ty)) 0 (- 280 ball-size)))

(defn fmt3 [[x y z]] (string/format "%6.2f %6.2f %6.2f" x y z))

(def motion
  (lv/timer 50
    (fn []
      (def {:accel accel :gyro gyro :temp temp} (imu/read))
      (def [tx ty] (tilt accel))
      (lv/pos ball (math/round (ball-x tx)) (math/round (ball-y ty)))
      (lv/set-text accel-label (string "accel " (fmt3 accel)))
      (lv/set-text gyro-label (string "gyro  " (fmt3 gyro)))
      (lv/set-text temp-label (string/format "%.1f °C" temp)))))
