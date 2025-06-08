import os
import json
import threading
import fnmatch
import requests
import time
from modules.utils import get_main_folder


def deep_merge_dicts(base: dict, incoming: dict) -> dict:
    """
    Recursively merges the 'incoming' dict into the 'base' dict.
    - If a key exists in both and both values are dicts, merge them recursively.
    - Otherwise, the value from 'incoming' overwrites.
    """
    for k, v in incoming.items():
        if k in base and isinstance(base[k], dict) and isinstance(v, dict):
            deep_merge_dicts(base[k], v)
        else:
            base[k] = v
    return base


class ConfigJSON:
    """
    Handles loading, saving, and merging configuration data from:
      - A local JSON file.
      - A remote configuration URL.
      - A GitHub API (for firmware file lists).

    It also manages mouse make/model configuration.
    """
    CONFIG_URL = "https://raw.githubusercontent.com/terrafirma2021/MAKCM_v2_files/main/config.json"
    LOCAL_CONFIG_PATH = os.path.join(get_main_folder(), 'config.json')
    DEFAULT_CONFIG = {
        "Current_MAKCU_Version": "MAKCU_V1.3.exe",
        "Left_Firmware": [],
        "Right_Firmware": [],
        "Saved_Window": {},
        # The "mice" key will be ensured to exist as a dictionary.
    }

    def __init__(self, logger, github_api=None):
        self.logger = logger
        self.github_api = github_api
        self.config_data = {}
        self.config_lock = threading.Lock()

        self.download_complete = threading.Event()
        self.download_successful = False

        # Load local config and ensure defaults.
        self._load_local_config()
        self._ensure_defaults()

    def _load_local_config(self):
        if os.path.exists(self.LOCAL_CONFIG_PATH):
            try:
                with open(self.LOCAL_CONFIG_PATH, 'r', encoding='utf-8') as f:
                    with self.config_lock:
                        self.config_data = json.load(f)
                self.logger.terminal_print(f"[ConfigJSON] Loaded local config from {self.LOCAL_CONFIG_PATH}")
            except json.JSONDecodeError as e:
                self.logger.terminal_print(f"[ConfigJSON] JSON decode error while loading config: {e}")
                backup_path = self.LOCAL_CONFIG_PATH + ".bak"
                try:
                    os.rename(self.LOCAL_CONFIG_PATH, backup_path)
                    self.logger.terminal_print(f"[ConfigJSON] Backed up corrupted config to {backup_path}")
                except Exception as backup_err:
                    self.logger.terminal_print(f"[ConfigJSON] Failed to back up corrupted config: {backup_err}")
                self.config_data = {}
            except Exception as e:
                self.logger.terminal_print(f"[ConfigJSON] Failed to load local config: {e}")
                self.config_data = {}
        else:
            self.logger.terminal_print("[ConfigJSON] No local config found, starting fresh.")

    def _ensure_defaults(self):
        with self.config_lock:
            for key, default_value in self.DEFAULT_CONFIG.items():
                if key not in self.config_data:
                    self.config_data[key] = default_value
            # Ensure "mice" exists as a dictionary.
            if "mice" not in self.config_data or not isinstance(self.config_data["mice"], dict):
                self.config_data["mice"] = {}
        self._save_local_config()

    def _save_local_config(self):
        with self.config_lock:
            try:
                with open(self.LOCAL_CONFIG_PATH, 'w', encoding='utf-8') as f:
                    json.dump(self.config_data, f, indent=4)
                    f.flush()  # Ensure data is written out
                self.logger.terminal_print(f"[ConfigJSON] JSON successfully written to {self.LOCAL_CONFIG_PATH}")
            except Exception as e:
                self.logger.terminal_print(f"[ConfigJSON] Error saving local config: {e}")

    def wait_until_downloaded(self):
        """Blocks until any asynchronous download task is complete."""
        self.download_complete.wait()

    def get_config_value(self, key, default=None):
        with self.config_lock:
            return self.config_data.get(key, default)

    def set_value(self, key, value):
        with self.config_lock:
            self.config_data[key] = value
        self._save_local_config()

    def download_config(self):
        """
        Downloads a remote configuration file from CONFIG_URL and merges it
        with the local configuration.
        """
        def task():
            try:
                cache_bust_url = f"{self.CONFIG_URL}?t={int(time.time())}"
                response = requests.get(cache_bust_url, timeout=10)
                response.raise_for_status()
                new_data = response.json()

                with self.config_lock:
                    deep_merge_dicts(self.config_data, new_data)
                    self.download_successful = True

                self._save_local_config()
                self.logger.terminal_print("[ConfigJSON] Downloaded and merged remote config successfully.")
            except requests.RequestException as e:
                self.logger.terminal_print(f"[ConfigJSON] Failed to download config: {e}")
                self.logger.terminal_print("Falling back to local config, if available.")
            except json.JSONDecodeError as e:
                self.logger.terminal_print(f"[ConfigJSON] Invalid JSON format in downloaded config: {e}")
            finally:
                self.download_complete.set()
        threading.Thread(target=task, daemon=True).start()

    def fetch_firmware_list(self):
        """
        Uses the provided GitHub API (if available) to update the firmware file lists
        in the configuration.
        """
        def task():
            try:
                file_list = self.github_api.data if self.github_api else None
                if not isinstance(file_list, list) or not file_list:
                    self.logger.terminal_print("[ConfigJSON] No GitHub data available. Using local config defaults.")
                    self.download_complete.set()
                    return

                left_firmware_list = []
                right_firmware_list = []

                for file in file_list:
                    file_name = file.get("name", "")
                    if fnmatch.fnmatch(file_name.upper(), "*LEFT*.BIN"):
                        left_firmware_list.append(file["name"])
                    elif fnmatch.fnmatch(file_name.upper(), "*RIGHT*.BIN"):
                        right_firmware_list.append(file["name"])

                with self.config_lock:
                    self.config_data["Left_Firmware"] = left_firmware_list
                    self.config_data["Right_Firmware"] = right_firmware_list

                self._save_local_config()
                self.download_successful = True
                self.logger.terminal_print("[ConfigJSON] Firmware list updated from GitHub.")
            except Exception as e:
                self.logger.terminal_print(f"[ConfigJSON] Failed to update firmware list: {e}")
            finally:
                self.download_complete.set()
        threading.Thread(target=task, daemon=True).start()

    # -------------------------------
    # Mouse make/model methods
    # -------------------------------
    def add_mouse_make(self, make, models=None):
        """
        Adds a new mouse make and optionally a list of models.
        All models are stored as nested lists. If the make already exists,
        only models that are not already present (by name) are added.
        """
        if models is None:
            models = []
        with self.config_lock:
            if "mice" not in self.config_data or not isinstance(self.config_data["mice"], dict):
                self.config_data["mice"] = {}
            current = self.config_data["mice"].get(make, [])
            normalized = []
            for item in current:
                if isinstance(item, list):
                    normalized.append(item)
                elif isinstance(item, str):
                    normalized.append([item])
            for model in models:
                if not any(entry[0] == model for entry in normalized):
                    normalized.append([model])
            self.config_data["mice"][make] = normalized
        self._save_local_config()

    def get_makes(self):
        """Returns a list of mouse makes present in the configuration."""
        with self.config_lock:
            if "mice" in self.config_data and isinstance(self.config_data["mice"], dict):
                return list(self.config_data["mice"].keys())
            return []

    def get_models(self, make):
        """Returns a list of models for the given mouse make."""
        with self.config_lock:
            if ("mice" in self.config_data and isinstance(self.config_data["mice"], dict) and 
                    make in self.config_data["mice"]):
                return self.config_data["mice"][make]
            return []

    def remove_model(self, make, model):
        """Removes a specific model from a given mouse make."""
        with self.config_lock:
            if "mice" in self.config_data and isinstance(self.config_data["mice"], dict) and make in self.config_data["mice"]:
                model_list = self.config_data["mice"][make]
                if model in model_list:
                    model_list.remove(model)
        self._save_local_config()

    def remove_make(self, make):
        """Removes a mouse make and all its associated models."""
        with self.config_lock:
            if "mice" in self.config_data and isinstance(self.config_data["mice"], dict) and make in self.config_data["mice"]:
                del self.config_data["mice"][make]
        self._save_local_config()

    def mark_mouse_as_working(self, make: str, model: str):
        """
        Marks the specified mouse (by make and model) as working.
        The model entries are stored as nested lists. If the model is already
        present without a "working" flag, "working" is appended. If it isn't found,
        a new entry is added.
        """
        self.logger.terminal_print(f"[ConfigJSON] mark_mouse_as_working() called with make='{make}' and model='{model}'.")
        with self.config_lock:
            if "mice" not in self.config_data or not isinstance(self.config_data["mice"], dict):
                self.config_data["mice"] = {}

            current = self.config_data["mice"].get(make, [])
            normalized = []
            for item in current:
                if isinstance(item, list):
                    normalized.append(item)
                elif isinstance(item, str):
                    normalized.append([item])
            found = False
            for i, entry in enumerate(normalized):
                if entry[0] == model:
                    found = True
                    if len(entry) == 1:
                        self.logger.terminal_print(f"[ConfigJSON] Appending 'working' to model entry for '{model}'.")
                        entry.append("working")
                    else:
                        self.logger.terminal_print(f"[ConfigJSON] Model '{model}' is already marked as working.")
                    break
            if not found:
                self.logger.terminal_print(f"[ConfigJSON] Model '{model}' not found; adding new entry with 'working'.")
                normalized.append([model, "working"])
            self.config_data["mice"][make] = normalized
        self._save_local_config()
        self.logger.terminal_print(f"[ConfigJSON] Marked {make} - {model} as working.")
        self.logger.terminal_print(f"[ConfigJSON] Updated 'mice' section:\n{json.dumps(self.config_data['mice'], indent=4)}")
