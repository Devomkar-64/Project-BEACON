import speech_recognition as sr
# from TextToSpeech import speak  # Assuming TextToSpeech.py is in the same directory

# from Phoebrain.BackRooms.Zenith.TextToSpeech import speak

def recognize_speech():
    """
    Recognize speech from microphone using Google Speech Recognition.
    Returns the recognized text or an error message.
    """
    r = sr.Recognizer()
    
    try:
        # Use default microphone (device_index=None) for better compatibility
        with sr.Microphone() as source:
            print("Listening...")
            audio = r.listen(source, timeout=10)
        
        text = r.recognize_google(audio)
        return text
    
    except sr.UnknownValueError:
        return "Sorry, I could not understand the audio."
    except sr.RequestError as e:
        return f"Error with Google Speech Recognition service: {e}"
    except OSError as e:
        return f"Microphone error: {e}"
    except Exception as e:
        return f"Unexpected error: {e}"


if __name__ == "__main__":
    while True:
        text = recognize_speech()
        print(f"You said: {text}")
        # speak(text)  # Uncomment this line if you want to use TextToSpeech to speak the recognized text
