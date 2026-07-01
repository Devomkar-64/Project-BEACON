import requests
import threading
import time
from SpeechToText import recognize_speech
from TextToSpeech import speak
from twilio.rest import Client

# =====================================================
# 🔷 ASSISTANT CONFIG
# =====================================================

AssistantName = "Phoenix Wing 2"

# =====================================================
# 🔷 SERVER CONFIG  (replaces Blynk tokens)
# Change SERVER_IP to the IP of the computer
# running server.js on your local WiFi network.
# Example: "http://192.168.1.15:3000"
# =====================================================

SERVER_URL = "https://blah-designate-thirstily.ngrok-free.dev "

# 6 Classrooms per floor (total 12) — UNCHANGED
CLASSROOMS = {
    1: {1: "V10", 2: "V11", 3: "V12", 4: "V13", 5: "V14", 6: "V15"},
    2: {7: "V10", 8: "V11", 9: "V12", 10: "V13", 11: "V14", 12: "V15"}
}

TEMP_PIN = "V1"
HUM_PIN  = "V2"
FIRE_PIN = "V40"

# =====================================================
# 🔷 TWILIO CONFIG — UNCHANGED
# =====================================================

TWILIO_SID  = "ACf003eb6747cea65dc03df7bc94d345d0"
TWILIO_AUTH = "529cf5e411ca92de6b87f2b9a1f2e44a"
TWILIO_FROM = "+13074455940"
CALL_TO     = "+919209342376"

twilio_client = Client(TWILIO_SID, TWILIO_AUTH)

CALL_COOLDOWN    = 30
last_call_time   = 0
fire_active_floor = {1: False, 2: False}

# =====================================================
# 🔧 UTILITY FUNCTIONS
# These are the ONLY two functions that changed.
# Everything else below is identical to original.
# =====================================================

def update_pin(floor, pin, value):
    """
    OLD: GET blynk.cloud/external/api/update?token=...&V10=1
    NEW: POST your own server /pin/update
    """
    try:
        requests.post(
            f"{SERVER_URL}/pin/update",
            json={"floor": floor, "pin": pin, "value": str(value), "source": "phoenix"},
            timeout=5
        )
    except Exception as e:
        print(f"[Phoenix] update_pin error: {e}")


def get_pin(floor, pin):
    """
    OLD: GET blynk.cloud/external/api/get?token=...&V1
    NEW: GET your own server /pin/get?floor=1&pin=V1
    Returns same plain text string as Blynk did.
    """
    try:
        resp = requests.get(
            f"{SERVER_URL}/pin/get",
            params={"floor": floor, "pin": pin},
            timeout=5
        )
        return resp.text.strip()
    except Exception as e:
        print(f"[Phoenix] get_pin error: {e}")
        return ""

# =====================================================
# 🌡 TEMPERATURE — UNCHANGED
# =====================================================

def check_temperature(floor):
    try:
        temp = float(get_pin(floor, TEMP_PIN))
        hum  = float(get_pin(floor, HUM_PIN))

        response = f"Floor {floor} temperature is {temp} degree Celsius and humidity is {hum} percent."

        if temp > 30:
            response += " Warning. Temperature is high."

        speak(response)
        print(response)

    except:
        speak("Unable to fetch temperature.")

# =====================================================
# 💡 LIGHT CONTROL — UNCHANGED
# =====================================================

def control_classroom(room, state):
    for floor, rooms in CLASSROOMS.items():
        if room in rooms:
            update_pin(floor, rooms[room], state)
            speak(f"Classroom {room} light turned {'on' if state else 'off'}.")
            return

def control_floor_lights(floor, state):
    for pin in CLASSROOMS[floor].values():
        update_pin(floor, pin, state)

def control_all_lights(state):
    for floor in CLASSROOMS:
        control_floor_lights(floor, state)

def check_classroom(room):
    for floor, rooms in CLASSROOMS.items():
        if room in rooms:
            status = get_pin(floor, rooms[room])
            if status == "1":
                speak(f"Classroom {room} light is on.")
            else:
                speak(f"Classroom {room} light is off.")
            return

# =====================================================
# 🔥 FIRE SYSTEM — UNCHANGED
# fire_status string "fire detected" / "fire ended"
# is written by ESP32 to V40 — same as before
# =====================================================

def get_fire_status(floor):
    try:
        return get_pin(floor, FIRE_PIN).lower()
    except:
        return ""

def trigger_call(floor):
    global last_call_time

    now = time.time()
    if now - last_call_time < CALL_COOLDOWN:
        print("Cooldown active.")
        return

    print(f"Emergency call for Floor {floor}")

    call = twilio_client.calls.create(
        twiml=f'<Response><Say>Emergency Alert. Fire detected on floor {floor} of NeoSchool. Immediate response required.</Say></Response>',
        to=CALL_TO,
        from_=TWILIO_FROM
    )

    print("Call SID:", call.sid)
    last_call_time = now

def fire_monitor_loop():
    global fire_active_floor

    while True:
        for floor in CLASSROOMS:
            status = get_fire_status(floor)

            if "fire detected" in status:
                if not fire_active_floor[floor]:
                    fire_active_floor[floor] = True
                    speak(f"Warning. Fire detected on floor {floor}.")
                    trigger_call(floor)

            elif "fire ended" in status:
                if fire_active_floor[floor]:
                    fire_active_floor[floor] = False
                    speak(f"Fire situation resolved on floor {floor}.")

        time.sleep(3)

# =====================================================
# 🎤 COMMAND PROCESSOR — UNCHANGED
# =====================================================

def execute_command(command):

    if "temperature floor 1" in command:
        check_temperature(1)
        return

    if "temperature floor 2" in command:
        check_temperature(2)
        return

    if "all lights on" in command:
        control_all_lights(1)
        speak("All school lights turned on.")
        return

    if "all lights off" in command:
        control_all_lights(0)
        speak("All school lights turned off.")
        return

    if "floor 1 lights on" in command:
        control_floor_lights(1, 1)
        speak("Floor 1 lights turned on.")
        return

    if "floor 1 lights off" in command:
        control_floor_lights(1, 0)
        speak("Floor 1 lights turned off.")
        return

    if "floor 2 lights on" in command:
        control_floor_lights(2, 1)
        speak("Floor 2 lights turned on.")
        return

    if "floor 2 lights off" in command:
        control_floor_lights(2, 0)
        speak("Floor 2 lights turned off.")
        return

    for room in range(1, 13):

        if f"classroom {room} on" in command or f"cl{room} on" in command:
            control_classroom(room, 1)
            return

        if f"classroom {room} off" in command or f"cl{room} off" in command:
            control_classroom(room, 0)
            return

        if f"classroom {room} status" in command or f"check classroom {room}" in command or f"check cl{room}" in command:
            check_classroom(room)
            return

# =====================================================
# 🚀 MAIN SYSTEM — UNCHANGED
# =====================================================

if __name__ == "__main__":

    fire_thread = threading.Thread(target=fire_monitor_loop, daemon=True)
    fire_thread.start()

    print("🔥 Fire Monitoring Active")
    print("🎤 Phoenix Wing 2 Active")
    print(f"🌐 Connected to: {SERVER_URL}")

    while True:
        cmd = recognize_speech()
        if not cmd:
            continue

        cmd = cmd.lower().strip()

        if cmd in ["exit", "quit"]:
            speak("System shutting down.")
            break

        execute_command(cmd)
