import time
import struct
import threading
from enum import Enum
from typing import Optional

from .commands import Command

class CommandHandler:
    def __init__(self, serial_handler, config_json, logger):
        """
        :param serial_handler: An instance of SerialHandler
        :param config_json: An instance of ConfigJSON (for storing make/model, etc.)
        :param logger: Logging utility
        """
        self.serial_handler = serial_handler
        self.config_json = config_json
        self.logger = logger
        self.lock = threading.Lock()
        self.latest_device_make = None
        self.latest_device_model = None
        self.device_log = False  # New attribute to indicate device log status

        # Register callback for parsed frames
        self.serial_handler.set_data_callback(self.handle_incoming_frame)

        # Event to signal AIO_CONNECTED
        self.aio_connected_event = threading.Event()

        # --- Auto test attributes ---
        self.auto_test_mode = False
        self.auto_test_count = 0
        self.mouse_test_working = False

    # ------------------------------------------------
    # Send Commands
    # ------------------------------------------------
    def send_command(self, command: Command, payload: bytes = b""):
        size = len(payload) + 1
        data = bytes([command.value]) + payload
        frame = self.build_uart_frame(data)
        self.logger.terminal_print(f"TX => {frame.hex(' ')}")
        self.serial_handler.write_bytes(frame)

    def build_uart_frame(self, data: bytes) -> bytes:
        header = b'\xDE\xAD'
        size_bytes = struct.pack('<H', len(data))
        return header + size_bytes + data

    # ------------------------------------------------
    # Baud Rate Commands
    # ------------------------------------------------
    def set_baud_rate(self, baud_rate: int):
        if baud_rate not in [115200, 4000000]:
            self.logger.terminal_print("Invalid baud rate. Only 115200 or 4000000 supported.")
            return

        if baud_rate == 4000000:
            payload = b'\x00\x09\x3D\x00'
        else:
            payload = b'\x00\x00\xC2\x01'

        self.send_command(Command.SET_BAUD_RATE, payload=payload)
        time.sleep(0.3)

        if self.serial_handler.serial_connection and self.serial_handler.serial_connection.is_open:
            try:
                self.serial_handler.serial_connection.baudrate = baud_rate
                self.serial_handler.com_speed = baud_rate
                self.logger.terminal_print(f"Local baud rate changed to {baud_rate}.")
            except Exception as e:
                self.logger.terminal_print(f"Error changing local baud rate: {e}")

    # ------------------------------------------------
    # Request Device Make/Model
    # ------------------------------------------------
    def chain_request_device_info(self):
        self.request_device_make()
        self.request_device_model()

    def request_device_make(self):
        if not self.check_serial_open():
            return
        self.logger.terminal_print("Requesting device make...")
        self.send_command(Command.REQUEST_DEVICE_MAKE)
        time.sleep(0.2)

    def request_device_model(self):
        if not self.check_serial_open():
            return
        self.logger.terminal_print("Requesting device model...")
        self.send_command(Command.REQUEST_DEVICE_MODEL)
        time.sleep(0.2)

    def check_serial_open(self) -> bool:
        if not (self.serial_handler.is_connected and
                self.serial_handler.serial_connection and
                self.serial_handler.serial_connection.is_open):
            self.logger.terminal_print("Cannot send request: Serial is not open.")
            return False
        return True

    # ------------------------------------------------
    # km_move Command
    # ------------------------------------------------
    def km_move(self, x: int, y: int):
        """
        Constructs and sends the 'km.move(x,y)' command over the serial port.
        """
        command_str = f"km.move({x},{y})\r"
        self.logger.terminal_print(f"Sending km_move command: {command_str.strip()}")
        self.serial_handler.write_bytes(command_str.encode())

    # ------------------------------------------------
    # Auto Test Mouse Routine
    # ------------------------------------------------
    def auto_test_mouse(self):
        """
        Automatically sends the km.move(50,50) command every 500ms for up to 10 attempts.
        If a matching legacy response is received, stops further attempts immediately.
        """
        self.auto_test_mode = True
        self.auto_test_count = 0
        self.logger.terminal_print("Starting auto mouse test (max 10 attempts, every 500ms)...")
        while self.auto_test_mode and self.auto_test_count < 10:
            if self.mouse_test_working:
                self.logger.terminal_print("Mouse confirmed working, breaking auto test loop.")
                break
            self.km_move(50, 50)
            self.auto_test_count += 1
            time.sleep(0.5)
        if not self.mouse_test_working:
            self.logger.terminal_print("Auto mouse test failed after 10 attempts.")
        self.auto_test_mode = False

    # ------------------------------------------------
    # Incoming Frame Handling
    # ------------------------------------------------
    def handle_incoming_frame(self, frame: tuple):
        frame_type, data, size = frame
        if frame_type == 'NORMAL':
            self.process_normal_frame(data, size)
        elif frame_type == 'LEGACY':
            self.process_legacy_frame(data)

    def process_normal_frame(self, data: bytes, size: int):
        if not data:
            self.logger.terminal_print("Received empty NORMAL frame.")
            return

        cmd_byte = data[0]
        payload = data[1:]

        try:
            cmd = Command(cmd_byte)
        except ValueError:
            self.logger.terminal_print(f"Unknown command byte 0x{cmd_byte:02X}")
            return

        # self.logger.terminal_print(
        #     f"Processing Command: {cmd.name} (0x{cmd_byte:02X}), Size={size}, Payload={payload.hex(' ')}"
        # )

        if cmd == Command.AIO_CONNECTED:
            self.logger.terminal_print("Received AIO_CONNECTED response.")
            self.aio_connected_event.set()

        elif cmd == Command.REQUEST_DEVICE_MAKE:
            make_str = self.parse_device_response(payload)
            if make_str:
                self.logger.terminal_print(f"Device Make: {make_str}")
                self.latest_device_make = make_str
                self.config_json.add_mouse_make(make_str, [])
            else:
                self.logger.terminal_print("Device Make: <empty>")

        elif cmd == Command.REQUEST_DEVICE_MODEL:
            model_str = self.parse_device_response(payload)
            if model_str:
                self.logger.terminal_print(f"Device Model: {model_str}")
                self.latest_device_model = model_str
                makes = self.config_json.get_makes()
                if makes:
                    last_make = makes[-1]
                    self.config_json.add_mouse_make(last_make, [model_str])
                    self.logger.terminal_print(f"Model '{model_str}' added under make '{last_make}'.")
                else:
                    self.logger.terminal_print("No known make to associate model.")
            else:
                self.logger.terminal_print("Device Model: <empty>")

        elif cmd == Command.DEBUG_LOG_REPONSE:
            # Set the device_log flag to True and print the device log.
            self.device_log = True
            self.print_device_log(payload)

    def process_legacy_frame(self, data: str):
        self.logger.terminal_print(f"Decoded LEGACY command: {data}")
        # --- Auto Test Detection Logic ---
        if self.auto_test_mode:
            cleaned = data.strip()
            if cleaned == "km.move(50,50)":
                if not self.mouse_test_working:
                    self.logger.terminal_print("Confirmed working mouse.")
                    self.mouse_test_working = True
                    # Use the latest detected make and model; if missing, default to "Unknown"
                    make = self.latest_device_make if self.latest_device_make else "Unknown"
                    model = self.latest_device_model if self.latest_device_model else "Unknown"
                    self.config_json.mark_mouse_as_working(make, model)
                    self.logger.terminal_print("Debug: JSON updated with working mouse info.")
                    # Stop further auto test attempts
                    self.auto_test_mode = False
                    self.logger.terminal_print("Debug: Auto test mode stopped after confirmed working mouse.")

    def print_device_log(self, payload: bytes):
        """
        Decodes the device log response from payload as UTF-8 and logs it.
        """
        try:
            log_message = payload.decode('utf-8', errors='ignore')
            self.logger.terminal_print(f"DEBUG_LOG_REPONSE: {log_message}")
        except Exception as e:
            self.logger.terminal_print(f"Error decoding debug log response: {e}")

    def parse_device_response(self, payload: bytes) -> Optional[str]:
        if not payload:
            return None
        try:
            return payload.decode('utf-8', errors='ignore')
        except Exception as e:
            self.logger.terminal_print(f"Error decoding device response: {e}")
            return None

    def get_latest_device_make(self) -> Optional[str]:
        return self.latest_device_make

    def get_latest_device_model(self) -> Optional[str]:
        return self.latest_device_model

    def get_device_log_status(self) -> bool:
        """
        Returns the current status of the device log flag.
        """
        return self.device_log

    def get_device_log_level(self):
        """
        Sends a command to retrieve the current device log level.
        """
        self.logger.terminal_print("Requesting current device log level...")
        self.send_command(Command.GET_DEV_LOG)

    def set_device_log_level(self, log_level):
        """
        Sends a command to set the device log level.
        Log level should be between 0 (disabled) and 4 (debug).
        """
        if not (0 <= log_level <= 4):
            self.logger.terminal_print("Invalid log level. Must be between 0 (disabled) and 4 (debug).")
            return

        self.logger.terminal_print(f"Setting device log level to {log_level}...")
        self.send_command(Command.SET_DEV_LOG, payload=bytes([log_level]))
