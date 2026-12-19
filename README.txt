FERRIC 0.4.0 - a four track tape recorder for the TrimUI Brick Pro.

Plug your synth into the USB adapter, record up to four tracks on a tape,
loop any part of it, and keep every tape on a shelf.

PUTTING IT ON
1. Download FERRIC-for-Brick-Pro.zip from the Releases page and unzip it.
2. Copy the Apps folder onto the SD card (merge if asked).
3. Plug the USB adapter in, synth into its input, headphones or a speaker
   into its output. Open FERRIC from Apps.
   The reels wind up for a moment while it starts; any button skips that.

FIRST TIME
A one-page guide to the buttons comes up (it's in SETUP > QUICK GUIDE later).

MEASURE THE LATENCY (once)
On the SETUP screen, choose MEASURE LATENCY. Patch a cable from the adapter's
output to its input, turn the volume up and press A. FERRIC clicks six times
and listens for them, so your overdubs land exactly in time with the tape.
Unplug the cable afterwards, then press any button: your synth is muted
until you do, so the cable can't howl.

EVERYWHERE
B             play / stop
L2 / R2       change screen: DECK, BENCH, FX, WEATHER, MIXER, SHELF, SETUP
MENU          back to the DECK. On the DECK: what the buttons do, a page for each
              screen (Left/Right turns the pages). Hold to quit; your tape is saved.
To close FERRIC: SETUP > QUIT FERRIC, press A twice (or hold MENU).

DECK
Left / Right  choose a track (1-4)
Up / Down     that track's level
A             arm that track: the tape waits. Play, and it records from your first
              note. A or B ends the take and the tape goes back to where it began,
              so B plays it back. (Armed with the tape playing, your first note
              punches in, in time.) A again before playing: not armed.
              In a loop, A ends the take and it keeps going round for the next layer.
X             undo the last thing: a take, a paste, a bounce... (again to redo)
Y             takes REPLACE what was there, or ADD on top (sound on sound)
START         loop: press at the start, press at the end, it loops. Again: loop off.
              You can keep recording while it loops, and add layers with Y.
SELECT        TAPE TOOLS:
                MUTE the track
                SET THE ZERO HERE / BACK TO THE ZERO (like the counter's zero
                  return; L1 stops at the zero too)
                COPY / CUT THE LOOP: the stretch between the loop points, on the
                  chosen track. PASTE ONTO TRACK n HERE lays it from where the
                  tape is, on any track or any tape (on top, when takes ADD ON).
                  X undoes a cut or a paste.
                CLEAR TRACK n (asks first: A again; X undoes)
                WHAT THE BUTTONS DO
L1 / R1       tap: jump back / forward (start, zero, loop points, end of tape)
              hold: rewind / wind forward
Under the meters, one quiet line shows only what's on: FX (and how many pedals),
WEATHER, the click's tempo, and FREEZE in red. Nothing on: nothing shown.

BENCH  (tape-loop edits on the track chosen on the DECK)
A             put the track on the bench: it loops on its own (the deck loop, or
              2 s around the tape). A again: back to plain tape, settings kept.
L1 / R1       choose what Left/Right moves: START edge, END edge, or SPLICE
              (where the loop starts; the join stays put)
Left / Right  move it (hold to go faster)
Up / Down     varispeed: pitch moves with speed, like real tape
Y             1/2 speed, double speed, normal
X             forwards / backwards / GRAINS (short pieces scattered round the loop)
START         print it onto the track (press twice): along the whole tape, or
              into the deck loop if one is on. X on the DECK undoes it.
SELECT        clear the bench for this track
Benched tracks loop at their own lengths and speeds while the tape rolls, so
they drift against each other. L1 on the DECK (back to the start) lines them
all up again. A track on the bench can't be recorded on: print it or take it off.

FX  (six pedals: SATURATE, WOW, ECHO, SMEAR, DECAY, HISS)
Left / Right  choose a pedal      A        on / off
Up / Down     its first knob      Hold Y + Up / Down   its second knob
X             FREEZE: the SMEAR pedal holds what it hears (X again lets go)
SELECT        where the rack sits: on what you hear (the tape stays clean,
              mixdowns include it) or before the record head (takes go onto
              tape through it)
START         TAPE WHAT YOU HEAR: everything, drift and accidents included, goes
              into a stereo WAV in mixdowns/ (START again to stop). Bring it back
              onto a track from SETUP > BRING IN A WAV.

WEATHER  (chance, on purpose)
Up / Down     choose: SPEED (bench loops wander), KNOBS (pedals turn themselves),
              LEVELS (tracks swell and fade), DROPOUTS, WEAR (old tapes sound old)
Left / Right  how much
A             weather on / calm
Y             ACCIDENT: a few things go differently (bench loops, pedals, pans,
              mutes). Nothing recorded is ever touched.
X             undo the last accident (again for the ones before, up to 16)
SELECT        KEEP: the drift as it is now becomes your settings (X undoes)
START         tape what you hear (as on the FX screen)
The drift rides on top of your settings and is never saved into them.
Mixdowns include the dropouts and wear, not the drift.

MIXER
Up / Down     level
Tap Y         choose a knob: PAN, HIGH EQ (10 kHz), LOW EQ (100 Hz)
Hold Y + Left / Right   turn it (EQ: up to 12 dB either way; bounces include it)
A             mute       X                       solo
Hold Y + A    this track goes through the rack (FX) or stays dry (DRY)
START         bounce: mix the other playing tracks onto this one (press twice)
SELECT        TAPE TOOLS, the same as on the DECK (CLEAR TRACK is there)

SHELF
D-pad         browse your tapes       L1 / R1   a page at a time
A             put that tape in the deck
Hold A        a quick listen (20 s from its loop or start), the deck stays as it is
Y             a new blank tape
X             a new name for it
SELECT        more: COPY THIS TAPE (try something wild on the copy), MIX IT DOWN
              to a stereo WAV, THE OLD NAME BACK, BRING BACK THE LAST ERASED,
              SORT newest first or last played first
START         take it off the shelf (press twice; it goes to erased/, never deleted)

Tapes wear as they're played: on the shelf the labels yellow, the shells
scuff, corners peel. With WEAR turned up, worn tapes sound it too.

SETUP also has
A ON THE DECK  ARMS (waits for sound, the default) or RECORDS NOW (the old way:
              A starts recording straight away and the tape keeps playing after).
SOUND STARTS A TAKE AT  how loud the first sound has to be. Set it just above
              the hiss you see on the IN meter when nothing plays (the red line).
STOP AFTER SILENCE  NEVER (only A or B ends a take: best for drones), or a take
              started by a sound ends by itself after that many seconds of quiet,
              and the quiet tail is trimmed off (the last note's fade is kept).
INPUTS        ONE, or TWO: the left input onto the chosen track and the right onto
              its partner (1+2 or 3+4), both at once, like the Porta One. For a
              stereo synth, or a synth and a pedal chain. X undoes both.
CLICK         a click in your headphones, never recorded: OFF, WHILE ARMED (it
              counts you in and keeps time through the take) or ALWAYS (whenever
              the tape plays). The DECK shows the tempo while it's on.
TEMPO         the click's speed, 40-240 BPM.
ADVANCED      the rarely needed settings are folded away: A (or Left/Right) shows or
              hides them. LATENCY nudges the measured delay (half a millisecond a
              step), TAPE MOTOR is REAL (wind-up) or INSTANT, LONGEST TAPE is how
              much room each tape has (5-30 minutes, from the next time FERRIC opens).
BRING IN A WAV  WAV (8/16/24/32-bit or float) and AIFF files from bring-in/ (and your
              mixdowns and taped output); stereo is mixed to mono, any sample rate:
              Left/Right chooses, A lays it on the track chosen on the DECK from
              where the tape is. X on the DECK undoes it.
SEND OVER WI-FI  A: a code to scan with your iPad or phone's camera (same Wi-Fi;
              a phone's hotspot works anywhere). The page lists your mixdowns and
              taped output, and each tape's tracks as WAVs: tap Download and it
              lands in the Files app. It only exists while that screen is open,
              only sends, and nothing goes out to the internet. B closes it, Y
              looks through the card again. (Mix a tape down first for one stereo
              file: SHELF, SELECT.)
              RECEIVING: off every time the screen opens. Press X, then X again to
              confirm, and the page gets an upload button: send a WAV or AIFF from
              your iPad and it becomes a new tape with the sound on track 1, ready
              to edit (long ones are cut to LONGEST TAPE). X turns it off; closing
              the screen turns it off. While it's on, anyone on the Wi-Fi with the
              code can send. MP3 and M4A can't be read: export a WAV or AIFF first.
POCKET MODE   A: the screen goes dark and the buttons lock; everything keeps
              running. Hold L1 + R1 together to wake it.
LOOK          how FERRIC looks: PORTA ONE (charcoal), PORTASTUDIO (cream),
              CYANOTYPE (blueprint blue) or OXIDE (amber glow). Left/Right changes
              it at once; FERRIC remembers.

QUICK MODE
Press SELECT + START together for a stripped-down four-track: A records on the
next empty track (A again ends the take and the tape winds back), B plays or
stops, X undoes (again to redo), Y starts a new QUICK tape, L1/R1 jump or wind,
MENU shows help. Inputs go to one track at a time. Everything saves itself on a
tape named QUICK (they sit on the SHELF). SELECT + START again goes back to full
FERRIC, on the tape and screen you left (a take in progress is ended first).

SAVING
A blank tape you never record on doesn't clutter the shelf. Tapes save themselves whenever the tape stops, and every 45 seconds while it
plays. Each tape keeps its own sound too: the pedals, where the rack sits, the weather
and which tracks are dry come back when you load it. Each tape is a folder in tapes/ with its four tracks as WAV files, so you
can copy them to a computer and keep working in a DAW.

If something goes wrong, ferric-log.txt and launch-log.txt in this folder say what.

FOR TINKERING
make sim     the tape machine on a PC: timing, loops, undo, saving, weather, every screen
make brick   the whole app on a pretend Brick: a first session, a second launch,
             a run with no adapter that records until the tape is full, and a
             run of Quick mode and receiving a WAV over the Wi-Fi page
Both run on every push (GitHub Actions) before the Brick build.
