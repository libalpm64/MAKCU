import tkinter as tk
import threading
import queue
import os

class Logger:
    def __init__(self, text_widget=None, root=None, log_file_path=None):
        print("Initializing Logger with log_file_path:", log_file_path)  # Debugging statement

        self.text_widget = text_widget
        self.root = root
        self.queue = queue.Queue()
        self.running = True
        self.max_lines = 1000
        self.update_scheduled = False
        self.line_count = 0

        self.log_file = None
        if log_file_path:
            try:
                os.makedirs(os.path.dirname(log_file_path), exist_ok=True)  # Ensure directory exists
                self.log_file = open(log_file_path, 'a', encoding='utf-8')
                self.terminal_print(f"Logging to file: {log_file_path}")
            except Exception as e:
                print(f"Failed to open log file: {e}")

    def set_text_widget(self, text_widget, root):
        """
        Assigns the text widget and root after initialization.
        This is needed if the logger is created before the GUI.

        :param text_widget: The Tkinter Text or CTkTextbox widget.
        :param root: The main Tkinter root window.
        """
        self.text_widget = text_widget
        self.root = root
        self.text_widget.configure(state='disabled')  # Start as read-only

    def terminal_print(self, message):
        """
        Thread-safe method to enqueue log messages.

        :param message: The log message to display.
        """
        self.queue.put(message)
        
        # Schedule the processing only if root and text_widget are available
        if self.root and self.text_widget:
            if not self.update_scheduled:
                self.update_scheduled = True
                self.root.after(0, self.process_queue)

        # Optional: Write to log file
        if self.log_file:
            try:
                self.log_file.write(message + '\n')
                self.log_file.flush()
            except Exception as e:
                print(f"Failed to write to log file: {e}")

    def process_queue(self):
        """
        Process all messages in the queue and update the Text widget.
        """
        if not self.text_widget:
            return  # No widget assigned yet, exit early

        try:
            while not self.queue.empty():
                message = self.queue.get_nowait()
                self.text_widget.configure(state='normal')
                self.text_widget.insert(tk.END, message + '\n')
                self.text_widget.configure(state='disabled')
                self.text_widget.see(tk.END)  # Auto-scroll to the end
                self.line_count += 1

                # Limit the number of lines to prevent slowdown
                if self.line_count > self.max_lines:
                    self.text_widget.configure(state='normal')
                    self.text_widget.delete('1.0', '2.0')  # Delete the first line
                    self.text_widget.configure(state='disabled')
                    self.line_count -= 1
        except Exception as e:
            print(f"Logger update error: {e}")
        finally:
            self.update_scheduled = False
            if self.root and not self.queue.empty() and self.running:
                self.update_scheduled = True
                self.root.after(0, self.process_queue)

    def stop(self):
        """
        Stop the logger's update loop and close the log file if it's open.
        """
        self.running = False
        if self.log_file:
            try:
                self.log_file.close()
            except Exception as e:
                print(f"Failed to close log file: {e}")
