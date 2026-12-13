"""PlatformIO post-build: write a flash-at-0x0 merged image to firmware/."""
Import("env")
from pathlib import Path
import hashlib
import shutil
import subprocess

def package(source, target, env):
    project = Path(env.subst("$PROJECT_DIR"))
    build = Path(env.subst("$BUILD_DIR"))
    out = project / "firmware"
    out.mkdir(exist_ok=True)
    framework = Path(env.PioPlatform().get_package_dir("framework-arduinoespressif32"))
    esptool = Path(env.PioPlatform().get_package_dir("tool-esptoolpy")) / "esptool.py"
    parts = [(0x0, build / "bootloader.bin"), (0x8000, build / "partitions.bin"),
             (0xe000, framework / "tools/partitions/boot_app0.bin"),
             (0x10000, build / "firmware.bin")]
    merged = out / "tag-n-track-merged.bin"
    command = [env.subst("$PYTHONEXE"), str(esptool), "--chip", "esp32s3", "merge_bin",
               "-o", str(merged), "--flash_mode", "dio", "--flash_freq", "80m", "--flash_size", "8MB"]
    for address, path in parts:
        command += [hex(address), str(path)]
    subprocess.run(command, check=True)
    shutil.copy2(build / "firmware.bin", out / "TagnTrack.bin")
    digest = hashlib.sha256(merged.read_bytes()).hexdigest()
    (out / "tag-n-track-merged.sha256").write_text(f"{digest}  tag-n-track-merged.bin\n")
    print(f"Tag 'n Track: {merged.name} sha256 {digest}")

env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", package)
