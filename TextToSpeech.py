import asyncio
import edge_tts
import os
import time
import pygame


# Language-specific voices (male voices preferred)
VOICES = {
    "english": "en-US-GuyNeural",  # Male voice
    "hindi": "hi-IN-GjguNeural",   # Male voice
    "marathi": "mr-IN-JaydipNeural",  # Male voice
    "japanese": "ja-JP-KeitaNeural"  # Male voice
}

async def generate_tts(text, output_file, language="english", rate=-10, pitch=-5):
    try:
        voice = VOICES.get(language.lower(), "en-US-GuyNeural")
        # Rate and Pitch formatting for edge_tts:
        # rate: must be string with percentage sign, e.g., "-10%" (range: -50% to 100%)
        # pitch: must be string with Hz unit, e.g., "-5Hz" (range: -50Hz to 50Hz)
        rate_str = f"{rate}%" if isinstance(rate, int) else rate
        pitch_str = f"{pitch}Hz" if isinstance(pitch, int) else pitch
        
        communicate = edge_tts.Communicate(text, voice, rate=rate_str, pitch=pitch_str)
        
        # Use absolute path to ensure file is saved in the correct location
        abs_output_path = os.path.abspath(output_file)
        await communicate.save(abs_output_path)
        print(f"✓ TTS file created: {abs_output_path}")
    except Exception as e:
        print(f"✗ Error generating TTS: {e}")

def play_audio(file_path):
    try:
        # Use absolute path
        abs_path = os.path.abspath(file_path)
        
        # Verify file exists before playing
        if not os.path.exists(abs_path):
            print(f"✗ Error: Audio file not found - {abs_path}")
            return False
        
        # Small delay to ensure file is fully written
        time.sleep(0.5)
        
        pygame.mixer.init()
        pygame.mixer.music.load(abs_path)
        pygame.mixer.music.play()
        print(f"▶ Playing: {abs_path}")

        while pygame.mixer.music.get_busy():
            pygame.time.Clock().tick(10)

        pygame.mixer.quit()
        return True
    except Exception as e:
        print(f"✗ Audio playback error: {e}")
        try:
            pygame.mixer.quit()
        except:
            pass
        return False

def speak(text, language="english", rate=-10, pitch=-5):
    # 🔥 Create a fresh file every time (prevents old voice reuse and caching issues)
    output_file = f"TTS_{int(time.time() * 1000)}.mp3"
    abs_output_file = os.path.abspath(output_file)

    try:
        loop = asyncio.new_event_loop()
        asyncio.set_event_loop(loop)
        loop.run_until_complete(generate_tts(text, abs_output_file, language, rate, pitch))
        
        # Play the audio file
        success = play_audio(abs_output_file)

        # Clean up file after playing
        time.sleep(0.5)  # Ensure file is released before deletion
        if os.path.exists(abs_output_file):
            try:
                os.remove(abs_output_file)
                print(f"✓ Cleaned up: {abs_output_file}")
            except Exception as cleanup_error:
                print(f"Warning: Could not delete file - {cleanup_error}")
        
        return success

    except Exception as e:
        print(f"✗ TTS error: {e}")
        # Clean up even if there's an error
        if os.path.exists(abs_output_file):
            try:
                os.remove(abs_output_file)
            except:
                pass
        return False

# Test - Uncomment a language to test
# Parameters: rate (percentage, e.g., -10%), pitch (Hz, e.g., -5Hz)
if __name__ == "__main__":
    # English (Male voice) - with custom rate and pitch
    speak("Hello, this is a test in English", language="english", rate=-10, pitch=-5)
    
    # Hindi (Male voice)
    # speak("नमस्ते, यह हिंदी में एक परीक्षण है", language="hindi", rate=-10, pitch=-5)
    
    # Marathi (Male voice)
    # speak("नमस्कार, हे मराठीत एक चाचणी आहे", language="marathi", rate=-10, pitch=-5)
    
    # Japanese (Male voice)
    # speak("こんにちは、これは日本語のテストです", language="japanese", rate=-10, pitch=-5)