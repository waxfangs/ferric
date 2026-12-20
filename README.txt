FERRIC 0.5.0 - a four track tape recorder for the TrimUI Brick Pro.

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
L2 / R2       change screen: DECK, BENCH, SHELF, SETUP
Right stick   push left/right: scrub (a nudge creeps along, all the way winds;
              let go and it carries on as it was). On the DECK: click to zoom in
              around the playhead (again: the whole tape), up/down zooms in and out.
Volume +/-    the Brick's own buttons. Through a USB adapter they turn FERRIC's
              volume (SETUP > LEVEL); through the Brick's jack, the system's.
MENU          what the buttons do, on whichever screen you're on (Left/Right turns
              the pages). Hold to quit; your tape is saved.
To close FERRIC: SETUP > QUIT FERRIC, press A twice (or hold MENU).

DECK
Up / Down     choose a track (1-4)
Left / Right  that track's level: Right turns it up, Left turns it down
A             arm that track: the tape waits. Play, and it records from your first
              note. A or B ends the take and the tape goes back to where it began,
              so B plays it back. (Armed with the tape playing, your first note
              punches in, in time.) A again before playing: not armed.
              In a loop, A ends the take and it keeps going round for the next layer.
X             undo the last thing: a take, a paste, a bounce... (again to redo)
Y             tap: mute (or unmute) that track.
              hold: hear that track alone; let go and they're all back.
              (Up/Down while holding Y hears another track alone.)
START         loop: press at the start, press at the end, it loops. Again: loop off.
              You can keep recording while it loops, and add layers (TAKES ADD ON TOP).
SELECT        TAPE TOOLS:
                TAKES: REPLACE what was there, or ADD ON TOP (sound on sound).
                  Left/Right (or A) flips it. The DECK shows which.
                PAN it: Left/Right, from LEFT through CENTRE to RIGHT
                SET THE ZERO HERE (like the counter's zero return: L1 stops there)
                COPY / CUT THE LOOP: the stretch between the loop points, on the
                  chosen track. PASTE ONTO TRACK n HERE lays it from where the
                  tape is, on any track or any tape (on top, when takes ADD ON).
                  X undoes a cut or a paste.
                BOUNCE THE OTHERS ONTO n: mix the other playing tracks onto this
                  one (asks first: A again; X undoes)
                CLEAR TRACK n (asks first: A again; X undoes)
L1 / R1       tap: jump back / forward (start, zero, loop points, end of tape)
              hold: rewind / wind forward
Under the meters, the click's tempo shows while the click is on.

BENCH  (slow it down, turn it round)
All four tracks, each a little loop of tape. A changed track loops the whole
track (or the deck loop, if one is on) at its own speed while the tape rolls.
Up / Down     choose a track, as on the DECK
Left / Right  slower / faster (hold to go further). Pitch moves with speed, like
              real tape, and it glides there like a tape motor. It rests at
              x0.5, x1 and x2: press again to go past.
A             reverse the tape, right where it is
Y             back to normal
START         print it onto the track (press twice): along the whole tape, or
              into the deck loop if one is on. X undoes it.
X             undo the last thing, as on the DECK
Left stick    up / down bends the speed and pitch, up to 3 semitones, like
              pressing on the reel. Let go and it springs back.
L1 on the DECK (back to the start) lines the loops up again. A changed track
can't be recorded on or edited: on the DECK, A (pressed twice) prints it first,
or Y here makes it normal.

SHELF
D-pad         browse your tapes       L1 / R1   a page at a time
A             put that tape in the deck
Hold A        a quick listen (20 s from its loop or start), the deck stays as it is
Y             a new blank tape
X             a new name for it
SELECT        more: COPY THIS TAPE (try something wild on the copy), MIX IT DOWN
              to a stereo WAV
START         delete the tape for good (press twice; there's no undo)

SETUP also has
INPUT GAIN    how loud your synth comes in: loud on the IN meter, but not red.
HEAR THE INPUT  your synth through the Brick: ALWAYS, WHILE RECORDING or OFF.
OUTPUT        the USB adapter or the Brick's own jack. LEVEL: the overall volume.
SOUND STARTS A TAKE AT  how loud the first sound has to be. Set it just above
              the hiss you see on the IN meter when nothing plays (the red line).
INPUTS        ONE, or TWO: the left input onto the chosen track and the right onto
              its partner (1+2 or 3+4), both at once, like the Porta One. For a
              stereo synth, or a synth and a pedal chain. X undoes both.
CLICK         a click in your headphones, never recorded: OFF, WHILE ARMED (it
              counts you in and keeps time through the take) or ALWAYS (whenever
              the tape plays). The DECK shows the tempo while it's on.
TEMPO         the click's speed, 40-240 BPM.
SNAP TO THE BEAT  on: loop points (START) and PASTE land on the nearest beat,
              counted from the zero (or the start of the tape). The ruler shows
              the beats and the click keeps to them.
ADVANCED      the rarely needed settings are folded away: A (or Left/Right) shows or
              hides them. A ON THE DECK, STOP AFTER SILENCE and ADD-ON TAKES KEEP
              (how much of the old take stays under an ADD take) are here. So are
              LATENCY, which nudges the measured delay (half a millisecond a
              step), and LONGEST TAPE is how
              much room each tape has (5-30 minutes, from the next time FERRIC opens).
  A ON THE DECK  ARMS (waits for sound, the default) or RECORDS NOW (the old way:
              A starts recording straight away and the tape keeps playing after).
  STOP AFTER SILENCE  NEVER (only A or B ends a take: best for drones), or a take
              started by a sound ends by itself after that many seconds of quiet,
              and the quiet tail is trimmed off (the last note's fade is kept).
BRING IN A WAV  WAV (8/16/24/32-bit or float) and AIFF files from bring-in/ (and your
              mixdowns); stereo is mixed to mono, any sample rate:
              Left/Right chooses, A lays it on the track chosen on the DECK from
              where the tape is. X on the DECK undoes it.
SEND OVER WI-FI  A: a code to scan with your iPad or phone's camera (same Wi-Fi;
              a phone's hotspot works anywhere). The page lists your mixdowns,
              and each tape's tracks as WAVs: tap Download and it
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

SAVING
A blank tape you never record on doesn't clutter the shelf. Tapes save themselves whenever the tape stops, and every 45 seconds while it
plays. Each tape is a folder in tapes/ with its four tracks as WAV files, so you
can copy them to a computer and keep working in a DAW.

If something goes wrong, ferric-log.txt and launch-log.txt in this folder say what.

FOR TINKERING
make sim     the tape machine on a PC: timing, loops, undo, saving, every screen
make brick   the whole app on a pretend Brick: a first session, a second launch,
             a run with no adapter that records until the tape is full, and a
             run receiving a WAV over the Wi-Fi page
Both run on every push (GitHub Actions) before the Brick build.
