"""Copy the built firmware into the web flasher (docs/firmware/) and update its manifest.

Build first (see docs/BUILD.md), then:  python tools/make_flasher_image.py [firmware folder you built in]
PlatformIO already merges bootloader, partition table, boot_app0 and the app into one image that
starts at offset 0 (firmware.factory.bin); the browser flasher writes exactly that file.
"""
import json, pathlib, re, shutil, sys

root = pathlib.Path(__file__).resolve().parent.parent
built = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else root / 'firmware'
image = built / '.pio' / 'build' / 'c6' / 'firmware.factory.bin'
if not image.exists():
    sys.exit(f'{image} not found: build the firmware first (docs/BUILD.md)')

main = (root / 'firmware' / 'src' / 'main.cpp').read_text(encoding='utf-8')
version = re.search(r'#define\s+BRIDGE_FW\s+"([^"]+)"', main).group(1)

out = root / 'docs' / 'firmware'
out.mkdir(parents=True, exist_ok=True)
shutil.copyfile(image, out / 'eb3a-bridge-c6.bin')
manifest = {
    'name': 'EB3A Tuya + Matter bridge',
    'version': version,
    'new_install_prompt_erase': True,
    'builds': [{'chipFamily': 'ESP32-C6', 'parts': [{'path': 'eb3a-bridge-c6.bin', 'offset': 0}]}],
}
(out / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n', encoding='utf-8', newline='\n')
print(f'docs/firmware/eb3a-bridge-c6.bin ({image.stat().st_size // 1024} KB), version {version}')
