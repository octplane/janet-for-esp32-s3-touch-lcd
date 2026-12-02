# HTTP client: run with `tools/repl.py samples/http.janet`.
# Needs Wi-Fi: run (wifi/connect "ssid" "password") once in the REPL first.
# Tap the button to fetch `url` and show the status, the content type and the start of the body.
# To fetch another page: (set url "http://...") in the REPL, then tap again.
# The request blocks the REPL and touch until it ends (10 s at most without data).

(var url "https://example.com")

(def scr (lv/screen))
(lv/clean scr)
(lv/set-bg-color scr 0x101820)

(def title (lv/label scr))
(lv/set-text title url)
(lv/set-text-color title 0xffffff)
(lv/align title :top-mid 0 30)

# A label with a fixed width wraps its text
(def result (lv/label scr))
(lv/set-size result 210 140)
(lv/set-text-color result 0x80a0c0)
(lv/align result :top-mid 0 60)
(lv/set-text result "Tap Fetch")

(defn fetch []
  (lv/set-text title url)
  (def start (esp/millis))
  (def text
    (try
      (let [r (http/get url)
            body (r :body)]
        (string/format "%d  %s  %d ms\n%d bytes\n\n%s"
                       (r :status)
                       (or ((r :headers) "content-type") "?")
                       (- (esp/millis) start)
                       (length body)
                       (string/slice body 0 (min 120 (length body)))))
      ([err] (string "Error: " err))))
  (lv/set-text result text))

(def btn (lv/button scr))
(lv/set-size btn 140 50)
(lv/align btn :bottom-mid 0 -30)
(def btn-label (lv/label btn))
(lv/set-text btn-label "Fetch")
(lv/center btn-label)
# The label shows "Loading" at once: the display runs in its own task while Janet waits
(lv/on btn :clicked (fn [_ _] (lv/set-text result "Loading...") (fetch)))
