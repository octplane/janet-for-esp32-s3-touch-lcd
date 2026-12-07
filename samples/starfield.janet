# Depth starfield: run with `tools/repl.py samples/starfield.janet`.
# Stars fly toward you from the center, growing and getting brighter as they come closer.
# Tap the screen to change speed. Stop it with (lv/timer-del stars-timer).

(def w 240)
(def h 280)
(def n 40) # number of stars, each an LVGL object
(def focal 0.6) # how strongly depth spreads stars out from the center
(def near 0.05) # depth where a star is respawned far away
(var speed 0.008) # depth units per frame

(def scr (lv/screen))
(lv/clean scr)
(lv/set-bg-color scr 0x000000)
(math/seedrandom (esp/millis))

# Index 0 is the farthest, 2 the closest: [size color]
(def levels [[1 0x606060] [2 0xa0a0a0] [3 0xffffff]])

(defn rand-xy [] (- (* 2 (math/random)) 1))

(defn spawn [star z]
  (put star :x (* (rand-xy) w 0.5))
  (put star :y (* (rand-xy) h 0.5))
  (put star :z z))

(def stars
  (seq [_ :range [0 n]]
    (def o (lv/obj scr))
    (lv/set-border o 0 0)
    (lv/set-radius o 0)
    (spawn @{:obj o :level -1} (+ near (* (math/random) (- 1 near))))))

(defn step [star]
  (put star :z (- (star :z) speed))
  (def z (star :z))
  (def level (cond (< z 0.25) 2 (< z 0.6) 1 0))
  (def [size color] (levels level))
  (def sx (math/round (+ (/ w 2) (* focal (/ (star :x) z)))))
  (def sy (math/round (+ (/ h 2) (* focal (/ (star :y) z)))))
  # Respawn before the star leaves the screen: off-screen children make the screen scroll.
  (if (or (< z near) (< sx 0) (< sy 0) (> sx (- w size)) (> sy (- h size)))
    (spawn star 1)
    (do
      (unless (= level (star :level)) # restyle only when the depth level changes
        (put star :level level)
        (lv/set-size (star :obj) size size)
        (lv/set-bg-color (star :obj) color))
      (lv/set-pos (star :obj) sx sy))))

(def stars-timer (lv/timer 16 (fn [] (each s stars (step s)))))

(lv/on scr :clicked
       (fn [_ _] (set speed (if (> speed 0.015) 0.004 (* speed 2)))))
