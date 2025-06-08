# main.py

import sys
import os

sys.path.append(os.path.join(os.path.dirname(__file__), 'modules'))

import customtkinter as ctk
from modules.gui import GUI

if __name__ == "__main__":
    # Force the "dark" mode in Customkinter,
    # but we will override inside the GUI to make it actually black.
    ctk.set_appearance_mode("dark")
    # For the default color theme, you can pick something or keep a default.
    # "dark-blue", "blue", "green", etc. Here we just pick "dark-blue".
    ctk.set_default_color_theme("dark-blue")

    root = ctk.CTk()
    app = GUI(root)
    root.mainloop()


# pyinstaller --onefile --noconsole --add-data "assets;assets" --add-data "modules;modules" --hidden-import=module_name main.py
