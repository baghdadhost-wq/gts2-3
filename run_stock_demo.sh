#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
file=Runtime/renode-1.16.1.linux-portable-dotnet.tar.gz
echo "00e113cdbd0f5354cf2f64bbe3f5a070d8958409542fca66e45ac97d982938c0  $file" | sha256sum -c -
mkdir Demo
mkdir Demo/ren
tar -xzf "$file" -C Demo/ren --strip-components=1
mkdir Demo/work
cd Demo/work
cp -a ../../Sources/Gts2-2/{tools,emulator,firmware} .
python3 tools/prepare_stock.py
../ren/renode --disable-xwt --console --plain -e 'include @emulator/scripts/stock.resc; emulation RunFor "00:00:04"; quit' > ../renode.log 2>&1
python3 tools/frame_to_png.py build/stock/frames
test -s build/stock/frames/frame_0002.png
echo "Open Demo/work/build/stock/frames/frame_0002.png"
