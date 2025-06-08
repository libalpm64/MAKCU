import os
import sys
import serial
import serial.tools.list_ports
import threading
import time
import logging
import struct
import re
from colorama import init, Fore, Style

# Initialize colorama
init(autoreset=True)

# Determine the base directory for logging
if getattr(sys, 'frozen', False):
    base_dir = os.path.dirname(sys.executable)
else:
    base_dir = os.path.dirname(os.path.abspath(__file__))

# Set up logging to both console and log.txt
log_filename = os.path.join(base_dir, 'log.txt')

# Define a custom formatter to apply colors
class ColorFormatter(logging.Formatter):
    # Define colors
    RED = Fore.RED
    YELLOW = Fore.YELLOW
    PURPLE = Fore.MAGENTA
    RESET = Style.RESET_ALL

    def format(self, record):
        message = record.getMessage()
        message = re.sub(r'\[[^\[\]]*?\[[^\[\]]*?/\w+\]\]', '[ ]', message)

        colored_message = f"{self.PURPLE}{message}{self.RESET}"

        brackets = re.findall(r'\[.*?\]', message)

        color_cycle = [self.RED, self.YELLOW]

        for i, bracket in enumerate(brackets):
            color = color_cycle[i % len(color_cycle)]
            colored_bracket = f"{color}{bracket}{self.RESET}"  # Apply color and reset
            colored_message = colored_message.replace(bracket, colored_bracket, 1)

        parts = re.split(r'(\[.*?\])', message)
        rebuilt_message = ""
        for part in parts:
            if re.match(r'\[.*?\]', part):  # If it's a tag
                # Alternate colors for brackets
                index = brackets.index(part) if part in brackets else 0
                color = color_cycle[index % len(color_cycle)]
                rebuilt_message += f"{color}{part}{self.RESET}"
            else:  # Non-tag text
                rebuilt_message += f"{self.PURPLE}{part}{self.RESET}"

        return rebuilt_message


# Create handlers
console_handler = logging.StreamHandler()
file_handler = logging.FileHandler(log_filename, mode='a', encoding='utf-8')

# Set formatters
console_formatter = ColorFormatter('%(message)s')  # Console shows only the message
file_formatter = logging.Formatter('%(asctime)s - %(message)s')  # Detailed log for file

# Assign formatters to handlers
console_handler.setFormatter(console_formatter)
file_handler.setFormatter(file_formatter)

# Configure logging
logging.basicConfig(
    level=logging.INFO,
    handlers=[console_handler, file_handler]
)

START_FRAME = b'\xDE\xAD\xBE\xEF'

# Constants for logging levels
LOG_NONE = 0x90
LOG_INFO = 0x91
LOG_WARN = 0x92
LOG_DEBUG = 0x93
LOG_RAW = 0x94
LOG_ERROR = 0x95
LOG_START = 0x01

def find_serial_port():
    """Finds the first serial port with 'CH343' in its description."""
    ports = list(serial.tools.list_ports.comports())
    for port in ports:
        if 'CH343' in port.description:
            logging.info(f"[INFO] Found port with CH343: {port.device} - {port.description}")
            return port.device
    logging.error("[ERROR] No serial ports with CH343 found.")
    return None

def auto_connect():
    """Automatically connects to the serial port found by find_serial_port."""
    port = find_serial_port()
    if port:
        logging.info(f"[INFO] Connecting to {port}...")
        try:
            ser = serial.Serial(port, baudrate=4000000, timeout=0.1)
            logging.info(f"[INFO] Connected to {port} at baudrate {ser.baudrate}")

            # Add a 0.1-second delay
            time.sleep(0.1)

            # Frame format: START_FRAME + size (16-bit) + LOG_START (0x01)
            log_start_payload = struct.pack('<B', 0x01)  # LOG_START as a 1-byte integer
            size = len(log_start_payload)  # Calculate size of payload (1 byte for LOG_START)
            frame = START_FRAME + struct.pack('<H', size) + log_start_payload

            # Send the framed LOG_START message
            ser.write(frame)

            # Log the action
            hex_output = ' '.join(f'{byte:02X}' for byte in frame)
            logging.info(f"[SENT] [LOG_START] {hex_output}")

            return ser
        except serial.SerialException as e:
            logging.error(f"[ERROR] Failed to open serial port {port}: {e}")
            return None
    else:
        logging.error("[ERROR] No suitable serial ports found.")
        return None

def read_serial_frame(ser):
    """Continuously reads data from the serial port and logs it."""
    try:
        buffer = b''
        while True:
            if ser.in_waiting > 0:
                new_data = ser.read(ser.in_waiting)
                buffer += new_data

                raw_string = new_data.decode('utf-8', errors='replace')
                logging.info(raw_string)

                while len(buffer) >= 4:
                    if buffer[:4] == START_FRAME:
                        buffer = buffer[4:]

                        if len(buffer) < 2:
                            break

                        size = struct.unpack('<H', buffer[:2])[0]
                        buffer = buffer[2:]

                        logging.info(f"[FRAME] Frame size: {size} bytes")

                        if len(buffer) < size:
                            break

                        frame_data = buffer[:size]
                        buffer = buffer[size:]

                        hex_output = ' '.join(f'{byte:02x}' for byte in frame_data)
                        logging.info(f"[FRAME] Received: {hex_output.upper()}")
                    else:
                        buffer = buffer[1:]
            time.sleep(0.05)
    except serial.SerialException as e:
        logging.error(f"[ERROR] SerialException in read_serial_frame: {e}")
    except Exception as e:
        logging.error(f"[ERROR] Unexpected error in read_serial_frame: {e}")

def send_to_serial(ser, message):
    """Sends a message to the serial port with framing."""
    try:
        if isinstance(message, str):
            data_to_send = message.encode('utf-8')
            size = len(data_to_send)
        elif isinstance(message, bytes):
            data_to_send = message
            size = len(data_to_send)
        else:
            logging.error("[ERROR] Invalid message type. Must be str or bytes.")
            return

        frame = START_FRAME + struct.pack('<H', size) + data_to_send

        hex_output = ' '.join(f'{byte:02X}' for byte in frame)
        ser.write(frame)

        logging.info(f"[SENT] [FULL FRAME] {hex_output}")

    except ValueError as e:
        logging.error(f"[ERROR] Invalid hex input: {message}. Error: {e}")
    except Exception as e:
        logging.error(f"[ERROR] Error in send_to_serial: {e}")

ASCII_ART = r"""
 ███▄ ▄███▓ ▄▄▄       ██ ▄█▀ ▄████▄   ███▄ ▄███▓   ▄▄▄█████▓▓█████   ██████ ▄▄▄█████▓   ▄▄▄█████▓ ▒█████   ▒█████   ██▓    
▓██▒▀█▀ ██▒▒████▄     ██▄█▒ ▒██▀ ▀█  ▓██▒▀█▀ ██▒   ▓  ██▒ ▓▒▓█   ▀ ▒██    ▒ ▓  ██▒ ▓▒   ▓  ██▒ ▓▒▒██▒  ██▒▒██▒  ██▒▓██▒    
▓██    ▓██░▒██  ▀█▄  ▓███▄░ ▒▓█    ▄ ▓██    ▓██░   ▒ ▓██░ ▒░▒███   ░ ▓██▄   ▒ ▓██░ ▒░   ▒ ▓██░ ▒░▒██░  ██▒▒██░  ██▒▒██░    
▒██    ▒██ ░██▄▄▄▄██ ▓██ █▄ ▒▓▓▄ ▄██▒▒██    ▒██    ░ ▓██▓ ░ ▒▓█  ▄   ▒   ██▒░ ▓██▓ ░    ░ ▓██▓ ░ ▒██   ██░▒██   ██░▒██░    
▒██▒   ░██▒ ▓█   ▓██▒▒██▒ █▄▒ ▓███▀ ░▒██▒   ░██▒     ▒██▒ ░ ░▒████▒▒██████▒▒  ▒██▒ ░      ▒██▒ ░ ░ ████▓▒░░ ████▓▒░░██████▒
░ ▒░   ░  ░ ▒▒   ▓▒█░▒ ▒▒ ▓▒░ ░▒ ▒  ░░ ▒░   ░  ░     ▒ ░░   ░░ ▒░ ░▒ ▒▓▒ ▒ ░  ▒ ░░        ▒ ░░   ░ ▒░▒░▒░ ░ ▒░▒░▒░ ░ ▒░▓  ░
░  ░      ░  ▒   ▒▒ ░░ ░▒ ▒░  ░  ▒   ░  ░      ░       ░     ░ ░  ░░ ░▒  ░ ░    ░           ░      ░ ▒ ▒░   ░ ▒ ▒░ ░ ░ ▒  ░
░      ░     ░   ▒   ░ ░░ ░ ░        ░      ░        ░         ░   ░  ░  ░    ░           ░      ░ ░ ░ ▒  ░ ░ ░ ▒    ░ ░   
       ░         ░  ░░  ░   ░ ░             ░                  ░  ░      ░                           ░ ░      ░ ░      ░  ░
                            ░                                                                                              
"""

def display_menu():
    """Displays the combined menu options from both scripts."""
    # Print ASCII art in green
    print(Fore.GREEN + ASCII_ART + Style.RESET_ALL)
    # Print menu options in blue
    print(Fore.BLUE + "\nMenu Options:")
    menu_items = [
        "1. Move (KM_Legacy) - Command: km.move(100,100)",
        "2. Move (New API) - Raw bytes: 74 00 00 00 64 00 64 00 00 00",
        "3. Click Left (New API) - Raw bytes: 74 01 00 00 00 00 00 00 00 00",
        "4. Left Click (KM_Legacy) - Command: km.left(1)",
        "5. Send LOG_NONE (0x90)",
        "6. Send LOG_INFO (0x91)",
        "7. Send LOG_WARN (0x92)",
        "8. Send LOG_DEBUG (0x93)",
        "9. Send LOG_RAW (0x94)",
        "10. Send LOG_ERROR (0x95)",
        "11. Send Custom Message",
        "Type 'exit' to quit."
    ]
    for item in menu_items:
        print(Fore.BLUE + item + Style.RESET_ALL)

def handle_menu_choice(choice, ser):
    """Handles the user's menu choice by sending appropriate commands."""
    if choice == '1':
        command = "km.move(100,100)\r"
        logging.info("[ACTION] Option 1 selected - Sending KM_Legacy move command")
        send_to_serial(ser, command)
    elif choice == '2':
        command = bytes([0x74, 0x00, 0x00, 0x00, 0x64, 0x00, 0x64, 0x00, 0x00, 0x00])
        logging.info("[ACTION] Option 2 selected - Sending New API move command")
        send_to_serial(ser, command)
    elif choice == '3':
        command = bytes([0x74, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00])
        logging.info("[ACTION] Option 3 selected - Sending New API click left command")
        send_to_serial(ser, command)
        time.sleep(0.01)
        send_to_serial(ser, bytes([0x74, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00]))
    elif choice == '4':
        command = "km.left(1)\r"
        logging.info("[ACTION] Option 4 selected - Sending KM_Legacy left command")
        send_to_serial(ser, command)
        time.sleep(0.01)
        send_to_serial(ser, "km.left(0)\r")
    elif choice == '5':
        message = bytes([LOG_NONE])
        logging.info("[ACTION] Option 5 selected - Sending LOG_NONE")
        send_to_serial(ser, message)
    elif choice == '6':
        message = bytes([LOG_INFO])
        logging.info("[ACTION] Option 6 selected - Sending LOG_INFO")
        send_to_serial(ser, message)
    elif choice == '7':
        message = bytes([LOG_WARN])
        logging.info("[ACTION] Option 7 selected - Sending LOG_WARN")
        send_to_serial(ser, message)
    elif choice == '8':
        message = bytes([LOG_DEBUG])
        logging.info("[ACTION] Option 8 selected - Sending LOG_DEBUG")
        send_to_serial(ser, message)
    elif choice == '9':
        message = bytes([LOG_RAW])
        logging.info("[ACTION] Option 9 selected - Sending LOG_RAW")
        send_to_serial(ser, message)
    elif choice == '10':
        message = bytes([LOG_ERROR])
        logging.info("[ACTION] Option 10 selected - Sending LOG_ERROR")
        send_to_serial(ser, message)
    elif choice == '11':
        custom_message = input("Enter your custom message: ").strip()
        if custom_message.startswith("0x"):
            try:
                hex_values = custom_message.split()
                message = bytes(int(h, 16) for h in hex_values)
                logging.info("[ACTION] Option 11 selected - Sending custom hex message")
            except ValueError:
                logging.error("[ERROR] Invalid hex input. Use '0x##' format.")
                return
        else:
            message = custom_message.encode('utf-8')
            logging.info("[ACTION] Option 11 selected - Sending custom text message")
        send_to_serial(ser, message)
    else:
        logging.error("[ERROR] Invalid menu option.")

def keyboard_input(ser):
    """Displays menu and processes user input."""
    while True:
        display_menu()
        choice = input("Select an option: ").strip()
        if choice.lower() == 'exit':
            logging.info("[INFO] Exiting...")
            break
        handle_menu_choice(choice, ser)

def main():
    os.system('title MAKCM Test Tool')  # Set console window title
    ser = auto_connect()
    if ser:
        try:
            frame_thread = threading.Thread(target=read_serial_frame, args=(ser,))
            frame_thread.daemon = True
            frame_thread.start()

            keyboard_thread = threading.Thread(target=keyboard_input, args=(ser,))
            keyboard_thread.daemon = True
            keyboard_thread.start()

            while keyboard_thread.is_alive():
                time.sleep(1)
        except KeyboardInterrupt:
            logging.info("[INFO] KeyboardInterrupt received. Exiting...")
        except Exception as e:
            logging.error(f"[ERROR] Unexpected error in main: {e}")
        finally:
            ser.close()
            logging.info("[INFO] Serial port closed.")
    else:
        logging.error("[ERROR] Could not connect to serial port.")

if __name__ == "__main__":
    main()
