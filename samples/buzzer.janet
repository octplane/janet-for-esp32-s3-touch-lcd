# Buzzer: run with `tools/repl.py samples/buzzer.janet`.
# Six note buttons, and a button that plays a tune from a timer, so the REPL and touch keep working.

(def scr (lv/screen))
(lv/clean scr)
(lv/set-bg-color scr 0x101820)

(def title (lv/label scr))
(lv/set-text title "Tap a note")
(lv/set-text-color title 0xffffff)
(lv/align title :top-mid 0 30)

# Octave 6: the buzzer is louder at high frequencies
(def notes {"C" 1047 "D" 1175 "E" 1319 "F" 1397 "G" 1568 "A" 1760})

(defn note-button [name x y]
  (def btn (lv/button scr))
  (lv/set-size btn 64 50)
  (lv/align btn :center x y)
  (def lbl (lv/label btn))
  (lv/set-text lbl name)
  (lv/center lbl)
  (lv/on btn :pressed (fn [_ _] (buzzer/tone (notes name) 150))))

(each [i name] (pairs ["C" "D" "E" "F" "G" "A"])
  (note-button name (* 75 (- (% i 3) 1)) (if (< i 3) -50 15)))

# Ode to Joy, one note per tick
(def tune ["E" "E" "F" "G" "G" "F" "E" "D" "C" "C" "D" "E" "E" "D" "D"])
(var player nil)
(var pos 0)

(defn stop-tune []
  (when player
    (lv/timer-del player)
    (set player nil)))

(defn play-tune []
  (stop-tune)
  (set pos 0)
  (set player
    (lv/timer 300
      (fn []
        (if (< pos (length tune))
          (do
            (buzzer/tone (notes (tune pos)) 250)
            (++ pos))
          (stop-tune))))))

(def play (lv/button scr))
(lv/set-size play 140 50)
(lv/align play :bottom-mid 0 -30)
(def play-label (lv/label play))
(lv/set-text play-label "Play tune")
(lv/center play-label)
(lv/on play :clicked (fn [_ _] (play-tune)))
