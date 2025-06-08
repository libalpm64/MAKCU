import os
import re
import sys
import time
import threading
import subprocess
import requests
from modules.utils import get_main_folder

class Updater:
    """
    Checks for updates and applies them using the shared GithubAPI lookup.
    The updater uses only "Current_MAKCU_Version" as the version key.
    """
    VERSION_KEY = "Current_MAKCU_Version"
    DEFAULT_VERSION = "MAKCU_V1.3.exe"

    def __init__(self, logger, config_manager, github_api):
        self.logger = logger
        self.config_manager = config_manager
        self.github_api = github_api
        self.main_folder = get_main_folder()
        self.update_check_complete = threading.Event()
        self.is_offline = False

        # Ensure a current version is stored in the config
        self.initialize_current_version()

    def initialize_current_version(self):
        current_version = self.config_manager.get_config_value(self.VERSION_KEY)
        if not current_version:
            if getattr(sys, 'frozen', False):
                current_version = os.path.basename(sys.executable)
            else:
                current_version = self.DEFAULT_VERSION
            self.logger.terminal_print(f"Initializing version: {current_version}")
            self.config_manager.set_value(self.VERSION_KEY, current_version)

    def check_for_updates(self):
        """
        Uses the shared file list from GithubAPI to update firmware lists and check for a new version.
        If no GitHub data is available (offline mode), the update check is bypassed.
        """
        def task():
            try:
                if not self.github_api.data:
                    self.logger.terminal_print("[Updater] No GitHub data available. Bypassing update checks (offline mode).")
                    self.is_offline = True
                    self.update_check_complete.set()
                    return

                files = self.github_api.data
                if not files:
                    self.logger.terminal_print("[Updater] No file data available from GitHub.")
                    self.update_check_complete.set()
                    return

                left_firmware_list = []
                right_firmware_list = []

                self.logger.terminal_print("[Updater] Parsing file names for firmware...")
                for file in files:
                    fname = file.get("name", "").lower()
                    self.logger.terminal_print(f"[Updater] Checking file: {fname}")
                    if "left" in fname and fname.endswith(".bin"):
                        left_firmware_list.append(file["name"])
                    elif "right" in fname and fname.endswith(".bin"):
                        right_firmware_list.append(file["name"])

                self.config_manager.set_value("Left_Firmware", left_firmware_list)
                self.config_manager.set_value("Right_Firmware", right_firmware_list)
                self.logger.terminal_print("[Updater] Firmware lists updated in config.")

                latest_version = self.get_latest_version(files, pattern=r"MAKCU_V(\d+\.\d+)\.exe")
                current_version = self.config_manager.get_config_value(self.VERSION_KEY, self.DEFAULT_VERSION)

                self.logger.terminal_print(f"[Updater] Current version: {current_version}")
                self.logger.terminal_print(f"[Updater] Latest version: {latest_version}")

                if latest_version and self.is_different_version(latest_version, current_version):
                    self.logger.terminal_print(f"[Updater] New version detected: {latest_version}. Updating...")
                    self.handle_update(latest_version, files)
            except Exception as e:
                self.logger.terminal_print(f"[Updater] Update check failed: {e}")
            finally:
                self.update_check_complete.set()

        threading.Thread(target=task, daemon=True).start()

    def get_latest_version(self, files, pattern):
        """
        Finds the .exe file with the highest version number matching the pattern.
        """
        version_pattern = re.compile(pattern)
        latest_version = None
        latest_version_number = 0

        self.logger.terminal_print("[Updater] Looking for the latest version...")
        for file in files:
            match = version_pattern.match(file["name"])
            if match:
                version_str = match.group(0)
                version_number = float(match.group(1))
                self.logger.terminal_print(f"[Updater] Found version: {version_str} ({version_number})")
                if version_number > latest_version_number:
                    latest_version = version_str
                    latest_version_number = version_number
        return latest_version

    def is_different_version(self, latest, current):
        return latest != current

    def handle_update(self, latest_version, files):
        file_entry = next((f for f in files if f["name"] == latest_version), None)
        if not file_entry:
            self.logger.terminal_print(f"[Updater] Update file not found: {latest_version}")
            return

        destination = os.path.join(self.main_folder, latest_version)
        self.download_file(file_entry["download_url"], destination)

        self.config_manager.set_value(self.VERSION_KEY, latest_version)
        self.logger.terminal_print(f"[Updater] Launching new version: {latest_version}")
        subprocess.Popen([destination], shell=True)
        time.sleep(0.2)
        self.logger.terminal_print("[Updater] Exiting current version.")
        os._exit(0)

    def download_file(self, url, destination):
        try:
            self.logger.terminal_print(f"[Updater] Downloading from {url} to {destination}")
            response = requests.get(url, stream=True, timeout=30)
            response.raise_for_status()
            with open(destination, 'wb') as f:
                for chunk in response.iter_content(chunk_size=8192):
                    if chunk:
                        f.write(chunk)
            self.logger.terminal_print(f"[Updater] Downloaded: {destination}")
        except Exception as e:
            self.logger.terminal_print(f"[Updater] Failed to download file: {e}")
            self.is_offline = True
