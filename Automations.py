import requests
import threading
import time
import re
from SpeechToText import recognize_speech
from TextToSpeech import speak
from twilio.rest import Client
from chatbot import ask_gpt

# =====================================================
# 🔷 CONFIG
# =====================================================

AssistantName = "Phoenix Wing 2"
system_active = False

FLOOR_TOKENS = {
    1: "tyhXFNiqrGV0P0p8aceljo_DgjVI7KYi",
    2: "13Ce8jEq6dCwzz68toCHd-H1Ziqg41gu"
}

CLASSROOMS = {
    1: {1: "V10", 2: "V14", 3: "V13", 4: "V12", 5: "V11", 6: "V15"},
    2: {7: "V10", 8: "V11", 9: "V12", 10: "V13", 11: "V14", 12: "V15"}
}

TEMP_PIN = "V0"
HUM_PIN = "V1"
GAS_PIN = "V2"
FIRE_PIN = "V40"
TERMINAL_PIN = "V20"

TWILIO_SID = "ACb9b63cf8b67441cfa36f84313ec8a1f6"
TWILIO_AUTH = "7140f330648de0554d2f9de577a87d31"
TWILIO_FROM = "+14255376357"
CALL_TO = "+919834899560"

twilio_client = Client(TWILIO_SID, TWILIO_AUTH)   
CALL_COOLDOWN = 30
last_call_time = 0
fire_active_floor = {2: False}

# =====================================================
# 🔧 BLYNK FUNCTIONS
# =====================================================

def update_pin(floor, pin, value):
    token = FLOOR_TOKENS[floor]
    url = f"https://blynk.cloud/external/api/update?token={token}&{pin}={value}"
    requests.get(url, timeout=5)

def get_pin(floor, pin):
    token = FLOOR_TOKENS[floor]
    url = f"https://blynk.cloud/external/api/get?token={token}&{pin}"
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

def control_classroom(room, state):
    for floor in CLASSROOMS:
        if room in CLASSROOMS[floor]:
            pin = CLASSROOMS[floor][room]
            update_pin(floor, pin, state)
            return

def control_all_lights(state):
    for floor in FLOOR_TOKENS:
        for pin in CLASSROOMS[floor].values():
            update_pin(floor, pin, state)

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
        status = get_fire_status(2)

        if status == "1" and not fire_active_floor[2]:
            fire_active_floor[2] = True
            speak("Warning. Fire detected on floor 2.")
            log_terminal(2, "Fire detected!")
            trigger_call(2)

        elif status == "0" and fire_active_floor[2]:
            fire_active_floor[2] = False
            speak("Fire resolved on floor 2.")
            log_terminal(2, "Fire resolved.")

        time.sleep(3)

# =====================================================
# 🎤 COMMAND PROCESSOR
# =====================================================

def execute_command(cmd):

    print(f"👤 User said: {cmd}")

    cmd = cmd.lower()

    if "light" in cmd or "lights" in cmd:
        # 🔥 ALL LIGHTS FIRST
        if "all" in cmd or "every" in cmd:
            if "on" in cmd: 
                control_all_lights(1)
                speak("All lights turned on.")
                return
            if "off" in cmd:
                control_all_lights(0)
                speak("All lights turned off.")
                return

    # 🔥 INDIVIDUAL CLASSROOM
    room_match = re.search(r"(classroom|class|room|cl)\s*(\d+)", cmd)

    if room_match:
        room = int(room_match.group(2))

        if "on" in cmd:
            control_classroom(room, 1)
            speak(f"Classroom {room} light turned on.")
            return

        if "off" in cmd:
            control_classroom(room, 0)
            speak(f"Classroom {room} light turned off.")
            return
    
    if "light" in cmd and ("off" in cmd or "stop" in cmd):
        room_match = re.search(r"classroom\s*(\d+)", cmd)
        if room_match:
            room = int(room_match.group(1))
            control_classroom(room, 0)
            speak(f"Classroom {room} light turned off.")
            return

        control_all_lights(0)
        speak("All lights turned off.")
        return

    # 🌡 Temperature queries (Natural Language)
    if "temperature" in cmd or "temp" in cmd:
        if "floor 1" in cmd:
            check_environment(1)
            return
        if "floor 2" in cmd:
            check_environment(2)
            return

        check_environment(2)
        return

    # 🧠 AI fallback
    response = ask_gpt(cmd)
    if response:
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

        if cmd in ["exit", "quit","bye","goodbye"]:
            speak("System shutting down.")
            break

        execute_command(cmd)