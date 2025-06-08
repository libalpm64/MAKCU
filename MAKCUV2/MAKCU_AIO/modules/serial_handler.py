import serial
import serial.tools.list_ports
import threading
import time
import struct
import queue

from .commands import Command
from .command_handler import CommandHandler

class SerialHandler:
    KNOWN_DEVICES = [
        {"vid": "1A86", "pid": "55D3", "mode": "Normal"},
        {"vid": "303A", "pid": "0009", "mode": "Flash"},
    ]

    def __init__(self, logger, config_json, update_mcu_status_callback=None):
        self.logger = logger
        self.update_mcu_status = update_mcu_status_callback
        self.is_connected = False
        self.serial_open = False
        self.serial_connection = None
        self.current_mode = "Normal"
        self.com_port = ""
        self.com_speed = 115200
        self.print_serial_data = True
        self.monitoring_active = False
        self.monitoring_thread = None

        # Threads
        self.serial_thread = None
        self.parser_thread = None

        self.buffer = bytearray()
        self.lock = threading.Lock()
        self.is_flashing = False

        self.serial_queue = queue.Queue()
        self.data_callback = None
        self.status_callback = None

        # Initialize CommandHandler
        self.command_handler = CommandHandler(
            serial_handler=self,
            config_json=config_json,
            logger=logger
        )

        self.last_normal_frame_time = 0

        # --- Auto test attributes ---
        self.auto_test_mode = False
        self.auto_test_count = 0
        self.mouse_test_working = False

    # ---------------------------------------------------
    # Callbacks
    # ---------------------------------------------------
    def set_data_callback(self, callback):
        self.data_callback = callback

    def set_status_callback(self, callback):
        self.update_mcu_status = callback

    # ---------------------------------------------------
    # Monitoring Loop
    # ---------------------------------------------------
    def start_monitoring(self):
        with self.lock:
            if self.monitoring_active:
                self.logger.terminal_print("Already monitoring.")
                return

            self.monitoring_active = True
            self.monitoring_thread = threading.Thread(
                target=self.monitor_ports_loop,
                daemon=True
            )
            self.monitoring_thread.start()
            self.logger.terminal_print("Serial monitoring started.")

    def stop_monitoring(self):
        with self.lock:
            if not self.monitoring_active:
                self.logger.terminal_print("Monitoring is not active.")
                return
            self.monitoring_active = False
            self.logger.terminal_print("Stopping serial monitoring...")

        # Try to join the monitoring thread
        if self.monitoring_thread and self.monitoring_thread.is_alive():
            self.monitoring_thread.join(timeout=5)
            if self.monitoring_thread.is_alive():
                self.logger.terminal_print("Failed to stop monitoring thread.")
            else:
                self.logger.terminal_print("Serial monitoring stopped.")
        self.monitoring_thread = None

        # Optionally close the connection if still open
        if self.serial_connection and self.serial_connection.is_open:
            self.close_connection()

    def monitor_ports_loop(self):
        """
        Continuously scans for known devices and connects to them
        if we are not already connected or flashing.
        """
        while self.monitoring_active:
            if not self.is_connected and not self.is_flashing:
                for device in self.KNOWN_DEVICES:
                    vid, pid, mode = device["vid"], device["pid"], device["mode"]
                    com_port = self.find_com_port(vid, pid)
                    if com_port:
                        self.logger.terminal_print(f"[Monitor] Found matching device on {com_port}")
                        self.auto_connect(com_port, mode)
                        if self.is_connected:
                            # Once connected, break out of the KNOWN_DEVICES loop
                            break
            time.sleep(1)

    def find_com_port(self, vid, pid):
        vid_upper = vid.upper()
        pid_upper = pid.upper()
        for port_info in serial.tools.list_ports.comports():
            hwid = port_info.hwid.upper()
            if f"VID:PID={vid_upper}:{pid_upper}" in hwid:
                return port_info.device
        return None

    def auto_connect(self, com_port, mode):
        """
        Attempts to establish a connection by first trying 115,200 baud and then switching to 4,000,000 baud.
        1. Try connecting at 115,200 baud.
           - If the connection is established and the AIO_CONNECTED handshake is received,
             send the SET_BAUD_RATE command to switch to 4 Mbps.
           - Then close and reconnect at 4 Mbps.
        2. If the handshake at 115,200 is not received (or if connection fails), try connecting directly at 4 Mbps.
        3. If neither attempt succeeds, wait a bit and then cycle again.
        """
        while not self.is_connected and not self.is_flashing:
            # ---------------------------
            # Attempt connection at 115,200
            # ---------------------------
            self.logger.terminal_print(f"Attempting connection at 115,200 on {com_port}...")
            if self.connect_at_baud(com_port, mode, 115200):
                if self.command_handler.aio_connected_event.is_set():
                    self.logger.terminal_print("AIO_CONNECTED response received at 115,200.")
                    self.logger.terminal_print("Instructing MCU to change baud rate to 4,000,000...")
                    self.command_handler.set_baud_rate(4000000)
                    self.close_connection()
                    self.logger.terminal_print("Re-attempting connection at 4,000,000 baud...")
                    if self.connect_at_baud(com_port, mode, 4000000):
                        self.logger.terminal_print("SUCCESS: Connected at 4,000,000 baud!")
                        self.command_handler.chain_request_device_info()
                        # --- Start auto mouse test in a new thread ---
                        threading.Thread(target=self.command_handler.auto_test_mouse, daemon=True).start()
                        return
                    else:
                        self.logger.terminal_print("Failed to reconnect at 4,000,000 baud after switching from 115,200.")
                else:
                    self.logger.terminal_print("No valid handshake response at 115,200; closing connection.")
                    self.close_connection()
            else:
                self.logger.terminal_print("Failed to connect at 115,200.")

            # ---------------------------
            # Attempt direct connection at 4,000,000 baud
            # ---------------------------
            self.logger.terminal_print("Attempting direct connection at 4,000,000 baud...")
            if self.connect_at_baud(com_port, mode, 4000000):
                self.logger.terminal_print("SUCCESS: Connected at 4,000,000 baud directly!")
                self.command_handler.chain_request_device_info()
                # --- Start auto mouse test in a new thread ---
                threading.Thread(target=self.command_handler.auto_test_mouse, daemon=True).start()
                return
            else:
                self.logger.terminal_print("Failed to connect at 4,000,000 baud directly.")

            time.sleep(1)

            # ---------------------------
            # Another direct connection attempt at 4,000,000 baud
            # ---------------------------
            self.logger.terminal_print("Attempting direct connection at 4,000,000 baud (retry)...")
            if self.connect_at_baud(com_port, mode, 4000000):
                self.logger.terminal_print("SUCCESS: Connected at 4,000,000 baud directly!")
                self.command_handler.chain_request_device_info()
                return
            else:
                self.logger.terminal_print("Failed to connect at 4,000,000 baud directly (retry).")

            time.sleep(1)

    def connect_at_baud(self, com_port, mode, baudrate: int) -> bool:
        """
        Attempts a single open/handshake cycle at the given baudrate.
        Returns True if the handshake is successful, else False.
        """
        try:
            self.logger.terminal_print(f"Opening {com_port} at {baudrate}...")
            self.serial_connection = serial.Serial(
                port=com_port,
                baudrate=baudrate,
                timeout=0.5,
                parity=serial.PARITY_NONE,
                stopbits=serial.STOPBITS_ONE,
                bytesize=serial.EIGHTBITS
            )

            self.is_connected = True
            self.serial_open = True
            self.com_speed = baudrate
            self.current_mode = mode
            self.com_port = com_port

            # Start or restart threads
            self.start_threads_if_needed()

            # Give the device a short moment to send any initial data
            time.sleep(0.25)

            # Attempt handshake
            self.logger.terminal_print(f"Attempting AIO_CONNECTED handshake at {baudrate}...")
            if self.attempt_aio_connected(tries=2, wait_ms=0.3):
                self.logger.terminal_print(f"AIO_CONNECTED success at {baudrate}!")
                if self.update_mcu_status:
                    self.update_mcu_status()
                return True

            self.logger.terminal_print(f"No handshake at {baudrate}. Closing port.")
            self.close_connection()
            return False

        except Exception as e:
            self.logger.terminal_print(f"connect_at_baud Error => {e}")
            self.close_connection()
            return False

    def attempt_aio_connected(self, tries=2, wait_ms=0.3) -> bool:
        """
        Attempts a handshake by sending AIO_CONNECTED and waiting
        for self.command_handler.aio_connected_event to be set.
        """
        for attempt in range(1, tries+1):
            self.logger.terminal_print(f"Sending AIO_CONNECTED (attempt {attempt}/{tries})...")
            self.command_handler.aio_connected_event.clear()
            self.command_handler.send_command(Command.AIO_CONNECTED)

            event_set = self.command_handler.aio_connected_event.wait(timeout=wait_ms)
            if event_set:
                self.logger.terminal_print("AIO_CONNECTED response detected!")
                return True
            else:
                self.logger.terminal_print("No AIO_CONNECTED response yet...")
        return False

    def start_threads_if_needed(self):
        """
        Makes sure our main serial read thread and parser thread are running.
        """
        if not self.serial_thread or not self.serial_thread.is_alive():
            self.logger.terminal_print("Starting serial_communication_thread...")
            self.serial_thread = threading.Thread(
                target=self.serial_communication_thread,
                daemon=True
            )
            self.serial_thread.start()

        if not self.parser_thread or not self.parser_thread.is_alive():
            self.logger.terminal_print("Starting parser_thread_func...")
            self.parser_thread = threading.Thread(
                target=self.parser_thread_func,
                daemon=True
            )
            self.parser_thread.start()

    # ---------------------------------------------------
    # Serial Reading & Parsing
    # ---------------------------------------------------
    def serial_communication_thread(self):
        """
        Continuously reads from the serial port. If an exception occurs
        (e.g. device disconnected), handle_disconnect() is called.
        """
        while self.monitoring_active and self.is_connected and self.serial_open:
            try:
                if self.serial_connection and self.serial_connection.is_open:
                    count = self.serial_connection.in_waiting
                    if count > 0:
                        data = self.serial_connection.read(count)
                        if self.print_serial_data:
                            self.logger.terminal_print(f"RX => {data.hex(' ')}")
                        self.serial_queue.put(data)
            except Exception as e:
                self.logger.terminal_print(f"Serial communication error: {e}")
                self.handle_disconnect()
                break
            time.sleep(0.001)

    def parser_thread_func(self):
        """
        Continuously pulls raw bytes off self.serial_queue and feeds
        them into handle_incoming_data, which handles framing.
        """
        while self.monitoring_active:
            try:
                data = self.serial_queue.get(timeout=0.5)
            except queue.Empty:
                continue
            self.handle_incoming_data(data)

    def handle_incoming_data(self, data: bytes):
        """
        Adds incoming data into self.buffer, attempts to parse frames.
        Calls self.data_callback for each complete frame.
        """
        with self.lock:
            self.buffer.extend(data)
            try:
                processed_len, frames = self.parse_uart_frames(self.buffer)
                if processed_len > 0:
                    self.buffer = self.buffer[processed_len:]

                for frame in frames:
                    # For NORMAL frames, update last_normal_frame_time
                    if frame[0] == 'NORMAL':
                        self.last_normal_frame_time = time.time()

                    # Forward frames to the callback, if any
                    if self.data_callback:
                        self.data_callback(frame)

                    # Optionally update UI/status
                    if self.update_mcu_status:
                        self.update_mcu_status()

            except Exception as e:
                self.logger.terminal_print(f"Error parsing UART frames: {e}")
                self.buffer.clear()

    def parse_uart_frames(self, data: bytearray):
        """
        Example parse logic:
          - Looks for frames starting with 'km.' and ending with '\r' (LEGACY)
          - Looks for frames starting with 0xDE 0xAD followed by a 16-bit size (NORMAL)
        """
        index = 0
        length = len(data)
        frames = []

        while index < length:
            if data[index:index+3] == b'km.':
                end_index = data.find(b'\r', index)
                if end_index != -1:
                    frame = data[index:end_index+1]
                    decoded = frame.decode('utf-8', errors='ignore')
                    frames.append(('LEGACY', decoded, end_index+1 - index))
                    index = end_index + 1
                else:
                    break
            elif data[index:index+2] == b'\xDE\xAD':
                if index+4 > length:
                    break
                size = struct.unpack('<H', data[index+2:index+4])[0]
                frame_end = index + 4 + size
                if frame_end > length:
                    break
                payload = data[index+4:frame_end]
                frames.append(('NORMAL', payload, size))
                index = frame_end
            else:
                next_km = data.find(b'km.', index+1)
                next_dead = data.find(b'\xDE\xAD', index+1)
                candidates = []
                if next_km != -1:
                    candidates.append(next_km)
                if next_dead != -1:
                    candidates.append(next_dead)
                if not candidates:
                    break
                index = min(candidates)

        return index, frames

    # ---------------------------------------------------
    # Write Bytes
    # ---------------------------------------------------
    def write_bytes(self, data: bytes):
        """
        Low-level write. Doesn’t add header bytes automatically.
        """
        if self.serial_connection and self.serial_connection.is_open:
            try:
                self.serial_connection.write(data)
                self.logger.terminal_print(f"Written to serial: {data.hex(' ')}")
            except Exception as e:
                self.logger.terminal_print(f"Error writing to serial: {e}")
        else:
            self.logger.terminal_print("Cannot write: serial not open.")

    # ---------------------------------------------------
    # Disconnect & Close
    # ---------------------------------------------------
    def handle_disconnect(self):
        """
        Called when a read/write error occurs or device is unplugged.
        Updates connection state and calls update_mcu_status.
        """
        self.logger.terminal_print("Device disconnected.")
        self.is_connected = False
        self.serial_open = False

        if self.serial_connection:
            try:
                if self.serial_connection.is_open:
                    self.serial_connection.close()
                    self.logger.terminal_print("Serial connection closed.")
            except Exception as e:
                self.logger.terminal_print(f"Error closing connection: {e}")
            finally:
                self.serial_connection = None

        if self.update_mcu_status:
            self.update_mcu_status()

        # Restart monitoring for reconnection
        self.logger.terminal_print("Re-starting monitoring after disconnect.")
        self.start_monitoring()

    def close_connection(self):
        """
        Closes the serial port gracefully.
        """
        try:
            if self.serial_connection and self.serial_connection.is_open:
                self.logger.terminal_print("Closing serial connection...")
                time.sleep(0.1)
                self.serial_connection.close()
                self.logger.terminal_print("Serial connection closed.")
        except Exception as e:
            self.logger.terminal_print(f"Error while closing serial: {e}")
        finally:
            self.serial_connection = None
            self.is_connected = False
            self.serial_open = False
            if self.update_mcu_status:
                self.update_mcu_status()
            # Ensure monitoring is active to reconnect
            self.logger.terminal_print("Ensuring monitoring is active for reconnection.")
            self.start_monitoring()



