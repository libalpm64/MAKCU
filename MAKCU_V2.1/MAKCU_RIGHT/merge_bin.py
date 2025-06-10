import os
import time
import subprocess
import sys
import glob

# Get the directory where the script is located
script_dir = os.path.dirname(os.path.abspath(__file__))

# Get the name of the root folder
root_folder_name = os.path.basename(script_dir)

# Define paths relative to the script directory
bin_dir = os.path.join(script_dir, "build")  # Path to the build directory
bootloader_bin = os.path.join(bin_dir, "bootloader", "bootloader.bin")
partition_table_bin = os.path.join(bin_dir, "partition_table", "partition-table.bin")

# Function to find the .bin file in the build directory
def find_project_bin():
    bin_files = glob.glob(os.path.join(bin_dir, "*.bin"))  # Find all .bin files in the build directory
    if bin_files:
        return bin_files[0]  # Return the first found .bin file
    else:
        return None  # Return None if no .bin file is found

# Use the dynamic search to get the project binary
project_bin = find_project_bin()
firmware_dir = os.path.join(script_dir, "FIRMWARE")
output_bin = os.path.join(firmware_dir, f"{root_folder_name}.bin")  # Use root folder name

# Function to wait until all required files are available
def wait_for_files():
    global project_bin  # Declare global variable at the beginning
    required_files = [bootloader_bin, partition_table_bin]
    
    # Initial message if project binary is not found
    if project_bin is None:
        print("No project binary found yet.")

    # Continuously check for required files
    while not all(os.path.isfile(f) for f in required_files) or project_bin is None:
        # Update the project_bin variable
        project_bin = find_project_bin()

        time.sleep(2)  # Wait for 2 seconds before checking again

    # Print messages after the loop completes
    print(f"Found project binary: {project_bin}")
    print("All files are available. Starting merge process.")

# Function to run esptool.py for merging binaries
def merge_binaries():
    os.makedirs(firmware_dir, exist_ok=True)
    
    # Command to execute
    command = [
        sys.executable,
        "C:/Users/idc/esp/v5.3.1/esp-idf/components/esptool_py/esptool/esptool.py",
        "--chip", "esp32s3",
        "merge_bin",
        "-o", output_bin,
        "--flash_mode", "dio",
        "--flash_size", "2MB",
        "0x0", bootloader_bin,
        "0x8000", partition_table_bin,
        "0x10000", project_bin
    ]

    # Execute the command
    try:
        subprocess.run(command, check=True)
        print(f"Merge completed. Binary saved at {output_bin}")
    except subprocess.CalledProcessError as e:
        print(f"An error occurred while merging binaries: {e}")

if __name__ == "__main__":
    wait_for_files()
    merge_binaries()
