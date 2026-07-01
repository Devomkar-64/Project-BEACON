import requests
import threading
import time
from SpeechToText import recognize_speech
from TextToSpeech import speak
from twilio.rest import Client
from chatbot import ask_gpt

# =====================================================
# 🔷 CONFIG
# =====================================================

AssistantName = "Phoenix Wing 2"
system_active = False

BACKEND = "https://blah-designate-thirstily.ngrok-free.dev "
FLOOR = 2

CLASSROOMS = {
    1: {1: "V10", 2: "V11", 3: "V12", 4: "V13", 5: "V14", 6: "V15"},
    2: {7: "V10", 8: "V11", 9: "V12", 10: "V13", 11: "V14", 12: "V15"}
}

TEMP_PIN = "V1"
HUM_PIN = "V2"
GAS_PIN = "V0"
FIRE_PIN = "V40"
TERMINAL_PIN = "V20"

TWILIO_SID = "ACf003eb6747cea65dc03df7bc94d345d0"
TWILIO_AUTH = "bd3cc71b98a981dfb9ca552f2fbfd755"
TWILIO_FROM = "+16093072751"
CALL_TO = "+919834899560"

twilio_client = Client(TWILIO_SID, TWILIO_AUTH)

CALL_COOLDOWN = 30
last_call_time = 0
fire_active_floor = {1: False, 2: False}

# =====================================================
# 🔧 SERVER FUNCTIONS
# =====================================================

def update_pin(floor, pin, value):
    url = f"{BACKEND}/pin/update"
    requests.post(url, json={"floor": floor, "pin": pin, "value": value, "source": "phoenix"}, timeout=5)

def get_pin(floor, pin):
    url = f"{BACKEND}/pin/get?floor={floor}&pin={pin}"
    return requests.get(url, timeout=5).text.strip()

def log_terminal(floor, message):
    update_pin(floor, TERMINAL_PIN, message)

# =====================================================
# 🌡 ENVIRONMENT
# =====================================================

def check_environment(floor):
    try:
        temp = float(get_pin(floor, TEMP_PIN))
        hum = float(get_pin(floor, HUM_PIN))
        gas = float(get_pin(floor, GAS_PIN))

        msg = f"Floor {floor}: Temp {temp} degree, Humidity {hum} percent, Gas {gas}."
        speak(msg)
        log_terminal(floor, msg)
    except:
        speak("Unable to fetch environment data.")

# =====================================================
# 💡 LIGHT CONTROL
# =====================================================

def control_all_lights(state):
    for pin in CLASSROOMS[FLOOR].values():
        update_pin(FLOOR, pin, state)


def control_buzzer(state):
    try:
        requests.post(
            f"{BACKEND}/dashboard/buzzer",
            json={"floor": FLOOR, "value": state, "source": "phoenix"},
            timeout=5
        )
    except Exception:
        print("Failed to send buzzer command to backend.")

# =====================================================
# 🔥 FIRE MONITOR
# =====================================================

def get_fire_status(floor):
    try:
        return get_pin(floor, FIRE_PIN)
    except:
        return "0"

def trigger_call(floor):
    global last_call_time
    now = time.time()

    if now - last_call_time < CALL_COOLDOWN:
        return

    try:
        twilio_client.calls.create(
            twiml=f'<Response><Say>Emergency Alert. Fire detected on floor {floor}.</Say></Response>',
            to=CALL_TO,
            from_=TWILIO_FROM
        )
        last_call_time = now
    except:
        print("Twilio call failed.")

def fire_monitor_loop():
    global fire_active_floor

    while True:
        status = get_fire_status(FLOOR)

        if status.lower() == "fire detected" and not fire_active_floor[FLOOR]:
            fire_active_floor[FLOOR] = True
            speak(f"Warning. Fire detected on floor {FLOOR}.")
            log_terminal(FLOOR, "Fire detected!")
            trigger_call(FLOOR)

        elif status.lower() in ["0", "normal", "fire ended"] and fire_active_floor[FLOOR]:
            fire_active_floor[FLOOR] = False
            speak(f"Fire resolved on floor {FLOOR}.")
            log_terminal(FLOOR, "Fire resolved.")

        time.sleep(3)

# =====================================================
# 🎤 COMMAND PROCESSOR
# =====================================================

def execute_command(cmd):

    if "light" in cmd and "on" in cmd:
        control_all_lights(1)
        speak("Lights turned on.")
        return

    if "light" in cmd and "off" in cmd:
        control_all_lights(0)
        speak("Lights turned off.")
        return

    if "buzzer" in cmd and "on" in cmd:
        control_buzzer(1)
        speak("Buzzer activated.")
        return

    if "buzzer" in cmd and "off" in cmd:
        control_buzzer(0)
        speak("Buzzer turned off.")
        return

    if "check environment" in cmd or "temperature" in cmd:
        check_environment(FLOOR)
        return

    # 🧠 Chatbot fallback
    print("🧠 Sending to Groq...")
    response = ask_gpt(cmd)
    print("🤖 AI:", response)
    speak(response)

# =====================================================
# 🚀 MAIN SYSTEM
# =====================================================

if __name__ == "__main__":

    fire_thread = threading.Thread(target=fire_monitor_loop, daemon=True)
    fire_thread.start()

    print("🔥 Fire Monitoring Active")
    print("🎤 Phoenix Wing 2 Active")

    while True:

        if not system_active:
            wake_word = recognize_speech()
            if wake_word and "phoenix" in wake_word.lower():
                system_active = True
                speak("Phoenix Wing 2 activated.")
            continue

        cmd = recognize_speech()
        if not cmd:
            continue

        cmd = cmd.lower()

        if cmd in ["sleep", "go to sleep", "standby"]:
            system_active = False
            speak("Going to standby mode.")
            continue

        if cmd in ["exit", "quit"]:
            speak("System shutting down.")
            break

        execute_command(cmd)
