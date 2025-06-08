import os
import time
import subprocess
import sys
import glob

# Get script directory
script_dir = os.path.dirname(os.path.abspath(__file__))
repo_root = os.path.abspath(os.path.join(script_dir, ".."))  # Move one level up

# Detect if we're processing MAKCU_LEFT or MAKCU_RIGHT
def get_project_dirs():
    return [
        os.path.join(repo_root, "MAKCU_LEFT"),
        os.path.join(repo_root, "MAKCU_RIGHT"),
    ]

# Function to process each project
def merge_binaries(project_dir):
    root_folder_name = os.path.basename(project_dir)
    bin_dir = os.path.join(project_dir, "build")
    firmware_dir = os.path.join(project_dir, "FIRMWARE")
    os.makedirs(firmware_dir, exist_ok=True)

    bootloader_bin = os.path.join(bin_dir, "bootloader", "bootloader.bin")
    partition_table_bin = os.path.join(bin_dir, "partition_table", "partition-table.bin")

    # Function to find the project binary
    def find_project_bin():
        bin_files = glob.glob(os.path.join(bin_dir, "*.bin"))
        return bin_files[0] if bin_files else None

    project_bin = find_project_bin()
    output_bin = os.path.join(firmware_dir, f"{root_folder_name}.bin")

    # Wait for required files
    def wait_for_files():
        nonlocal project_bin
        required_files = [bootloader_bin, partition_table_bin]
        
        print(f"Checking for required files in {root_folder_name}...")
        while not all(os.path.isfile(f) for f in required_files) or project_bin is None:
            project_bin = find_project_bin()
            time.sleep(2)

        print(f"Found project binary: {project_bin}")
        print("All files are available. Starting merge process.")

    wait_for_files()

    # Run esptool.py inside the ESP-IDF Docker container
    esptool_path = "/opt/esp/idf/components/esptool_py/esptool/esptool.py"
    command = [
        "python3",
        esptool_path,
        "--chip", "esp32s3",
        "merge_bin",
        "-o", output_bin,
        "--flash_mode", "qio",
        "--flash_size", "4MB",
        "0x0", bootloader_bin,
        "0x8000", partition_table_bin,
        "0x10000", project_bin
    ]

    try:
        subprocess.run(command, check=True)
        print(f"Merge completed for {root_folder_name}. Binary saved at {output_bin}")
    except subprocess.CalledProcessError as e:
        print(f"Error merging binaries for {root_folder_name}: {e}")

if __name__ == "__main__":
    for project in get_project_dirs():
        merge_binaries(project)
