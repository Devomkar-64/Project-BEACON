import json
import os
from groq import Groq

print("🔥 USING GROQ API")

client = Groq(api_key=os.environ.get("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"))

MEMORY_FILE = "memory.json"

# =====================================================
# 🧠 LOAD / SAVE MEMORY
# =====================================================

def load_memory():
    try:
        if not os.path.exists(MEMORY_FILE):
            return {}
        # Check if file is empty
        if os.path.getsize(MEMORY_FILE) == 0:
            return {}
        with open(MEMORY_FILE, "r") as f:
            return json.load(f)
    except (json.JSONDecodeError, IOError):
        # If JSON is invalid or file can't be read, return empty dict
        print(f"⚠️ Warning: {MEMORY_FILE} is corrupted. Starting fresh.")
        return {}

def save_memory(memory):
    with open(MEMORY_FILE, "w") as f:
        json.dump(memory, f, indent=4)

long_term_memory = load_memory()

# =====================================================  
# 🧠 SYSTEM PROMPT
# =====================================================

def build_system_prompt():

    memory_text = "\n".join([f"{k}: {v}" for k, v in long_term_memory.items()])

    return f"""
You are Phoenix Wing 2, AI brain of Project BEACON.

Project created by:
Omkar Maind and Daksh Kalbande
Class 8A
Mount Litera Zee School, Besa, Nagpur.

Project BEACON is a smart IoT school automation system with:
- 2 ESP32 boards
- 6 classrooms per floor
- DHT11 temperature & humidity sensors
- MQ2 smoke detection
- IR motion sensor for classroom 3 automation
- IR flame detection with buzzer & red LED
- Twilio emergency call
- Blynk cloud logging
- Voice automation

Long-Term Memory:
{memory_text}

Rules:
- Reply under 70 words.
- Be smart, slightly humorous sometimes.
- If user asks to remember something, store it.
- If user asks about stored info, use memory.
- Do not explain internal logic.
"""

conversation_memory = []

# =====================================================
# 🤖 MAIN FUNCTION
# =====================================================

def ask_gpt(user_input):

    if not user_input or user_input.strip() == "":
        return None

    if "could not understand" in user_input.lower():
        return None

    # 🔹 Handle "remember" command manually
    if "remember" in user_input.lower():
        key = f"memory_{len(long_term_memory)+1}"
        long_term_memory[key] = user_input.replace("remember", "").strip()
        save_memory(long_term_memory)
        return "Got it. I have stored that in my permanent memory."

    system_prompt = build_system_prompt()

    conversation_memory.clear()
    conversation_memory.append({"role": "system", "content": system_prompt})
    conversation_memory.append({"role": "user", "content": user_input})

    try:
        response = client.chat.completions.create(
            model="llama-3.1-8b-instant",
            messages=conversation_memory,
            max_tokens=250,
            temperature=0.7
        )

        reply = response.choices[0].message.content.strip().replace("\n", " ")

        words = reply.split()
        short_reply = " ".join(words[:70])

        if not short_reply.endswith("."):
            short_reply += "."

        return short_reply

    except Exception as e:
        print("Groq Error:", e)
        return "I am unable to respond right now."
        

    