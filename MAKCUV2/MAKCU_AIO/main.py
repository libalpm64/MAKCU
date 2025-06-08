import sys
import os
import customtkinter as ctk
import subprocess

# Ensure the modules folder is in the path
sys.path.append(os.path.join(os.path.dirname(__file__), 'modules'))

from modules.logger import Logger
from modules.serial_handler import SerialHandler
from modules.flasher import Flasher
from modules.updater import Updater
from modules.config_json import ConfigJSON      # Refactored firmware config updater
from modules.github_api import GithubAPI        # Shared GitHub API lookup
from modules.gui import GUI
from modules.utils import get_main_folder

def is_online():
    """
    Uses a simple ping command to check connectivity with github.com.
    Returns True if online, False otherwise.
    """
    running_on_windows = (os.name == "nt")
    ping_cmd = (
        "ping -n 3 -w 300 github.com > nul 2>&1"
        if running_on_windows
        else "ping -c 3 -W 10 github.com > /dev/null 2>&1"
    )
    return os.system(ping_cmd) == 0

if __name__ == "__main__":
    # Setup appearance mode for CustomTkinter
    ctk.set_appearance_mode("dark")
    ctk.set_default_color_theme("dark-blue")

    # Create main application root
    root = ctk.CTk()

    # Centralized initialization for logging
    log_file_path = os.path.join(get_main_folder(), 'log.txt')
    logger = Logger(None, root, log_file_path=log_file_path)  # Output box will be set later

    # Determine online connectivity first
    online = is_online()
    if online:
        logger.terminal_print("[Main] Online connectivity confirmed.")
    else:
        logger.terminal_print("[Main] Offline mode detected. GitHub fetches will be skipped.")

    # Instantiate a shared GitHub API lookup instance.
    # Replace "YOUR_GITHUB_TOKEN" with your token if needed; otherwise, pass None.
    github_api = GithubAPI(token=None, logger=logger)
    if online:
        github_api.fetch()  # Perform the API lookup if online
    else:
        # When offline, ensure that github_api.data is an empty list so that downstream code can check it.
        github_api.data = []
    
    # Initialize the configuration manager using the refactored ConfigJSON class.
    # This instance handles local config, remote updates, firmware lists, and mouse configurations.
    config_json = ConfigJSON(logger, github_api)

    # Begin updating the firmware file lists from GitHub.
    config_json.fetch_firmware_list()

    # Initialize the updater, passing the configuration manager and shared GitHub API lookup.
    updater = Updater(logger, config_json, github_api)
    updater.check_for_updates()  # Begin update checking immediately
    logger.terminal_print("[Updater] Check for updates initiated.")

    # Initialize the serial handler with the logger and configuration manager.
    serial_handler = SerialHandler(logger, config_json)
    serial_handler.start_monitoring()

    # Initialize the flasher with logger and serial handler.
    flasher = Flasher(logger, serial_handler)

    # Create the GUI, passing all dependencies. The GUI also registers a callback for status updates.
    app = GUI(root, logger, config_json, serial_handler, serial_handler.command_handler, flasher, updater)
    serial_handler.set_status_callback(app.update_mcu_status)

    # Start the main application loop.
    root.mainloop()
