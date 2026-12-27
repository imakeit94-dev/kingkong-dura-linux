;;; rime-py.scm -- Rime-backed Chinese Pinyin IM for uim + Phosh Stevia.
;;;
;;; Overrides uim's built-in single-char 'py' IM by talking over a Unix domain
;;; socket to rime-uim-daemon (librime + luna_pinyin_simp + essay.txt).

(require "fileio.scm")
(require "socket.scm")
(require "util.scm")

(define rime-py-socket-path
  (or (getenv "RIME_UIM_SOCKET")
      (let ((rt (getenv "XDG_RUNTIME_DIR")))
        (if rt
            (string-append rt "/rime-uim.sock")
            "/run/user/1000/rime-uim.sock"))))

(define-record 'rime-py-context
  (append
   context-rec-spec
   '((fd            #f)
     (port          #f)
     (mode          1)    ;; 1 = Chinese Rime, 0 = English direct
     (composing     #f)
     (preedit       "")
     (cands         ())
     (cand-active   #f)
     (just-selected #f))))

(define (rime-py-disconnect! rc)
  (let ((fd (rime-py-context-fd rc)))
    (if (and fd (>= fd 0))
        (guard (err (else #f))
          (file-close fd)))
    (rime-py-context-set-fd! rc #f)
    (rime-py-context-set-port! rc #f)))

(define (rime-py-connect! rc)
  (or (rime-py-context-port rc)
      (guard (err (else #f))
        (let ((fd (unix-domain-socket-connect rime-py-socket-path)))
          (if (and fd (>= fd 0))
              (let ((port (open-file-port fd)))
                (rime-py-context-set-fd! rc fd)
                (rime-py-context-set-port! rc port)
                port)
              #f)))))

(define (rime-py-exchange-once rc cmd)
  (let ((port (rime-py-connect! rc)))
    (if (not port)
        #f
        (guard (err (else
                     (rime-py-disconnect! rc)
                     #f))
          (file-display cmd port)
          (file-newline port)
          (let loop ((lines '()))
            (let ((line (file-read-line port)))
              (cond
               ((or (not line) (eof-object? line))
                (rime-py-disconnect! rc)
                #f)
               ((string=? line "E")
                (reverse lines))
               (else
                (loop (cons line lines))))))))))

(define (rime-py-rpc rc cmd)
  (or (rime-py-exchange-once rc cmd)
      (begin
        (rime-py-disconnect! rc)
        (rime-py-exchange-once rc cmd))))

(define (rime-py-set-mode! rc mode)
  (let ((m (if (and (integer? mode) (= mode 0)) 0 1)))
    (rime-py-context-set-just-selected! rc #f)
    (rime-py-context-set-mode! rc m)
    (let ((resp (rime-py-rpc rc (string-append "M " (number->string m)))))
      (if resp
          (rime-py-apply-response rc resp)))
    (guard (err (else #f))
      (context-update-widgets rc))))

(define (rime-py-update-props rc)
  (guard (err (else #f))
    (context-update-widgets rc)))

(register-action 'action_generic_off
                 (lambda (rc)
                   (list 'off "英" "English" "English direct mode"))
                 (lambda (rc)
                   (= (rime-py-context-mode rc) 0))
                 (lambda (rc)
                   (rime-py-set-mode! rc 0)))

(register-action 'action_generic_on
                 (lambda (rc)
                   (list 'on "中" "中文" "Rime Pinyin mode"))
                 (lambda (rc)
                   (= (rime-py-context-mode rc) 1))
                 (lambda (rc)
                   (rime-py-set-mode! rc 1)))

(define default-widget_rime_py_mode 'action_generic_on)
(register-widget 'widget_rime_py_mode
                 (activity-indicator-new '(action_generic_off action_generic_on))
                 (actions-new '(action_generic_off action_generic_on)))

(define (rime-py-line-val line)
  (if (> (string-length line) 2)
      (substring line 2 (string-length line))
      ""))

(define (rime-py-apply-response rc lines)
  (let ((handled #f)
        (commit "")
        (preedit "")
        (cands '())
        (new-mode (rime-py-context-mode rc)))
    (for-each
     (lambda (line)
       (if (>= (string-length line) 1)
           (let ((tag (substring line 0 1)))
             (cond
              ((string=? tag "H")
               (set! handled (string=? (rime-py-line-val line) "1")))
              ((string=? tag "M")
               (set! new-mode (if (string=? (rime-py-line-val line) "1") 1 0)))
              ((string=? tag "C")
               (set! commit (rime-py-line-val line)))
              ((string=? tag "P")
               (set! preedit (rime-py-line-val line)))
              ((string=? tag "A")
               (set! cands (cons (rime-py-line-val line) cands)))))))
     lines)
    (set! cands (reverse cands))
    (let ((mode-changed? (not (= new-mode (rime-py-context-mode rc)))))
      (rime-py-context-set-mode! rc new-mode)
      (if mode-changed?
          (rime-py-update-props rc)))
    (if (> (string-length commit) 0)
        (im-commit rc commit))
    (rime-py-context-set-preedit! rc preedit)
    (rime-py-context-set-composing! rc (> (string-length preedit) 0))
    (im-clear-preedit rc)
    (if (> (string-length preedit) 0)
        (im-pushback-preedit rc preedit-underline preedit))
    (im-update-preedit rc)
    (rime-py-context-set-cands! rc cands)
    (let ((n (length cands)))
      (if (> n 0)
          (begin
            (rime-py-context-set-cand-active! rc #t)
            (im-activate-candidate-selector rc n n))
          (if (rime-py-context-cand-active rc)
              (begin
                (rime-py-context-set-cand-active! rc #f)
                (im-deactivate-candidate-selector rc)))))
    handled))

(define (rime-py-key->keysym key)
  (cond
   ((integer? key) key)
   ((eq? key 'return)    65293)
   ((eq? key 'backspace) 65288)
   ((eq? key 'escape)    65307)
   ((eq? key 'tab)       65289)
   ((eq? key 'delete)    65535)
   ((eq? key 'left)      65361)
   ((eq? key 'up)        65362)
   ((eq? key 'right)     65363)
   ((eq? key 'down)      65364)
   (else #f)))

(define (rime-py-state->mask state)
  (let ((s (if (integer? state) state 0)))
    (+ (if (not (= (logand s 1) 0)) 1 0)   ;; Shift
       (if (not (= (logand s 2) 0)) 4 0)   ;; Control (uim=2 -> X11=4)
       (if (not (= (logand s 4) 0)) 8 0)))) ;; Alt (uim=4 -> X11=8)

(define (rime-py-init id im arg)
  (let ((rc (rime-py-context-new id im)))
    (rime-py-context-set-mode! rc 1)
    (rime-py-context-set-widgets! rc '(widget_rime_py_mode))
    rc))

(define (rime-py-release rc)
  (rime-py-disconnect! rc))

(define (rime-py-mode rc mode)
  (let ((m (if (and (integer? mode) (= mode 0)) 0 1)))
    (rime-py-context-set-mode! rc m)
    (rime-py-rpc rc (string-append "M " (number->string m)))
    (rime-py-update-props rc)))

(define (rime-py-key-press rc key state)
  (cond
   ;; Stevia sends UKey_Return immediately after set-candidate-index.
   ((and (eq? key 'return) (rime-py-context-just-selected rc))
    (rime-py-context-set-just-selected! rc #f)
    #t)
   ;; Stevia sends UKey_Escape via set_preedit(NULL) after committing a candidate.
   ((and (eq? key 'escape) (not (rime-py-context-composing rc)))
    #t)
   ((= (rime-py-context-mode rc) 0)
    (im-commit-raw rc))
   (else
    (rime-py-context-set-just-selected! rc #f)
    (let ((sym (rime-py-key->keysym key)))
      (if (not sym)
          (im-commit-raw rc)
          (let* ((mask (rime-py-state->mask state))
                 (resp (rime-py-rpc rc (string-append "K "
                                                      (number->string sym)
                                                      " "
                                                      (number->string mask)))))
            (if (not resp)
                (im-commit-raw rc)
                (if (not (rime-py-apply-response rc resp))
                    (im-commit-raw rc)))))))))

(define (rime-py-key-release rc key state)
  #f)

(define (rime-py-reset rc)
  (rime-py-context-set-just-selected! rc #f)
  (let ((resp (rime-py-rpc rc "R")))
    (if resp
        (rime-py-apply-response rc resp)
        (begin
          (rime-py-context-set-composing! rc #f)
          (rime-py-context-set-preedit! rc "")
          (rime-py-context-set-cands! rc '())
          (im-clear-preedit rc)
          (im-update-preedit rc)
          (if (rime-py-context-cand-active rc)
              (begin
                (rime-py-context-set-cand-active! rc #f)
                (im-deactivate-candidate-selector rc)))))))

(define (rime-py-get-candidate rc idx accel-enum-hint)
  (let* ((cands (rime-py-context-cands rc))
         (str (if (and (>= idx 0) (< idx (length cands)))
                  (list-ref cands idx)
                  "")))
    (list str "" "")))

(define (rime-py-set-candidate-index rc idx)
  (let ((resp (rime-py-rpc rc (string-append "S " (number->string idx)))))
    (if resp
        (begin
          (rime-py-context-set-just-selected! rc #t)
          (rime-py-apply-response rc resp)))))

(define (rime-py-prop-activate rc message)
  (context-prop-activate-handler rc message))

(define (rime-py-focus-in rc)
  (rime-py-update-props rc))

(define (rime-py-focus-out rc)
  #f)

(register-im
 'py
 "zh_CN"
 "UTF-8"
 "Rime Pinyin"
 "Chinese Pinyin input powered by librime"
 #f
 rime-py-init
 rime-py-release
 rime-py-mode
 rime-py-key-press
 rime-py-key-release
 rime-py-reset
 rime-py-get-candidate
 rime-py-set-candidate-index
 rime-py-prop-activate
 #f
 rime-py-focus-in
 rime-py-focus-out
 #f
 #f)
