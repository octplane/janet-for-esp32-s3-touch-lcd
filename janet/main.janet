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

# Wi-Fi: reconnect to the network saved by (wifi/connect "ssid" "password") in the REPL
(def net-label (lv/label scr))
(lv/set-text-color net-label 0x80a0c0)
(lv/align net-label :top-mid 0 70)
(try (wifi/connect) ([err] (lv/set-text net-label "no saved network")))
(def net-timer
  (lv/timer 1000
            (fn []
              (def {:state state :ip ip} (wifi/status))
              (unless (= state :off)
                (lv/set-text net-label (if ip ip (string state)))))))
