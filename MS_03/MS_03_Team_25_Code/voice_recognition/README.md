# Laptop voice bridge (AI twist)

Listens to the laptop microphone, recognises **go car / forward / left / right / stop** with [Vosk](https://alphacephei.com/vosk/) (offline speech recognition, limited to these phrases), and sends each command to the car's Pico W over WiFi (UDP).

## Setup (once)

Needs Python 3.10 or newer. From this `voice_recognition/` folder:

```
python -m venv .venv
.venv\Scripts\python -m pip install -r requirements.txt
```

Download the model `vosk-model-small-en-us-0.15.zip` from https://alphacephei.com/vosk/models and unzip it into `models/`, so that `models/vosk-model-small-en-us-0.15/am` exists. The model is not in git.

## Run

```
.venv\Scripts\python voice_bridge.py --list-mics            # find your mic number
.venv\Scripts\python voice_bridge.py --offline              # test recognition only, no car
.venv\Scripts\python voice_bridge.py --offline --compare    # + full transcript with real confidences
.venv\Scripts\python voice_bridge.py                        # real use: laptop joined to the TEAM25-CAR wifi
```

| Option | Meaning |
|---|---|
| `--mic N` | input device (default: the system default mic) |
| `--offline` | don't send anything, just print what was recognised |
| `--threshold 0.70` | minimum confidence to send a command |
| `--send-unknown` | also send `unknown` for non-command speech (only while waiting for "go car") |
| `--no-fast-stop` | wait for the end of the phrase before sending "stop" |
| `--compare` | also print the full-vocabulary transcript (for tuning) |
| `--no-verify` | don't require the second recognizer to agree (faster, but sound-alikes get through) |
| `--strict-go-car` | require both words "go car" (default: "go" alone is enough) |
| `--level` | print the mic level every second (to check the mic works) |
| `--wav file.wav` | use a 16-bit mono WAV file instead of the mic |
| `--host`, `--port` | the Pico's address (default `192.168.4.1:4210`) |

How a command is accepted: two Vosk recognizers listen to the same audio. One only knows our phrases (it ignores chatter well, but turns "light" into "right"). The other knows the whole English vocabulary (it tells sound-alikes apart). A command is sent only if **both agree**. Forward/left/right/go car must also be said **on their own**, not inside a sentence. "Stop" is the exception: it is never held back for confirmation (a missed stop is dangerous, a false one just halts the car), and it is sent early, before the end of the phrase.

Each line shows the time, what Vosk heard, and the command sent (`>>> FORWARD`). With the car connected, it also shows ACKs, `LINK UP/DOWN` and the car's `STATE`.
